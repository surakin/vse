#include "exec/build_graph.h"

#include "containers/hash.h"
#include "string/string.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::usize;

usize HashPath(StringView path)
{
    return static_cast<usize>(vse::Fnv1a64Builder().AddText(path).Value());
}

}  // namespace

usize BuildGraph::Add(BuildNode node)
{
    nodes_.Push(vse::Move(node));
    return nodes_.Size() - 1;
}

usize BuildGraph::FindOutput(StringView path) const
{
    if (slots_.Size() == 0)
    {
        return kNoNode;
    }
    const usize mask = slots_.Size() - 1;
    for (usize i = HashPath(path) & mask;; i = (i + 1) & mask)
    {
        const usize slot = slots_[i];
        if (slot == 0)
        {
            return kNoNode;
        }
        if (outputs_[slot - 1].path == path)
        {
            return slot - 1;
        }
    }
}

usize BuildGraph::Producer(StringView path) const
{
    const usize entry = FindOutput(path);
    return entry == kNoNode ? kNoNode : outputs_[entry].node;
}

bool BuildGraph::Finalize(Text* error)
{
    finalized_ = false;
    outputs_.Clear();
    slots_.Clear();
    dependents_.Clear();
    dependency_count_.Clear();
    order_.Clear();

    // The output table: at most half full, a power of two.
    usize total = 0;
    for (const BuildNode& node : nodes_)
    {
        total += node.outputs.Size();
    }
    usize capacity = 16;
    while (capacity < total * 2)
    {
        capacity *= 2;
    }
    slots_.Resize(capacity);
    for (usize i = 0; i < capacity; ++i)
    {
        slots_[i] = 0;
    }
    const usize mask = capacity - 1;
    for (usize n = 0; n < nodes_.Size(); ++n)
    {
        for (const Text& path : nodes_[n].outputs)
        {
            const usize existing = FindOutput(path);
            if (existing != kNoNode)
            {
                if (outputs_[existing].node == n)
                {
                    continue;  // listed twice by the same node
                }
                *error = MakeText("two commands write ");
                error->Append(path);
                error->Append(": '");
                error->Append(nodes_[outputs_[existing].node].description);
                error->Append("' and '");
                error->Append(nodes_[n].description);
                error->Append("'");
                return false;
            }
            OutputEntry entry;
            entry.path = MakeText(path);
            entry.node = n;
            outputs_.Push(vse::Move(entry));
            usize i = HashPath(path) & mask;
            while (slots_[i] != 0)
            {
                i = (i + 1) & mask;
            }
            slots_[i] = outputs_.Size();
        }
    }

    // The links: a node waits for each distinct producer of its inputs and order-only inputs.
    dependents_.Resize(nodes_.Size());
    dependency_count_.Resize(nodes_.Size());
    List<usize> last_seen;  // per producer: the last node that counted it (each pair once, no set needed)
    last_seen.Resize(nodes_.Size());
    for (usize n = 0; n < nodes_.Size(); ++n)
    {
        last_seen[n] = kNoNode;
        dependency_count_[n] = 0;
    }
    for (usize n = 0; n < nodes_.Size(); ++n)
    {
        for (const List<Text>* files : {&nodes_[n].inputs, &nodes_[n].order_only})
        {
            for (const Text& path : *files)
            {
                const usize producer = Producer(path);
                if (producer == kNoNode || last_seen[producer] == n)
                {
                    continue;
                }
                if (producer == n)
                {
                    *error = MakeText("a cycle: '");
                    error->Append(nodes_[n].description);
                    error->Append("' reads ");
                    error->Append(path);
                    error->Append(", which it writes");
                    return false;
                }
                last_seen[producer] = n;
                dependents_[producer].Push(n);
                ++dependency_count_[n];
            }
        }
    }

    // The order (Kahn): what is left over is on a cycle or waits for one.
    List<usize> waiting;
    waiting.Resize(nodes_.Size());
    for (usize n = 0; n < nodes_.Size(); ++n)
    {
        waiting[n] = dependency_count_[n];
        if (waiting[n] == 0)
        {
            order_.Push(n);
        }
    }
    for (usize head = 0; head < order_.Size(); ++head)
    {
        for (const usize d : dependents_[order_[head]])
        {
            if (--waiting[d] == 0)
            {
                order_.Push(d);
            }
        }
    }
    if (order_.Size() == nodes_.Size())
    {
        finalized_ = true;
        return true;
    }

    // Name one cycle: from a node left over, step to a left-over node it waits for until one comes round again.
    List<usize> waits_for;  // one left-over producer per left-over node
    waits_for.Resize(nodes_.Size());
    usize start = kNoNode;
    for (usize n = 0; n < nodes_.Size(); ++n)
    {
        waits_for[n] = kNoNode;
    }
    for (usize p = 0; p < nodes_.Size(); ++p)
    {
        if (waiting[p] == 0)
        {
            continue;
        }
        for (const usize d : dependents_[p])
        {
            if (waiting[d] != 0)
            {
                waits_for[d] = p;
                start = d;
            }
        }
    }
    List<usize> step;  // the position of each node on the walk, + 1
    step.Resize(nodes_.Size());
    for (usize n = 0; n < nodes_.Size(); ++n)
    {
        step[n] = 0;
    }
    List<usize> walk;
    usize at = start;
    while (at != kNoNode && step[at] == 0)
    {
        walk.Push(at);
        step[at] = walk.Size();
        at = waits_for[at];
    }
    // The walk goes from a node to what it waits for; the message reads in build order (what is built first first),
    // starting from the node added first, so the same graph always names its cycle the same way.
    const usize first = at == kNoNode ? 0 : step[at] - 1;
    List<usize> cycle;
    for (usize i = walk.Size(); i > first; --i)
    {
        cycle.Push(walk[i - 1]);
    }
    usize lowest = 0;
    for (usize i = 1; i < cycle.Size(); ++i)
    {
        lowest = cycle[i] < cycle[lowest] ? i : lowest;
    }
    *error = MakeText("a cycle: ");
    for (usize k = 0; k <= cycle.Size(); ++k)
    {
        error->Append(k > 0 ? "' -> '" : "'");
        error->Append(nodes_[cycle[(lowest + k) % cycle.Size()]].description);
    }
    error->Append("'");
    return false;
}

}  // namespace vsebuild
