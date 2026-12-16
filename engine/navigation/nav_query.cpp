#include "navigation/nav_query.h"

#include "log/assert.h"

namespace vse::nav
{

namespace
{

u32 HashRef(PolyRef ref)
{
    u64 x = ref.value * 0x9E3779B97F4A7C15ull;
    x ^= x >> 32;
    return static_cast<u32>(x);
}

}  // namespace

NodePool::NodePool(u32 capacity)
{
    const u32 cap = capacity < 1 ? 1u : (capacity > kMaxPoolNodes ? kMaxPoolNodes : capacity);
    nodes_.Resize(cap);
    u32 table = 2;
    while (table < cap * 2)
    {
        table <<= 1;
    }
    table_.Resize(table);
    at_.Resize(cap);
    for (u32 i = 0; i < table; ++i)
    {
        table_[i] = kNoNode;
    }
    count_ = 0;
    run_ = 1;
}

void NodePool::Reset()
{
    for (u32 i = 0; i < count_; ++i)
    {
        table_[at_[i]] = kNoNode;
    }
    count_ = 0;
    run_ = run_ == 0xFFFFFFFFu ? 1u : run_ + 1u;
}

u32 NodePool::Find(PolyRef poly) const
{
    const u32 mask = table_.Size() - 1;
    for (u32 at = HashRef(poly) & mask;; at = (at + 1) & mask)
    {
        const u32 n = table_[at];
        if (n == kNoNode)
        {
            return kNoNode;
        }
        if (nodes_[n].poly == poly)
        {
            return n;
        }
    }
}

u32 NodePool::FindOrAdd(PolyRef poly)
{
    const u32 mask = table_.Size() - 1;
    u32 at = HashRef(poly) & mask;
    for (;; at = (at + 1) & mask)
    {
        const u32 n = table_[at];
        if (n == kNoNode)
        {
            break;
        }
        if (nodes_[n].poly == poly)
        {
            return n;
        }
    }
    if (count_ == nodes_.Size())
    {
        return kNoNode;
    }
    const u32 index = count_++;
    nodes_[index] = SearchNode();
    nodes_[index].poly = poly;
    table_[at] = index;
    at_[index] = at;
    return index;
}

SearchNode& NodePool::At(u32 index)
{
    ENGINE_ASSERT(index < count_, "a node index is below Count");
    return nodes_[index];
}

const SearchNode& NodePool::At(u32 index) const
{
    ENGINE_ASSERT(index < count_, "a node index is below Count");
    return nodes_[index];
}

NodeRef NodePool::Ref(u32 index) const
{
    ENGINE_ASSERT(index < count_, "a node index is below Count");
    return NodeRef::Make(run_, index);
}

Status NodePool::Resolve(NodeRef ref, u32* out) const
{
    if (!ref.IsValid() || ref.Run() != run_ || ref.Node() >= count_)
    {
        return Status::Stale;
    }
    *out = ref.Node();
    return Status::Ok;
}

OpenList::OpenList(NodePool* pool) : pool_(pool)
{
    heap_.Reserve(pool->Capacity());
}

void OpenList::Clear()
{
    for (const u32 n : heap_)
    {
        pool_->At(n).heap_index = kNoNode;
    }
    heap_.Clear();
}

bool OpenList::Before(u32 a, u32 b) const
{
    const f32 ta = pool_->At(a).total;
    const f32 tb = pool_->At(b).total;
    return ta != tb ? ta < tb : a < b;
}

void OpenList::Up(u32 at)
{
    const u32 node = heap_[at];
    while (at > 0)
    {
        const u32 parent = (at - 1) / 2;
        if (!Before(node, heap_[parent]))
        {
            break;
        }
        heap_[at] = heap_[parent];
        pool_->At(heap_[at]).heap_index = at;
        at = parent;
    }
    heap_[at] = node;
    pool_->At(node).heap_index = at;
}

void OpenList::Down(u32 at)
{
    const u32 node = heap_[at];
    const u32 n = heap_.Size();
    for (;;)
    {
        u32 child = at * 2 + 1;
        if (child >= n)
        {
            break;
        }
        if (child + 1 < n && Before(heap_[child + 1], heap_[child]))
        {
            ++child;
        }
        if (!Before(heap_[child], node))
        {
            break;
        }
        heap_[at] = heap_[child];
        pool_->At(heap_[at]).heap_index = at;
        at = child;
    }
    heap_[at] = node;
    pool_->At(node).heap_index = at;
}

void OpenList::Push(u32 index)
{
    SearchNode& node = pool_->At(index);
    if (node.heap_index != kNoNode)
    {
        Up(node.heap_index);
        Down(pool_->At(index).heap_index);
        return;
    }
    heap_.Push(index);
    Up(heap_.Size() - 1);
}

u32 OpenList::Pop()
{
    if (heap_.Size() == 0)
    {
        return kNoNode;
    }
    const u32 top = heap_[0];
    pool_->At(top).heap_index = kNoNode;
    const u32 last = heap_[heap_.Size() - 1];
    heap_.Pop();
    if (heap_.Size() > 0)
    {
        heap_[0] = last;
        Down(0);
    }
    return top;
}

NavMeshQuery::NavMeshQuery(const NavMesh* mesh, u32 max_nodes) : mesh_(mesh), pool_(max_nodes), open_(&pool_) {}

Status NavMeshQuery::IsReachable(PolyRef from, PolyRef to, bool* out) const
{
    if (!mesh_->IsValidPolyRef(from) || !mesh_->IsValidPolyRef(to))
    {
        return Status::Stale;
    }
    *out = mesh_->Connected(from, to);
    return Status::Ok;
}

}  // namespace vse::nav
