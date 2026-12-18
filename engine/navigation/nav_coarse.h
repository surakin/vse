#pragma once

//! A coarse graph over the tiles of a mesh, for long searches: its nodes are the connected parts of each tile (the
//! polygons of a tile that join inside it), its edges the links across tile borders. A search over it names the parts
//! a long route passes through; the polygon search then looks only at those parts.

#include "containers/vector.h"
#include "navigation/nav_mesh.h"
#include "navigation/refs.h"
#include "navigation/status.h"
#include "types.h"

namespace vse::nav
{

/// What `CoarseGraph::NodeOf` returns for a polygon with no node.
inline constexpr u32 kNoCoarseNode = 0xFFFFFFFFu;

/// The working memory of a search over a coarse graph; one per query, reused.
///
/// - Thread-safety: thread-compatible; one query uses one.
/// - Ownership: owns its storage.
struct CoarseScratch
{
    Vector<f32> cost;    ///< The cost to reach each node.
    Vector<u32> parent;  ///< The node each was reached from.
    Vector<u8> state;    ///< 0 for unseen, 1 for open, 2 for closed.
    /// An open node and the key it was pushed with.
    ///
    /// - Thread-safety: thread-compatible plain data.
    /// - Ownership: plain data.
    struct Item
    {
        f32 key = 0.0f;  ///< The cost so far plus the distance to the goal.
        u32 node = 0;    ///< The node.
    };
    Vector<Item> heap;  ///< The open nodes, as a binary heap.
    Vector<u32> route;  ///< The nodes of the last route, start first.
};

/// The coarse graph of a mesh. It is built and brought up to date at a sync point with `Sync`, which rebuilds only the
/// tiles that changed and their four neighbours, and read by searches (`NavMeshQuery::SetCoarse`) while the mesh does
/// not change.
///
/// - Thread-safety: thread-compatible; const methods may run on several threads while nothing calls `Sync`.
/// - Ownership: owns its tables; reads the mesh it is synced with but keeps no pointer to it.
class CoarseGraph
{
public:
    /// Makes an empty graph.
    ///
    /// - Fails: never.
    CoarseGraph() = default;

    /// Brings the graph up to date with a mesh: builds the parts of the tiles that were added, replaced or removed
    /// since the last call and the edges of those tiles and their neighbours.
    ///
    /// - Param mesh: a mesh with a grid.
    /// - Ownership: nothing is kept.
    /// - Fails: never.
    void Sync(const NavMesh& mesh);
    /// Returns whether the graph describes the mesh as it is now (false for another mesh object than the one synced).
    ///
    /// - Fails: never.
    bool IsCurrent(const NavMesh& mesh) const { return built_ && built_for_ == &mesh && revision_ == mesh.Revision(); }
    /// Returns the number of nodes.
    ///
    /// - Fails: never.
    u32 NodeCount() const { return node_count_; }
    /// Returns the node of a polygon.
    ///
    /// - Param ref: a polygon of the mesh the graph was synced with, with no change since.
    /// - Returns: the node, or `kNoCoarseNode` for a reference that names no part.
    /// - Fails: as the return says.
    u32 NodeOf(PolyRef ref) const;
    /// Returns the tile coordinate of a node.
    ///
    /// - Param node: below `NodeCount()`.
    /// - Param grid: the mesh's grid.
    /// - Returns: the coordinate.
    /// - Aborts: `node` is out of range.
    TileCoord TileOfNode(u32 node, const TileGrid& grid) const;
    /// Finds the cheapest route over nodes from one to another (A* over the edges, the cost the distance between the
    /// middles of the parts).
    ///
    /// - Param from: the start node.
    /// - Param to: the goal node.
    /// - Param goal_pos: the goal's position, for the search's direction.
    /// - Param scratch: working memory; its `route` receives the nodes from `from` to `to`, replaced.
    /// - Returns: `Ok`; `NotFound` when no route joins them; `InvalidParam` for a node out of range.
    /// - Ownership: the outputs are written during the call.
    /// - Fails: as the return says; `scratch->route` is empty then.
    Status FindRoute(u32 from, u32 to, const Vec3& goal_pos, CoarseScratch* scratch) const;

private:
    struct Edge
    {
        u32 slot = 0;
        u32 comp = 0;
        f32 cost = 0.0f;
    };
    struct Entry
    {
        u32 key = 0;      // the slot's stamp when its parts were built, 0 for no tile
        u64 sig = ~0ull;  // what the edges were built from
        u32 comp_count = 0;
        Vector<u16> comp_of;  // the part of each polygon
        Vector<Vec3> center;  // the middle of each part
        Vector<u32> edge_first;
        Vector<Edge> edges;
    };

    void BuildParts(const NavMesh& mesh, u32 slot);
    void BuildEdges(const NavMesh& mesh, u32 slot);
    u32 SlotOfNode(u32 node, u32* comp) const;

    Vector<Entry> entries_;
    Vector<u32> first_;  // the first node of each slot; one more entry than slots
    u32 node_count_ = 0;
    u32 revision_ = 0;
    const NavMesh* built_for_ = nullptr;  // the mesh the graph was synced with (identity only, never read)
    bool built_ = false;
    u32 tiles_x_ = 0;
    u32 tile_count_ = 0;
};

}  // namespace vse::nav
