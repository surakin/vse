#include "graph/deps_check.h"

#include "buildfile/build_file.h"

#include "graph/include_scan.h"

#include "algorithm.h"
#include "containers/array.h"
#include "containers/hash_map.h"
#include "cstr/format.h"
#include "io/directory.h"
#include "io/file.h"
#include "io/file_system.h"
#include "lang/initializer_list.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::usize;

constexpr vse::u64 kMaxSourceBytes = vse::u64{64} * 1024 * 1024;

void AppendNumber(Text* out, vse::i64 value)
{
    vse::Array<char, 32> buffer;
    vse::FormatTo(buffer.Data(), buffer.Size(), "%lld", static_cast<long long>(value));
    out->Append(buffer.Data());
}

// `<text>` with every `{}` replaced by the next argument, for the report's messages.
Text Message(StringView format, vse::InitializerList<StringView> args)
{
    Text out(vse::HeapAllocator::Default());
    const StringView* arg = args.begin();
    for (usize i = 0; i < format.Length(); ++i)
    {
        if (format[i] == '{' && i + 1 < format.Length() && format[i + 1] == '}' && arg != args.end())
        {
            out.Append(*arg++);
            ++i;
        }
        else
        {
            out.Append(format[i]);
        }
    }
    return out;
}

Text LayerText(const ModuleMap& map, StringView module)
{
    Text out(vse::HeapAllocator::Default());
    Layer layer = 0;
    if (map.LayerOf(module, &layer))
    {
        AppendNumber(&out, layer);
    }
    return out;
}

bool IsExcluded(const ModuleMap& map, StringView rel)
{
    Text slashed = MakeText("/");
    slashed.Append(rel);
    for (const Text& x : map.excludes)
    {
        if (slashed.View().Find(x.View()) != slashed.Length())
        {
            return true;
        }
    }
    return false;
}

bool HasSourceExtension(StringView name)
{
    for (const char* ext : {".h", ".hpp", ".cpp", ".c", ".inc", ".mm"})
    {
        if (name.EndsWith(StringView(ext)))
        {
            return true;
        }
    }
    return false;
}

struct WalkContext
{
    StringView root_text;  // the scan directory's full path, as the walk spells it
    StringView rel_dir;    // the scan directory, relative to the tree's root
    bool build_files;      // collect build.conf files instead of sources
    List<Text>* out;
    Text failed;  // the first entry the walk could not read (empty: none)
};

vse::io::WalkAction CollectFile(void* user, const vse::io::WalkEntry& entry)
{
    WalkContext& ctx = *static_cast<WalkContext*>(user);
    if (!entry.error.Ok())
    {
        // An unreadable directory would leave its files unchecked: the check cannot run.
        ctx.failed = MakeText(entry.path.View());
        ctx.failed.Append(": ");
        ctx.failed.Append(vse::io::ErrorName(entry.error.error));
        return vse::io::WalkAction::Stop;
    }
    if (entry.type == vse::io::FileType::Directory)
    {
        return vse::io::WalkAction::Continue;
    }
    const bool wanted = ctx.build_files ? entry.name == "build.conf" : HasSourceExtension(entry.name);
    if (!wanted)
    {
        return vse::io::WalkAction::Continue;
    }
    StringView full = entry.path.View();
    StringView tail = full.Substring(ctx.root_text.Length());
    while (tail.Length() > 0 && (tail[0] == '/' || tail[0] == '\\'))
    {
        tail = tail.Substring(1);
    }
    Text rel = MakeText(ctx.rel_dir);
    rel.Append('/');
    for (usize i = 0; i < tail.Length(); ++i)
    {
        rel.Append(tail[i] == '\\' ? '/' : tail[i]);
    }
    ctx.out->Push(vse::Move(rel));
    return vse::io::WalkAction::Continue;
}

bool Collect(const vse::io::Path& root, const ModuleMap& map, bool build_files, List<Text>* out, Text* error)
{
    for (const Text& dir : map.scan_dirs)
    {
        const vse::io::Path path = root.Join(dir.View());
        if (!vse::io::Exists(path))
        {
            continue;  // a scan directory the tree does not have holds nothing (fixture trees lack some)
        }
        WalkContext ctx{path.View(), dir.View(), build_files, out, Text(vse::HeapAllocator::Default())};
        vse::io::WalkOptions options;
        options.max_depth = 128;
        const vse::io::Status status = vse::io::WalkDirectory(path, options, &CollectFile, &ctx);
        if (!status.Ok())
        {
            *error = Message("cannot read the directory {}: {}", {path.View(), vse::io::ErrorName(status.error)});
            return false;
        }
        if (ctx.failed.Length() > 0)
        {
            *error = Message("cannot read {}", {ctx.failed.View()});
            return false;
        }
    }
    vse::Sort(vse::Span<Text>(out->Data(), out->Size()),
              [](const Text& a, const Text& b) { return a.View() < b.View(); });
    return true;
}

bool ReadText(const vse::io::Path& root, StringView rel, List<vse::u8>* bytes, Text* error)
{
    const vse::io::Status status = vse::io::ReadFile(root.Join(rel), bytes, kMaxSourceBytes);
    if (!status.Ok())
    {
        *error = Message("cannot read {}: {}", {rel, vse::io::ErrorName(status.error)});
        return false;
    }
    return true;
}

StringView ViewOf(const List<vse::u8>& bytes)
{
    return StringView(reinterpret_cast<const char*>(bytes.Data()), bytes.Size());
}

struct Example
{
    Text file;
    Text include;
};

struct Edge
{
    Text from;
    Text to;
    List<Example> examples;  // up to three include sites
    bool from_link = false;
    Text link_file;  // the first build.conf that links it
};

struct AllowEntry
{
    Text key;  // "<kind> <from> -> <to>"
    bool used = false;
};

// The allow list: entries, and the problems of unreadable ones.
void ParseAllowList(StringView text, List<AllowEntry>* entries, List<Text>* problems)
{
    usize start = 0;
    while (start < text.Length())
    {
        usize end = start;
        while (end < text.Length() && text[end] != '\n')
        {
            ++end;
        }
        StringView line = text.Substring(start, end - start);
        start = end + 1;
        usize b = 0;
        while (b < line.Length() && (line[b] == ' ' || line[b] == '\t' || line[b] == '\r'))
        {
            ++b;
        }
        usize e = line.Length();
        while (e > b && (line[e - 1] == ' ' || line[e - 1] == '\t' || line[e - 1] == '\r'))
        {
            --e;
        }
        line = line.Substring(b, e - b);
        if (line.Length() == 0 || line[0] == '#')
        {
            continue;
        }
        List<StringView> parts;
        usize part_start = 0;
        for (usize i = 0; i <= line.Length(); ++i)
        {
            if (i == line.Length() || line[i] == '|')
            {
                StringView part = line.Substring(part_start, i - part_start);
                while (part.Length() > 0 && (part[0] == ' ' || part[0] == '\t'))
                {
                    part = part.Substring(1);
                }
                while (part.Length() > 0 && (part[part.Length() - 1] == ' ' || part[part.Length() - 1] == '\t'))
                {
                    part = part.Substring(0, part.Length() - 1);
                }
                parts.Push(part);
                part_start = i + 1;
            }
        }
        // The head is exactly `<kind> <from> -> <to>`, single spaces, kind edge, platform, syslib or header.
        const StringView head = parts[0];
        List<StringView> words;
        SplitWords(head, &words);
        bool ok = words.Size() == 4 && words[2] == "->" &&
                  head.Length() ==
                      words[0].Length() + words[1].Length() + words[3].Length() + 5;  // "->" and three single spaces
        if (ok)
        {
            ok = words[0] == "edge" || words[0] == "platform" || words[0] == "syslib" || words[0] == "header";
        }
        if (!ok)
        {
            problems->Push(Message("allow list: cannot read the entry (kind from -> to): {}", {line}));
            continue;
        }
        if (parts.Size() < 3 || parts[1].Length() == 0 || parts[2].Length() == 0)
        {
            problems->Push(Message(
                "allow list: the entry '{}' needs a reason and the day that removes it (kind from -> to | reason | day)",
                {head}));
        }
        entries->Push(AllowEntry{MakeText(head), false});
    }
}

bool TakeAllowed(List<AllowEntry>* entries, StringView key)
{
    bool found = false;
    for (AllowEntry& entry : *entries)
    {
        if (entry.key == key)
        {
            entry.used = true;
            found = true;
        }
    }
    return found;
}

StringView StripFlavor(StringView name)
{
    for (const char* suffix : {"_asan", "_tsan"})
    {
        if (name.EndsWith(StringView(suffix)))
        {
            return name.Substring(0, name.Length() - 5);
        }
    }
    return name;
}

const OwnedName* FindOwned(const List<OwnedName>& names, StringView name)
{
    for (const OwnedName& owned : names)
    {
        if (owned.name == name)
        {
            return &owned;
        }
    }
    return nullptr;
}

// Reads the build files: a link named like a module is an edge from the file's module, and a `syslib` is linked only by
// its module.
bool ScanBuildFiles(const vse::io::Path& root, const ModuleMap& map, const List<Text>& files, List<Edge>* edges,
                    vse::HashMap<Text, usize, vse::HeapAllocator>* edge_index, List<Text>* syslib_hits, Text* error)
{
    List<vse::u8> bytes;
    for (const Text& file : files)
    {
        if (IsExcluded(map, file.View()))
        {
            continue;
        }
        const ModuleRule* owner = map.MapPath(file.View());
        if (owner == nullptr)
        {
            continue;  // a directory without sources of its own
        }
        if (!ReadText(root, file.View(), &bytes, error))
        {
            return false;
        }
        BuildFile build;
        List<BuildFileProblem> problems;  // the build tool reports them
        ParseBuildFile(file.View(), ViewOf(bytes), &build, &problems);
        List<BuildLink> links;
        BuildLinks(build, &links);
        for (const BuildLink& link : links)
        {
            if (link.system)
            {
                const OwnedName* syslib = FindOwned(map.syslibs, link.name.View());
                if (syslib != nullptr && !(syslib->module == owner->module.View()))
                {
                    // "<module>|<lib>|<file>", unique
                    Text hit = MakeText(owner->module.View());
                    hit.Append('|');
                    hit.Append(link.name.View());
                    hit.Append('|');
                    hit.Append(file.View());
                    bool seen = false;
                    for (const Text& h : *syslib_hits)
                    {
                        seen = seen || h == hit.View();
                    }
                    if (!seen)
                    {
                        syslib_hits->Push(vse::Move(hit));
                    }
                }
                continue;
            }
            Text used_module = MakeText("");
            const bool is_module = map.ModuleOfTarget(StripFlavor(link.name.View()), &used_module);
            const StringView used = used_module.View();
            if (!is_module || used == owner->module.View())
            {
                continue;  // the module itself, or not a module (a vendored library)
            }
            Text key = MakeText(owner->module.View());
            key.Append("->");
            key.Append(used);
            usize* index = edge_index->Find(key);
            if (index == nullptr)
            {
                edge_index->Insert(MakeText(key.View()), edges->Size());
                edges->Push(
                    Edge{MakeText(owner->module.View()), MakeText(used), List<Example>(), true, MakeText(file.View())});
            }
            else if (!(*edges)[*index].from_link)
            {
                (*edges)[*index].from_link = true;
                (*edges)[*index].link_file = MakeText(file.View());
            }
        }
    }
    return true;
}

}  // namespace

bool RunDepsCheck(const vse::io::Path& root, const ModuleMap& map, StringView allowlist_text, vse::u64 min_edges,
                  DepsReport* out, Text* error)
{
    List<Text>& problems = out->problems;
    vse::io::FileInfo root_info;
    if (!vse::io::Stat(root, &root_info).Ok() || root_info.type != vse::io::FileType::Directory)
    {
        *error = Message("the root {} is not a directory", {root.View()});
        return false;
    }
    for (const Text& e : map.Errors())
    {
        problems.Push(MakeText(e.View()));
    }
    // A target or syslib owner whose module has no layer would compare as "not higher" and pass every rule.
    for (const List<OwnedName>* names : {&map.syslibs})
    {
        for (const OwnedName& owned : *names)
        {
            Layer layer = 0;
            if (!map.LayerOf(owned.module.View(), &layer))
            {
                problems.Push(Message("modules.txt: the module '{}' (named by a syslib line) has no layer; give "
                                      "it a `module` or `layer` line",
                                      {owned.module.View()}));
            }
        }
    }

    List<AllowEntry> allow;
    ParseAllowList(allowlist_text, &allow, &problems);

    List<Text> sources;
    if (!Collect(root, map, false, &sources, error))
    {
        return false;
    }

    // Edges are kept in the order they are found; include edges first (the link ones follow).
    List<Edge> edges;
    vse::HashMap<Text, usize, vse::HeapAllocator> edge_index(vse::HeapAllocator::Default());
    List<Text> unmapped;
    List<Example> unresolved;
    List<Text> platform_hits;  // "<from>|<to>|<file>|<include>"
    List<Example> header_hits;
    List<IncludeLine> includes;
    List<vse::u8> bytes;
    for (const Text& f : sources)
    {
        if (IsExcluded(map, f.View()))
        {
            continue;
        }
        const ModuleRule* from = map.MapPath(f.View());
        if (from == nullptr)
        {
            unmapped.Push(MakeText(f.View()));
            continue;
        }
        if (!ReadText(root, f.View(), &bytes, error))
        {
            return false;
        }
        includes.Clear();
        ScanIncludes(ViewOf(bytes), &includes);
        const bool neutral = !map.IsUnderPlatformDir(f.View());
        if (neutral && map.platform_headers.Size() > 0)
        {
            for (const IncludeLine& inc : includes)
            {
                if (inc.angled && map.IsPlatformHeader(inc.path.View()))
                {
                    header_hits.Push(Example{MakeText(f.View()), MakeText(inc.path.View())});
                }
            }
        }
        for (const IncludeLine& inc : includes)
        {
            if (inc.angled)
            {
                continue;
            }
            Text target(vse::HeapAllocator::Default());
            const bool resolved = ResolveInclude(root, f.View(), inc.path.View(), map.include_dirs, &target);
            if (!resolved)
            {
                if (!map.IsSystemInclude(inc.path.View()))
                {
                    unresolved.Push(Example{MakeText(f.View()), MakeText(inc.path.View())});
                }
                continue;
            }
            const ModuleRule* to = map.MapPath(target.View());
            if (to == nullptr)
            {
                unmapped.Push(vse::Move(target));
                continue;
            }
            for (const PlatformDir& pd : map.platform_dirs)
            {
                if (!target.View().StartsWith(pd.dir.View()))
                {
                    continue;
                }
                bool owned = f.View().StartsWith(pd.dir.View());
                for (const Text& owner : pd.owners)
                {
                    owned = owned || f.View().StartsWith(owner.View());
                }
                if (!owned)
                {
                    Text hit = MakeText(from->module.View());
                    hit.Append('|');
                    hit.Append(to->module.View());
                    hit.Append('|');
                    hit.Append(f.View());
                    hit.Append('|');
                    hit.Append(inc.path.View());
                    platform_hits.Push(vse::Move(hit));
                }
            }
            if (from->module == to->module.View())
            {
                continue;
            }
            Text key = MakeText(from->module.View());
            key.Append("->");
            key.Append(to->module.View());
            usize* index = edge_index.Find(key);
            usize at = 0;
            if (index == nullptr)
            {
                at = edges.Size();
                edge_index.Insert(MakeText(key.View()), at);
                edges.Push(Edge{MakeText(from->module.View()), MakeText(to->module.View()), List<Example>(), false,
                                Text(vse::HeapAllocator::Default())});
                ++out->edge_total;
            }
            else
            {
                at = *index;
            }
            if (edges[at].examples.Size() < 3)
            {
                edges[at].examples.Push(Example{MakeText(f.View()), MakeText(inc.path.View())});
            }
        }
    }

    // The build files' links.
    List<Text> build_files;
    if (!Collect(root, map, true, &build_files, error))
    {
        return false;
    }
    List<Text> syslib_hits;
    if (!ScanBuildFiles(root, map, build_files, &edges, &edge_index, &syslib_hits, error))
    {
        return false;
    }

    // Judging the edges.
    List<const Edge*> graph;  // the edges the allow list leaves, for the cycle search
    for (const Edge& edge : edges)
    {
        Layer from_layer = 0;
        Layer to_layer = 0;
        const bool has_from = map.LayerOf(edge.from.View(), &from_layer);
        const bool has_to = map.LayerOf(edge.to.View(), &to_layer);
        StringView verdict("");
        if (map.IsForbidden(edge.from.View(), edge.to.View()))
        {
            verdict = "forbidden";
        }
        else if (has_from && has_to && to_layer > from_layer)
        {
            verdict = "upward";
        }
        else if (has_from && has_to && to_layer == from_layer && !map.IsAllowed(edge.from.View(), edge.to.View()) &&
                 !map.IsSameLayerOk(from_layer))
        {
            verdict = "same layer";
        }
        if (verdict.Length() == 0)
        {
            graph.Push(&edge);
            continue;
        }
        const Text allow_key = Message("edge {} -> {}", {edge.from.View(), edge.to.View()});
        if (TakeAllowed(&allow, allow_key.View()))
        {
            continue;
        }
        graph.Push(&edge);
        const Text fl = LayerText(map, edge.from.View());
        const Text tl = LayerText(map, edge.to.View());
        for (const Example& ex : edge.examples)
        {
            if (!ReadText(root, ex.file.View(), &bytes, error))
            {
                return false;
            }
            Text where = MakeText(ex.file.View());
            where.Append(':');
            AppendNumber(&where, FindIncludeLine(ViewOf(bytes), ex.include.View(), false));
            problems.Push(Message("{} include: {} ({}) -> {} ({}): {}",
                                  {verdict, edge.from.View(), fl.View(), edge.to.View(), tl.View(), where.View()}));
        }
        if (edge.from_link)
        {
            problems.Push(
                Message("{} link: {} ({}) -> {} ({}): {}",
                        {verdict, edge.from.View(), fl.View(), edge.to.View(), tl.View(), edge.link_file.View()}));
        }
    }

    // Platform-directory includes.
    for (const Text& hit : platform_hits)
    {
        List<StringView> f;
        usize start = 0;
        for (usize i = 0; i <= hit.Length(); ++i)
        {
            if (i == hit.Length() || hit.View()[i] == '|')
            {
                f.Push(hit.View().Substring(start, i - start));
                start = i + 1;
            }
        }
        const Text allow_key = Message("platform {} -> {}", {f[0], f[1]});
        if (TakeAllowed(&allow, allow_key.View()))
        {
            continue;
        }
        if (!ReadText(root, f[2], &bytes, error))
        {
            return false;
        }
        Text line(vse::HeapAllocator::Default());
        AppendNumber(&line, FindIncludeLine(ViewOf(bytes), f[3], false));
        problems.Push(Message("platform include: {} -> {}: {}:{} includes the per-platform file {}",
                              {f[0], f[1], f[2], line.View(), f[3]}));
    }

    // Platform system headers in neutral files.
    for (const Example& hit : header_hits)
    {
        const Text allow_key = Message("header {} -> {}", {hit.file.View(), hit.include.View()});
        if (TakeAllowed(&allow, allow_key.View()))
        {
            continue;
        }
        if (!ReadText(root, hit.file.View(), &bytes, error))
        {
            return false;
        }
        Text line(vse::HeapAllocator::Default());
        AppendNumber(&line, FindIncludeLine(ViewOf(bytes), hit.include.View(), true));
        problems.Push(
            Message("platform header: {}:{} includes <{}>, which only per-platform code (a platform-dir) may include",
                    {hit.file.View(), line.View(), hit.include.View()}));
    }

    // System libraries.
    for (const Text& hit : syslib_hits)
    {
        const StringView h = hit.View();
        const usize a = h.Find("|");
        const StringView module = h.Substring(0, a);
        const StringView rest = h.Substring(a + 1);
        const usize b = rest.Find("|");
        const StringView lib = rest.Substring(0, b);
        const StringView file = rest.Substring(b + 1);
        const Text allow_key = Message("syslib {} -> {}", {module, lib});
        if (TakeAllowed(&allow, allow_key.View()))
        {
            continue;
        }
        problems.Push(Message("system library: {} links {}: {}", {module, lib, file}));
    }

    // Unresolved includes, unmapped files and unmapped targets.
    for (const Example& u : unresolved)
    {
        problems.Push(
            Message("unresolved include \"{}\" in {} (not found in the file's directory or the include-dir list, "
                    "and not a system-include)",
                    {u.include.View(), u.file.View()}));
    }
    List<Text> unmapped_unique;
    for (const Text& u : unmapped)
    {
        bool seen = false;
        for (const Text& v : unmapped_unique)
        {
            seen = seen || v == u.View();
        }
        if (!seen)
        {
            unmapped_unique.Push(MakeText(u.View()));
        }
    }
    for (const Text& u : unmapped_unique)
    {
        problems.Push(Message("no module for {} (add a `module` line to modules.txt)", {u.View()}));
    }

    // Stale allow-list entries.
    for (const AllowEntry& entry : allow)
    {
        if (!entry.used)
        {
            problems.Push(Message("stale allow-list entry: {} (no such violation any more; delete the line)",
                                  {entry.key.View()}));
        }
    }

    // Cycles in what is left: a module is on a cycle if it can reach itself.
    List<StringView> nodes;
    vse::HashMap<Text, usize, vse::HeapAllocator> node_index(vse::HeapAllocator::Default());
    auto node_of = [&](StringView name)
    {
        const Text key = MakeText(name);
        usize* index = node_index.Find(key);
        if (index != nullptr)
        {
            return *index;
        }
        node_index.Insert(MakeText(name), nodes.Size());
        nodes.Push(name);
        return nodes.Size() - 1;
    };
    List<List<usize>> next;
    for (const Edge* edge : graph)
    {
        const usize a = node_of(edge->from.View());
        const usize b = node_of(edge->to.View());
        while (next.Size() < nodes.Size())
        {
            next.Push(List<usize>());
        }
        next[a].Push(b);
    }
    while (next.Size() < nodes.Size())
    {
        next.Push(List<usize>());
    }
    Text on_cycle(vse::HeapAllocator::Default());
    List<bool> seen;
    List<usize> stack;
    for (usize start = 0; start < nodes.Size(); ++start)
    {
        seen.Clear();
        seen.Resize(nodes.Size());
        for (usize i = 0; i < nodes.Size(); ++i)
        {
            seen[i] = false;
        }
        stack.Clear();
        for (usize n : next[start])
        {
            stack.Push(n);
        }
        bool reaches_itself = false;
        while (stack.Size() > 0 && !reaches_itself)
        {
            const usize n = stack[stack.Size() - 1];
            stack.Pop();
            if (n == start)
            {
                reaches_itself = true;
                break;
            }
            if (seen[n])
            {
                continue;
            }
            seen[n] = true;
            for (usize m : next[n])
            {
                stack.Push(m);
            }
        }
        if (reaches_itself)
        {
            if (on_cycle.Length() > 0)
            {
                on_cycle.Append(", ");
            }
            on_cycle.Append(nodes[start]);
        }
    }
    if (on_cycle.Length() > 0)
    {
        problems.Push(
            Message("cycle: these modules reach themselves through includes or links: {}", {on_cycle.View()}));
    }

    if (min_edges > 0 && out->edge_total < min_edges)
    {
        Text found(vse::HeapAllocator::Default());
        AppendNumber(&found, static_cast<vse::i64>(out->edge_total));
        Text floor_text(vse::HeapAllocator::Default());
        AppendNumber(&floor_text, static_cast<vse::i64>(min_edges));
        problems.Push(Message("only {} module edges were found, the floor is {}: the gate is not resolving includes",
                              {found.View(), floor_text.View()}));
    }
    return true;
}

}  // namespace vsebuild
