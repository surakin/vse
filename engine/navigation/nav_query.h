#pragma once

//! The per-thread query object: it owns the node pool and the open list the searches use and answers the point queries
//! over a loaded mesh. The mesh is read-only while queries run. Design:
//! `docs/superpowers/specs/2026-12-16-navigation-design.md`.

#include "containers/vector.h"
#include "navigation/nav_mesh.h"
#include "navigation/refs.h"
#include "navigation/status.h"
#include "types.h"

namespace vse::nav
{

/// What `NodePool::Find` returns for a polygon with no node.
inline constexpr u32 kNoNode = 0xFFFFFFFFu;

/// The most nodes a pool may hold.
inline constexpr u32 kMaxPoolNodes = 1u << 20;

/// A node of a running search: a polygon reached, what it cost and where it came from.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct SearchNode
{
    PolyRef poly;              ///< The polygon.
    f32 cost = 0.0f;           ///< The cost from the start to the crossing point into this polygon.
    f32 total = 0.0f;          ///< The cost plus the heuristic: the open list's key.
    f32 x = 0.0f;              ///< The crossing point into this polygon (X).
    f32 y = 0.0f;              ///< The crossing point (Y).
    f32 z = 0.0f;              ///< The crossing point (Z).
    u32 parent = kNoNode;      ///< The node it was reached from.
    u32 heap_index = kNoNode;  ///< Its place in the open list, or `kNoNode` when it is not open.
    bool closed = false;       ///< Whether it has been expanded.
};

/// A fixed set of search nodes with a lookup by polygon. Nothing is allocated after construction; `Reset` starts a new
/// search and makes the references of the old one stale.
///
/// - Thread-safety: thread-compatible; one query uses one pool.
/// - Ownership: owns its storage.
class NodePool
{
public:
    /// Makes a pool of `capacity` nodes.
    ///
    /// - Param capacity: 1 to `kMaxPoolNodes`; a value outside is clamped.
    /// - Fails: never.
    explicit NodePool(u32 capacity);

    /// Forgets every node and starts a new run.
    ///
    /// - Fails: never.
    void Reset();
    /// Returns the number of nodes in use.
    ///
    /// - Fails: never.
    u32 Count() const { return count_; }
    /// Returns the capacity.
    ///
    /// - Fails: never.
    u32 Capacity() const { return nodes_.Size(); }
    /// Finds the node of a polygon.
    ///
    /// - Returns: the node index, or `kNoNode`.
    /// - Fails: never.
    u32 Find(PolyRef poly) const;
    /// Finds or makes the node of a polygon.
    ///
    /// - Returns: the node index, or `kNoNode` when the pool is full and the polygon has none.
    /// - Fails: as the return says.
    u32 FindOrAdd(PolyRef poly);
    /// Returns a node.
    ///
    /// - Param index: below `Count()`.
    /// - Aborts: `index` is out of range.
    SearchNode& At(u32 index);
    /// Returns a node.
    ///
    /// - Param index: below `Count()`.
    /// - Aborts: `index` is out of range.
    const SearchNode& At(u32 index) const;
    /// Returns the reference of a node in this run.
    ///
    /// - Param index: below `Count()`.
    /// - Aborts: `index` is out of range.
    NodeRef Ref(u32 index) const;
    /// Finds the node a reference names.
    ///
    /// - Param ref: a reference from this pool.
    /// - Param out: receives the index; not null.
    /// - Returns: `Ok`, or `Stale` for a reference of an earlier run or beyond the nodes in use.
    /// - Fails: as the return says.
    /// - Ownership: the outputs are written during the call; nothing is kept.
    Status Resolve(NodeRef ref, u32* out) const;

private:
    Vector<SearchNode> nodes_;
    Vector<u32> table_;
    Vector<u32> at_;  // the table place of each node, so a reset clears only what was used
    u32 count_ = 0;
    u32 run_ = 1;
};

/// A binary min-heap of nodes by `total`, ties broken by the smaller node index, so the order does not depend on how
/// the nodes were pushed.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: borrows the pool it orders; the pool must outlive it.
class OpenList
{
public:
    /// Makes a list over a pool.
    ///
    /// - Param pool: not null.
    /// - Ownership: borrows the pool.
    explicit OpenList(NodePool* pool);

    /// Empties the list; its nodes are no longer open.
    ///
    /// - Fails: never.
    void Clear();
    /// Returns whether it holds nothing.
    ///
    /// - Fails: never.
    bool Empty() const { return heap_.Size() == 0; }
    /// Returns the number of nodes in it.
    ///
    /// - Fails: never.
    u32 Count() const { return heap_.Size(); }
    /// Adds a node, or moves it to its new place when it is already in (its `total` changed).
    ///
    /// - Param index: a node of the pool.
    /// - Fails: never; it reserves the pool's capacity at construction and allocates nothing later.
    void Push(u32 index);
    /// Removes and returns the node with the smallest key.
    ///
    /// - Returns: the node index, or `kNoNode` when empty.
    /// - Fails: as the return says.
    u32 Pop();

private:
    bool Before(u32 a, u32 b) const;
    void Up(u32 at);
    void Down(u32 at);

    NodePool* pool_;
    Vector<u32> heap_;
};

/// A query over a mesh. Make one per thread and reuse it.
///
/// - Thread-safety: thread-compatible; several queries may read one mesh at once while nothing changes it.
/// - Ownership: borrows the mesh, which must outlive it and must not change while a query runs.
class NavMeshQuery
{
public:
    /// Makes a query.
    ///
    /// - Param mesh: not null.
    /// - Param max_nodes: the node pool size, 1 to `kMaxPoolNodes`.
    /// - Ownership: borrows the mesh.
    NavMeshQuery(const NavMesh* mesh, u32 max_nodes);
    NavMeshQuery(const NavMeshQuery&) = delete;
    NavMeshQuery& operator=(const NavMeshQuery&) = delete;

    /// Returns the mesh.
    ///
    /// - Fails: never.
    const NavMesh& Mesh() const { return *mesh_; }
    /// Returns the node pool.
    ///
    /// - Fails: never.
    NodePool& Pool() { return pool_; }
    /// Returns the open list.
    ///
    /// - Fails: never.
    OpenList& Open() { return open_; }

    /// As `NavMesh::FindNearestPoly`.
    ///
    /// - Fails: as `NavMesh::FindNearestPoly`.
    /// - Ownership: the outputs are written during the call; nothing is kept.
    Status FindNearestPoly(const Vec3& center, const Vec3& extents, const Filter& filter, PolyRef* out,
                           Vec3* point) const
    {
        return mesh_->FindNearestPoly(center, extents, filter, out, point);
    }
    /// As `NavMesh::ClosestPointOnPoly`.
    ///
    /// - Fails: as `NavMesh::ClosestPointOnPoly`.
    /// - Ownership: the outputs are written during the call; nothing is kept.
    Status ClosestPointOnPoly(PolyRef ref, const Vec3& pos, Vec3* closest, bool* over_poly) const
    {
        return mesh_->ClosestPointOnPoly(ref, pos, closest, over_poly);
    }
    /// As `NavMesh::PolyHeight`.
    ///
    /// - Fails: as `NavMesh::PolyHeight`.
    /// - Ownership: the outputs are written during the call; nothing is kept.
    Status PolyHeight(PolyRef ref, const Vec3& pos, f32* y) const { return mesh_->PolyHeight(ref, pos, y); }

    /// Answers whether any route joins two polygons, by their components.
    ///
    /// - Param from: a polygon reference.
    /// - Param to: a polygon reference.
    /// - Param out: receives the answer; not null.
    /// - Returns: `Ok`, or `Stale` when either reference is not valid.
    /// - Fails: as the return says.
    /// - Ownership: the outputs are written during the call; nothing is kept.
    Status IsReachable(PolyRef from, PolyRef to, bool* out) const;

private:
    const NavMesh* mesh_;
    NodePool pool_;
    OpenList open_;
};

}  // namespace vse::nav
