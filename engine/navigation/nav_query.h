#pragma once

//! The per-thread query object: it owns the node pool and the open list the searches use and answers the point queries
//! over a loaded mesh. The mesh is read-only while queries run. Design:
//! `docs/superpowers/specs/2026-12-16-navigation-design.md`.

#include "containers/vector.h"
#include "containers/span.h"
#include "navigation/nav_coarse.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_random.h"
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
    PolyRef from;              ///< The polygon this one was entered from (null for the start): a node is one crossing.
    f32 cost = 0.0f;           ///< The cost from the start to the crossing point into this polygon.
    f32 total = 0.0f;          ///< The cost plus the heuristic: the open list's key.
    f32 x = 0.0f;              ///< The crossing point into this polygon (X).
    f32 y = 0.0f;              ///< The crossing point (Y).
    f32 z = 0.0f;              ///< The crossing point (Z).
    u32 parent = kNoNode;      ///< The node it was reached from.
    u32 heap_index = kNoNode;  ///< Its place in the open list, or `kNoNode` when it is not open.
    bool closed = false;       ///< Whether it has been expanded.
};

/// A fixed set of search nodes with a lookup by crossing (a polygon and the polygon it was entered from; null for the
/// start). Nothing is allocated after construction; `Reset` starts a new search and makes the references of the old one
/// stale.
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
    u32 Capacity() const { return static_cast<u32>(nodes_.Size()); }
    /// Finds the node of a polygon entered from another one.
    ///
    /// - Returns: the node index, or `kNoNode`.
    /// - Fails: never.
    u32 Find(PolyRef poly, PolyRef from) const;
    /// Finds or makes the node of a polygon entered from another one.
    ///
    /// - Returns: the node index, or `kNoNode` when the pool is full and the polygon has none.
    /// - Fails: as the return says.
    u32 FindOrAdd(PolyRef poly, PolyRef from);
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
    u32 Count() const { return static_cast<u32>(heap_.Size()); }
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

/// Flags of a point of a straight path.
inline constexpr u8 kStraightStart = 1;    ///< The first point.
inline constexpr u8 kStraightEnd = 2;      ///< The last point.
inline constexpr u8 kStraightOffMesh = 4;  ///< The point steps onto an off-mesh link; the next point is where it lands.

/// Options of a straight path: extra points where the path crosses a border.
inline constexpr u32 kStraightAreaCrossings = 1;  ///< A point where the path passes from one area to another.
inline constexpr u32 kStraightAllCrossings = 2;   ///< A point at every polygon border the path crosses.

/// A point of a straight path.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct StraightPoint
{
    Vec3 pos;         ///< The place.
    PolyRef poly;     ///< The polygon the path is in after this point (the last polygon for the end).
    u8 flags = 0;     ///< `kStraight...` flags.
    u32 user_id = 0;  ///< The user id of the off-mesh link this point steps onto (with `kStraightOffMesh`), else 0.
};

/// A stretch of the mesh's border on the ground plane: where an agent cannot walk on. Every segment runs so that the
/// walkable side is on the right of `a` to `b` (toward `(b.z - a.z, a.x - b.x)` in X and Z).
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct WallSegment
{
    Vec3 a;  ///< One end.
    Vec3 b;  ///< The other end.
};

/// What a ray over the mesh found.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct RaycastHit
{
    f32 t = 1.0f;      ///< How far along the segment the ray got, 0 to 1; 1 when it reached the end.
    bool hit = false;  ///< Whether a wall (or the edge of the mesh) stopped it.
    Vec3 normal;       ///< The wall's normal on the ground plane, pointing out of the mesh; zero when nothing was hit.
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

    /// Sets how many nodes a search may expand before it stops with `OutOfNodes` and the path to the best node so far
    /// (2000 at first; the setting `nav.query_budget_nodes` is the frame's shared budget, which the queued queries
    /// use).
    ///
    /// - Param expansions: at least 1.
    /// - Fails: never; 0 is taken as 1.
    void SetBudget(u32 expansions) { budget_ = expansions < 1 ? 1u : expansions; }
    /// Returns the expansion budget of a search.
    ///
    /// - Fails: never.
    u32 Budget() const { return budget_; }

    /// Finds the cheapest route over polygons from one to another: A* over crossings (a node is a polygon entered from
    /// a neighbour, at the middle of the shared edge), the cost of a stretch its length times the area cost of the
    /// polygon it lies in, a heuristic that is the straight distance times the cheapest area cost (so it never
    /// overestimates), and ties broken by the order nodes were reached in: the same inputs give the same path on every
    /// run. A polygon with `kFlagDisabled` or that the filter does not pass is never entered.
    ///
    /// - Param start: the polygon the route starts in.
    /// - Param end: the polygon it ends in.
    /// - Param start_pos: where in `start` it starts; finite.
    /// - Param end_pos: where in `end` it ends; finite.
    /// - Param filter: a valid filter whose agent type is the tiles' agent type.
    /// - Param path: receives the polygons from `start` to `end` (or to the node nearest the goal when it is not
    ///   reached), each next to the one before; replaced; not null.
    /// - Param cost: receives the cost of the route to `end_pos` (to the last node's position for a partial route); may
    ///   be null.
    /// - Returns: `Ok` when the goal was reached; `PartialPath` when no route exists (the path leads to the node
    ///   nearest the goal); `OutOfNodes` when the budget or the node pool ran out first (the path leads to the nearest
    ///   node so far); `Stale` for a reference that is not valid; `NotFound` when the start or the end is not one the
    ///   filter passes; `InvalidParam` for a number that is not finite, a bad filter or another agent type.
    /// - Ownership: `path` is written during the call; nothing is kept.
    /// - Fails: as the return says; `path` is empty on `Stale`, `NotFound` and `InvalidParam`.
    Status FindPath(PolyRef start, PolyRef end, const Vec3& start_pos, const Vec3& end_pos, const Filter& filter,
                    Vector<PolyRef>* path, f32* cost);

    /// Tells the query to plan long routes over a coarse graph: a path search whose start and goal are more than
    /// `far_tiles` tiles apart (the larger of the two differences in tile column and row) first finds a route over the
    /// graph, then runs the polygon search among the parts of tiles that route passes through. A goal nearer than that
    /// is searched as before. The graph only guides the search: when the guided search finds no route, the search runs
    /// again without it, so whether a route is found never depends on the graph. A graph that is not current (the mesh
    /// changed since `CoarseGraph::Sync`) is ignored.
    ///
    /// - Param graph: a graph synced with the mesh, or null for no coarse search; borrowed.
    /// - Param far_tiles: the distance in tiles beyond which the graph is used; at least 1 (0 is taken as 1).
    /// - Ownership: borrows the graph, which must outlive the query or be replaced.
    /// - Fails: never.
    void SetCoarse(const CoarseGraph* graph, u32 far_tiles)
    {
        coarse_graph_ = graph;
        far_tiles_ = far_tiles < 1 ? 1u : far_tiles;
    }
    /// Returns whether the last path search ran over the coarse graph (and did not fall back).
    ///
    /// - Fails: never.
    bool UsedCoarse() const { return slice_.restricted; }
    /// Reports the tile the last path search needed: the tile the world has (`NavMesh::SetTileKnown`) that is not
    /// loaded, whose border the search reached, the one nearest the goal. A caller that gets `PartialPath` or
    /// `OutOfNodes` loads it and searches again.
    ///
    /// - Param tile: receives the tile coordinate; not null.
    /// - Returns: whether a missing tile was reached.
    /// - Ownership: the outputs are written during the call.
    /// - Fails: as the return says.
    bool RequiredTile(TileCoord* tile) const
    {
        if (!slice_.need)
        {
            return false;
        }
        *tile = slice_.need_tile;
        return true;
    }

    /// Starts a search that runs in slices: the same search as `FindPath`, spread over calls to `UpdateSliced`, so a
    /// long one never stalls a frame. Starting another search, `FindPath`, `MoveAlongSurface` or `FindPolysAround` on
    /// the same query drops this one (`UpdateSliced` then says `InvalidParam`).
    ///
    /// - Param start: the polygon the route starts in.
    /// - Param end: the polygon it ends in.
    /// - Param start_pos: where in `start` it starts; finite.
    /// - Param end_pos: where in `end` it ends; finite.
    /// - Param filter: a valid filter whose agent type is the tiles' agent type; copied.
    /// - Returns: `Ok` when the search is ready; `Stale`, `NotFound` or `InvalidParam` as `FindPath` says (and no
    ///   search is running then).
    /// - Ownership: the filter is copied; nothing else is kept.
    /// - Fails: as the return says.
    Status InitSliced(PolyRef start, PolyRef end, const Vec3& start_pos, const Vec3& end_pos, const Filter& filter);

    /// Runs a sliced search for at most a number of node expansions.
    ///
    /// - Param max_expansions: the most expansions to make in this call; the expansions of all calls together stop at
    ///   `SetBudget`.
    /// - Param used: receives the expansions made; not null.
    /// - Returns: `InProgress` when the slice ended with the search unfinished; else the final result as `FindPath`
    ///   reports it (`Ok`, `PartialPath`, `OutOfNodes`), or `Stale` when a tile the search met was replaced or removed
    ///   since it started (the search is then over); `InvalidParam` when no search is running.
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    Status UpdateSliced(u32 max_expansions, u32* used);

    /// Reads the result of a finished sliced search and ends it.
    ///
    /// - Param path: receives the polygons as `FindPath` gives them; replaced; not null.
    /// - Param cost: receives the cost; may be null.
    /// - Returns: the final status `UpdateSliced` reported; `InvalidParam` when no search has finished.
    /// - Ownership: `path` is written during the call; nothing is kept.
    /// - Fails: as the return says; `path` is empty unless the status is `Ok`, `PartialPath` or `OutOfNodes`.
    Status FinalizeSliced(Vector<PolyRef>* path, f32* cost);

    /// Pulls a polygon corridor tight into the straight path an agent walks (the funnel algorithm over the corridor's
    /// portals): the corners of the shortest path inside the corridor.
    ///
    /// - Param start: where the path starts; clamped to the first polygon.
    /// - Param end: where it ends; clamped to the last polygon.
    /// - Param corridor: polygons from the start to the end, each next to the one before (a result of `FindPath`).
    /// - Param options: `kStraightAreaCrossings` and `kStraightAllCrossings` or 0.
    /// - Param out: receives the points, the first with `kStraightStart` and the last with `kStraightEnd`; replaced.
    /// - Param filter: the filter the corridor was found with, or null; where two polygons are joined by several
    ///   off-mesh links it picks the link by the filter's flags and area costs, as the search did (null: by length).
    /// - Returns: `Ok`; `InvalidParam` for an empty corridor, a position that is not finite or two polygons that do not
    ///   touch; `Stale` for a reference that is not valid.
    /// - Ownership: `out` is written during the call; nothing is kept.
    /// - Fails: as the return says; `out` is empty then.
    Status FindStraightPath(const Vec3& start, const Vec3& end, Span<const PolyRef> corridor, u32 options,
                            Vector<StraightPoint>* out, const Filter* filter = nullptr) const;

    /// Walks the surface along a segment from a polygon until a wall or the end.
    ///
    /// - Param start: the polygon the segment starts in.
    /// - Param from: where it starts, over `start`; a segment that never touches `start` is a hit at `t` 0.
    /// - Param to: where it ends.
    /// - Param filter: a valid filter; a neighbour it does not pass (or a disabled one) is a wall.
    /// - Param hit: receives the result; not null.
    /// - Param visited: receives the polygons walked through, the start first; may be null; replaced.
    /// - Returns: `Ok`; `Stale`; `NotFound` when the filter refuses `start`; `InvalidParam` for a position that is not
    ///   finite, a bad filter or a start of another agent type; `OutOfNodes` when the walk passed 4096 polygons.
    /// - Ownership: the outputs are written during the call; nothing is kept.
    /// - Fails: as the return says.
    Status Raycast(PolyRef start, const Vec3& from, const Vec3& to, const Filter& filter, RaycastHit* hit,
                   Vector<PolyRef>* visited) const;

    /// Moves a position toward a target along the surface, sliding along walls: the nearest reachable place to the
    /// target among the polygons near the segment. When the flood meets no wall and does not hold the target, the
    /// result is the start position clamped onto the start polygon.
    ///
    /// - Param start: the polygon the move starts in.
    /// - Param from: where it starts.
    /// - Param to: the target.
    /// - Param filter: a valid filter.
    /// - Param result: receives the place reached; not null.
    /// - Param visited: receives the polygons from the start to the one the place is in; may be null; replaced.
    /// - Returns: `Ok`; `Stale`; `InvalidParam`; `OutOfNodes` when the pool filled (the result is still the best
    /// found).
    /// - Ownership: the outputs are written during the call; nothing is kept.
    /// - Fails: as the return says.
    Status MoveAlongSurface(PolyRef start, const Vec3& from, const Vec3& to, const Filter& filter, Vec3* result,
                            Vector<PolyRef>* visited);

    /// Finds the polygons within a radius of a point that are reached from a polygon, in the order the flood found
    /// them.
    ///
    /// - Param start: the polygon to flood from.
    /// - Param center: the middle of the circle on the ground plane.
    /// - Param radius: not negative, finite.
    /// - Param filter: a valid filter.
    /// - Param out: receives the polygons, the start first; replaced; not null.
    /// - Returns: `Ok`; `Stale`; `NotFound` when the filter refuses `start`; `InvalidParam`; `OutOfNodes` when the pool
    ///   filled (the list is partial).
    /// - Ownership: `out` is written during the call; nothing is kept.
    /// - Fails: as the return says.
    Status FindPolysAround(PolyRef start, const Vec3& center, f32 radius, const Filter& filter, Vector<PolyRef>* out);

    /// Finds the stretches of the mesh's border near a place: the edges of the polygons within a radius that lead
    /// nowhere (no neighbour, no link) or only to a polygon the filter refuses.
    ///
    /// - Param start: the polygon to flood from.
    /// - Param center: the middle of the circle on the ground plane.
    /// - Param radius: not negative, finite.
    /// - Param filter: a valid filter.
    /// - Param out: receives the segments, polygon by polygon in the order of `FindPolysAround`, edge by edge;
    /// replaced.
    /// - Returns: as `FindPolysAround`; on `OutOfNodes` the segments of the polygons found are given.
    /// - Ownership: `out` is written during the call; nothing is kept.
    /// - Fails: as the return says; `out` is empty unless the status is `Ok` or `OutOfNodes`.
    Status FindWallSegments(PolyRef start, const Vec3& center, f32 radius, const Filter& filter,
                            Vector<WallSegment>* out);

    /// Picks a random place on the mesh, polygons weighted by their area. The cost is linear in the polygons of the
    /// agent type (two passes), so it suits spawning, not hundreds of calls a frame.
    ///
    /// - Param filter: a valid filter; its agent type picks the tiles.
    /// - Param random: the stream to draw from; not null.
    /// - Param ref: receives the polygon; not null.
    /// - Param point: receives the place; may be null.
    /// - Returns: `Ok`, `InvalidParam`, or `NotFound` when no polygon passes.
    /// - Ownership: the outputs are written during the call.
    /// - Fails: as the return says.
    Status FindRandomPoint(const Filter& filter, NavRandom* random, PolyRef* ref, Vec3* point) const;

    /// Picks a random place within a radius of a point, drawn evenly from the part of the circle that lies over the
    /// polygons reached from a polygon.
    ///
    /// - Param start: the polygon to flood from.
    /// - Param center: the middle of the circle on the ground plane.
    /// - Param radius: above zero, finite.
    /// - Param filter: a valid filter.
    /// - Param random: the stream to draw from; not null.
    /// - Param ref: receives the polygon; not null.
    /// - Param point: receives the place; may be null.
    /// - Returns: `Ok`; `Stale`; `InvalidParam`; `NotFound` when the filter refuses `start` or the circle
    ///   held no place of the mesh in 32 tries.
    /// - Ownership: the outputs are written during the call.
    /// - Fails: as the return says.
    Status FindRandomPointAround(PolyRef start, const Vec3& center, f32 radius, const Filter& filter, NavRandom* random,
                                 PolyRef* ref, Vec3* point);

    /// Checks that a polygon route can still be walked: every polygon is valid and passes the filter, and each is
    /// joined to the next by an edge, a tile link or an open off-mesh link the filter passes. A door that was closed
    /// since the route was found makes it invalid.
    ///
    /// - Param path: the polygons of a route.
    /// - Param filter: a valid filter.
    /// - Returns: `Ok`; `Stale` for a reference that is not valid; `NotFound` when a polygon is refused by the filter
    /// or
    ///   two neighbours are no longer joined; `InvalidParam` for a bad filter, an agent type that is not the polygons',
    ///   or an empty route.
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    Status IsPathValid(Span<const PolyRef> path, const Filter& filter) const;

    /// Answers whether any route joins two polygons, by their components: walking and two-way links count, a one-way
    /// link (a drop) does not, so `true` is a promise of a route both ways, and `false` does not rule out a one-way
    /// one.
    ///
    /// - Param from: a polygon reference.
    /// - Param to: a polygon reference.
    /// - Param out: receives the answer; not null.
    /// - Returns: `Ok`, or `Stale` when either reference is not valid.
    /// - Fails: as the return says.
    /// - Ownership: the outputs are written during the call; nothing is kept.
    Status IsReachable(PolyRef from, PolyRef to, bool* out) const;

private:
    Status StraightSegment(const Vec3& start, const Vec3& end, Span<const PolyRef> corridor, u32 options, u8 start_flag,
                           u8 end_flag, Vector<StraightPoint>* out) const;
    Status Flood(PolyRef start, const Vec3& center, f32 radius, const Filter& filter, bool* full);

    const NavMesh* mesh_;
    // The state of a sliced search between calls.
    struct SlicedSearch
    {
        bool active = false;
        bool done = false;
        bool out_of_nodes = false;
        bool pool_full = false;
        Status status = Status::Ok;
        Filter filter;
        PolyRef end;
        Vec3 end_pos;
        f32 scale = 1.0f;
        f32 best_h = 0.0f;
        u32 best = kNoNode;
        u32 goal = kNoNode;
        u32 expansions = 0;
        PolyRef start;
        Vec3 start_pos;
        bool restricted = false;  // the search stays among the parts of the coarse route
        bool need = false;        // a tile that is not loaded was reached
        TileCoord need_tile;
        f32 need_h = 0.0f;
    };

    void SeedSearch(PolyRef start, const Vec3& start_pos, const Vec3& end_pos);

    NodePool pool_;
    OpenList open_;
    SlicedSearch slice_;
    u32 budget_ = 2000;
    const CoarseGraph* coarse_graph_ = nullptr;
    u32 far_tiles_ = 4;
    CoarseScratch coarse_;
    Vector<u8> allowed_;  // per coarse node: on the route the restricted search follows
};

}  // namespace vse::nav
