#pragma once

//! The loaded navigation mesh: baked tiles linked into one surface, and the point queries every other part of
//! navigation uses. Design: `docs/superpowers/specs/2026-12-16-navigation-design.md`; guide:
//! `docs/guide/navigation.md`.

#include "containers/vector.h"
#include "math/geometry.h"
#include "navigation/nav_bake.h"
#include "navigation/nav_blob.h"
#include "navigation/nav_types.h"
#include "navigation/refs.h"
#include "navigation/status.h"
#include "navigation/tile_grid.h"
#include "types.h"

namespace vse::nav
{

/// A link from a polygon across a tile border to a polygon of the next tile.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct NavLink
{
    PolyRef ref;       ///< The polygon across the border.
    u8 edge = 0;       ///< The edge of this polygon the link leaves by (corner `edge` to `edge + 1`).
    u8 side = 0;       ///< The side of the tile: 0 for -X, 1 for +Z, 2 for +X, 3 for -Z.
    f32 t_min = 0.0f;  ///< Where the shared stretch starts along the edge, 0 at corner `edge` and 1 at the next.
    f32 t_max = 1.0f;  ///< Where the shared stretch ends along the edge; above `t_min`.
};

/// A way out of a polygon over an off-mesh link: to a polygon anywhere in the mesh.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct NavOffMeshConn
{
    u32 poly = 0;   ///< The index of the polygon it leaves, in the tile.
    PolyRef to;     ///< The polygon it lands in.
    Vec3 from_pos;  ///< Where the agent steps onto the link, on this polygon.
    Vec3 to_pos;    ///< Where it lands, on `to`.
    u32 link = 0;   ///< The link's id (see `NavMesh::AddOffMeshLink`).
};

/// A polygon of a loaded tile: up to six corners, convex, wound as the baker made it.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct NavPoly
{
    u16 verts[kMaxPolyVerts] = {};      ///< Indices into the tile's vertices.
    u16 neighbors[kMaxPolyVerts] = {};  ///< Per edge: the polygon across it in this tile, `kNoNeighbor`, or a portal.
    u8 count = 0;                       ///< The number of corners, 3 to `kMaxPolyVerts`.
    u8 area = 0;                        ///< The area id.
    u16 flags = 0;                      ///< The flags a filter reads.
    u16 region = 0;                     ///< The region the baker cut it from.
    u32 first_link = 0;                 ///< The first of its links in the tile's link table.
    u32 link_count = 0;                 ///< Its links across tile borders.
    u32 off_first = 0;                  ///< The first of its off-mesh connections in the tile's table.
    u32 off_count = 0;                  ///< Its off-mesh connections.
    Vec3 low;                           ///< The lowest corner of the box around it and its detail.
    Vec3 high;                          ///< The highest corner of that box.
};

/// A tile of the loaded mesh, in world coordinates.
///
/// - Thread-safety: thread-compatible; the mesh owns it and changes it only when a tile is added, removed or relinked.
/// - Ownership: owned by the mesh.
struct NavTile
{
    TileCoord coord;           ///< Where the tile is in the grid.
    u32 agent = 0;             ///< The agent type the tile was baked for.
    Vector<Vec3> verts;        ///< The corners in world space.
    Vector<PolyVertex> cells;  ///< The same corners in cells of the tile and voxels, as baked (exact for linking).
    Vector<NavPoly> polys;     ///< The polygons.
    Vector<NavLink> links;     ///< The links across tile borders, grouped by polygon in edge order.
    Vector<NavOffMeshConn>
        off_conns;                  ///< The off-mesh connections that leave this tile's polygons, grouped by polygon.
    Vector<DetailPoly> detail;      ///< The detail of each polygon (empty when the tile has none).
    Vector<Vec3> detail_verts;      ///< The detail vertices in world space.
    Vector<DetailTri> detail_tris;  ///< The detail triangles.
    Vector<u32> component;          ///< The connected component of each polygon, from 1.

    /// Returns the memory the tile holds, in bytes: the sizes of its tables.
    ///
    /// - Fails: never.
    usize Bytes() const;
};

/// The tiles of a level for one or more agent types, linked on all sides.
///
/// Tiles are added and removed by coordinate; each change relinks the tile and its four neighbours, so the links do not
/// depend on the order tiles were added in. A tile that is replaced or removed gets a new salt: every reference into it
/// is then stale. The mesh is read-only while queries run; changes belong at a sync point.
///
/// - Thread-safety: thread-compatible; const methods may run on several threads while nothing changes the mesh.
/// - Ownership: owns its tiles and a copy of the grid and the agent types.
class NavMesh
{
public:
    /// Makes an empty mesh.
    ///
    /// - Fails: never.
    NavMesh() = default;

    /// Sets the grid and the agent types of an empty mesh, dropping every tile.
    ///
    /// - Param grid: a grid with tiles.
    /// - Param agents: 1 to `kMaxAgentTypes` valid agent types.
    /// - Returns: `Ok`, `InvalidParam` for no grid, a bad agent count or an invalid agent, `Budget` when agents times
    ///   tiles is over `kMaxTiles`.
    /// - Ownership: copies the arguments.
    /// - Fails: as the return says.
    Status Init(const TileGrid& grid, Span<const AgentType> agents);

    /// Sets the mesh from a blob: its grid, its agents and every tile.
    ///
    /// - Param view: a blob opened with `NavBlobView::Open`.
    /// - Returns: `Ok`, `InvalidParam` for a view opened by range, or the failure of `Init`; a tile that cannot be
    /// added leaves the mesh empty.
    /// - Ownership: copies what it needs; the view may be released.
    /// - Fails: as the return says.
    Status LoadBlob(const NavBlobView& view);

    /// Adds a baked tile, replacing the tile of its agent and place.
    ///
    /// - Param agent: below `AgentCount()`.
    /// - Param mesh: a tile made by `BakeTileMesh` on the mesh's grid.
    /// - Param out: receives the new tile's reference; may be null.
    /// - Returns: `Ok`; `InvalidParam` for an agent or coordinate out of range or a tile of another size.
    /// - Ownership: copies the tile.
    /// - Fails: as the return says.
    Status AddTile(u32 agent, const TileMesh& mesh, TileRef* out);

    /// Adds a tile of a blob, replacing the tile of its agent and place.
    ///
    /// - Param agent: below `AgentCount()`.
    /// - Param view: the tile.
    /// - Param coord: where it goes.
    /// - Param out: receives the new tile's reference; may be null.
    /// - Returns: `Ok`; `InvalidParam` as for `AddTile`.
    /// - Ownership: copies the tile.
    /// - Fails: as the return says.
    Status AddTileView(u32 agent, const NavTileView& view, TileCoord coord, TileRef* out);

    /// Removes a tile: every reference into it becomes stale.
    ///
    /// - Param agent: below `AgentCount()`.
    /// - Param coord: inside the grid.
    /// - Returns: `Ok`, `InvalidParam` for an agent or coordinate out of range, `NotFound` when there is no such tile.
    /// - Fails: as the return says.
    Status RemoveTile(u32 agent, TileCoord coord);

    /// Starts a batch: tiles added or removed until `EndBatch` are linked at once, but the connected components and the
    /// off-mesh links are brought up to date only at the end, so loading many tiles costs one pass over the mesh, not
    /// one for each. Batches nest. Queries made inside a batch see components that are out of date.
    ///
    /// - Fails: never.
    void BeginBatch() { ++batch_; }
    /// Ends a batch; the outermost one brings the components and the off-mesh links up to date.
    ///
    /// - Aborts: no batch was started.
    void EndBatch();
    /// Returns a number that changes whenever a tile is added, replaced or removed (not for a flag or a door).
    ///
    /// - Fails: never.
    u32 Revision() const { return revision_; }

    /// Tells the mesh that the world has a tile that is not necessarily loaded, so a query that meets its border can
    /// say it needs it (`NavMeshQuery::RequiredTile`) instead of treating the border as a wall.
    ///
    /// - Param agent: below `AgentCount()`.
    /// - Param coord: inside the grid.
    /// - Param known: whether the world has the tile.
    /// - Returns: `Ok`, or `InvalidParam` for an agent or coordinate out of range.
    /// - Fails: as the return says.
    Status SetTileKnown(u32 agent, TileCoord coord, bool known);
    /// Returns whether the world has a tile (`SetTileKnown`) that is not loaded now.
    ///
    /// - Fails: never; false for an agent or coordinate out of range.
    bool IsTileMissing(u32 agent, TileCoord coord) const;
    /// Returns the memory a loaded tile holds, in bytes.
    ///
    /// - Param agent: an agent type.
    /// - Param coord: a tile coordinate.
    /// - Returns: the bytes, or 0 when the tile is not loaded or the arguments are out of range.
    /// - Fails: never.
    usize TileBytes(u32 agent, TileCoord coord) const;

    /// Returns the grid.
    ///
    /// - Fails: never.
    const TileGrid& Grid() const { return grid_; }
    /// Returns the number of agent types.
    ///
    /// - Fails: never.
    u32 AgentCount() const { return static_cast<u32>(agents_.Size()); }
    /// Returns an agent type.
    ///
    /// - Param index: below `AgentCount()`.
    /// - Aborts: `index` is out of range.
    const AgentType& Agent(u32 index) const;
    /// Returns the number of tiles loaded, over every agent.
    ///
    /// - Fails: never.
    u32 TileCount() const { return tile_count_; }
    /// Returns the number of polygons loaded, over every tile.
    ///
    /// - Fails: never.
    u32 PolyCount() const;

    /// Finds the reference of a tile.
    ///
    /// - Param agent: an agent type.
    /// - Param coord: a tile coordinate.
    /// - Param out: receives the reference; not null.
    /// - Returns: `Ok`, `InvalidParam` for an agent or coordinate out of range, `NotFound` for no tile.
    /// - Fails: as the return says.
    /// - Ownership: the outputs are written during the call; nothing is kept.
    Status TileRefAt(u32 agent, TileCoord coord, TileRef* out) const;
    /// Returns whether a tile reference still names a loaded tile.
    ///
    /// - Fails: never.
    bool IsValidTileRef(TileRef ref) const;
    /// Returns the tile a reference names.
    ///
    /// - Returns: the tile, or null when the reference is stale or null.
    /// - Ownership: the tile stays valid until the mesh changes.
    /// - Fails: never.
    const NavTile* Tile(TileRef ref) const;
    /// Returns the tile a polygon reference names.
    ///
    /// - Returns: the tile, or null when the reference is stale, null or names no polygon.
    /// - Ownership: the tile stays valid until the mesh changes.
    /// - Fails: never.
    const NavTile* TileOf(PolyRef ref) const;
    /// Returns the polygon a reference names.
    ///
    /// - Returns: the polygon, or null when the reference is stale or null.
    /// - Ownership: the polygon stays valid until the mesh changes.
    /// - Fails: never.
    const NavPoly* Poly(PolyRef ref) const;
    /// Makes the reference of a polygon of a tile.
    ///
    /// - Param tile: a valid tile reference.
    /// - Param poly: below the tile's polygon count.
    /// - Returns: the reference, or null for a stale tile or a polygon out of range.
    /// - Fails: never.
    PolyRef MakePolyRef(TileRef tile, u32 poly) const;

    /// Returns whether a polygon reference names a loaded polygon.
    ///
    /// - Fails: never.
    bool IsValidPolyRef(PolyRef ref) const { return Poly(ref) != nullptr; }
    /// Reads a polygon's area.
    ///
    /// - Param ref: a polygon reference.
    /// - Param out: receives the area; not null.
    /// - Returns: `Ok`, or `Stale` for a reference that is not valid.
    /// - Fails: as the return says.
    /// - Ownership: the outputs are written during the call; nothing is kept.
    Status PolyArea(PolyRef ref, AreaId* out) const;
    /// Reads a polygon's flags.
    ///
    /// - Param ref: a polygon reference.
    /// - Param out: receives the flags; not null.
    /// - Returns: `Ok`, or `Stale`.
    /// - Fails: as the return says.
    /// - Ownership: the outputs are written during the call; nothing is kept.
    Status PolyFlags(PolyRef ref, u16* out) const;
    /// Sets a polygon's flags (a door closing clears `kFlagDoor`'s walk flag, for instance) and updates the connected
    /// components.
    ///
    /// - Param ref: a polygon reference.
    /// - Param flags: the new flags.
    /// - Returns: `Ok`, or `Stale`.
    /// - Fails: as the return says.
    Status SetPolyFlags(PolyRef ref, u16 flags);

    /// Finds the polygon nearest to a point among the tiles the box around it reaches.
    ///
    /// The nearest is by the distance from the point to the polygon's surface (its detail): the height above it beyond
    /// the agent's climb when the point is over the polygon, else the distance to its border. Only polygons the filter
    /// passes whose closest point is inside the box count; ties go to the smaller reference.
    ///
    /// - Param center: the point; finite.
    /// - Param extents: the half sizes of the search box; finite, not negative, at most 1000 on each axis.
    /// - Param filter: a valid filter; its agent type picks the tiles.
    /// - Param out: receives the polygon; not null.
    /// - Param point: receives the closest point on it; may be null.
    /// - Returns: `Ok`; `InvalidParam` for a bad number or filter; `NotFound` when no polygon qualifies.
    /// - Ownership: the outputs are written during the call.
    /// - Fails: as the return says.
    Status FindNearestPoly(const Vec3& center, const Vec3& extents, const Filter& filter, PolyRef* out,
                           Vec3* point) const;
    /// Finds the closest point of a polygon to a position.
    ///
    /// - Param ref: a polygon reference.
    /// - Param pos: the position; finite.
    /// - Param closest: receives the point on the polygon's surface; not null.
    /// - Param over_poly: receives whether `pos` is over the polygon on the ground plane; may be null.
    /// - Returns: `Ok`; `Stale`; `InvalidParam` for a position that is not finite.
    /// - Fails: as the return says.
    /// - Ownership: the outputs are written during the call; nothing is kept.
    Status ClosestPointOnPoly(PolyRef ref, const Vec3& pos, Vec3* closest, bool* over_poly) const;
    /// Reads the surface height of a polygon at a place, through its detail.
    ///
    /// - Param ref: a polygon reference.
    /// - Param pos: the place (its Y is ignored); finite.
    /// - Param y: receives the height; not null.
    /// - Returns: `Ok`; `Stale`; `InvalidParam`; `NotFound` when the place is not over the polygon.
    /// - Fails: as the return says.
    /// - Ownership: the outputs are written during the call; nothing is kept.
    Status PolyHeight(PolyRef ref, const Vec3& pos, f32* y) const;

    /// Returns the connected component of a polygon: polygons joined by edges and links (a polygon with
    /// `kFlagDisabled` joins nothing) share one. Numbers start at 1 and follow the tiles' order, so they are the same
    /// whatever order the tiles were added in.
    ///
    /// - Returns: the component, or 0 for a reference that is not valid.
    /// - Fails: never.
    u32 ComponentOf(PolyRef ref) const;
    /// Returns whether two polygons share a component: whether a route exists both ways, ignoring filters: walking and
    /// two-way off-mesh links join components, one-way links (drops) do not.
    ///
    /// - Fails: never.
    bool Connected(PolyRef a, PolyRef b) const;

    /// What `OffMeshLinkInfo` reports about a link.
    ///
    /// - Thread-safety: thread-compatible plain data.
    /// - Ownership: plain data.
    struct OffMeshInfo
    {
        OffMeshLink link;       ///< The link as it was added.
        u32 agent = 0;          ///< The agent type it belongs to.
        bool enabled = true;    ///< Whether queries may cross it.
        bool resolved = false;  ///< Whether both ends sit on polygons now (a link whose tile was removed is not).
        PolyRef start_poly;     ///< The polygon the start snapped to.
        PolyRef end_poly;       ///< The polygon the end snapped to.
        Vec3 start_pos;         ///< The start on that polygon.
        Vec3 end_pos;           ///< The end on that polygon.
    };

    /// Adds an off-mesh link for an agent type. Its ends snap to the polygons of that agent type's tiles now, and again
    /// whenever a tile is added, replaced or removed.
    ///
    /// - Param agent: below `AgentCount()`.
    /// - Param link: finite positions, a radius from 0 (exclusive) to 100, an area below `kMaxAreas` that is not
    ///   `kAreaNotWalkable`, flags without `kFlagDisabled`.
    /// - Param id: receives the link's id (from 1); may be null.
    /// - Returns: `Ok`; `InvalidParam` for a bad link or agent; `NotFound` when an end is not near a polygon (nothing
    ///   is added); `Budget` when `kMaxOffMeshLinks` links are alive (ids are handed out in order, and once all have
    ///   been used the lowest removed one is used again).
    /// - Ownership: copies the link.
    /// - Fails: as the return says.
    Status AddOffMeshLink(u32 agent, const OffMeshLink& link, u32* id);
    /// Removes a link.
    ///
    /// - Param id: a link's id.
    /// - Returns: `Ok`, or `NotFound` for an id that is not held.
    /// - Fails: as the return says.
    Status RemoveOffMeshLink(u32 id);
    /// Opens or closes a link (a door): queries made afterwards cross it or not, and the components change with it. No
    /// tile is rebuilt.
    ///
    /// - Param id: a link's id.
    /// - Param enabled: whether it can be crossed.
    /// - Returns: `Ok`, or `NotFound` for an id that is not held.
    /// - Fails: as the return says.
    Status SetOffMeshLinkEnabled(u32 id, bool enabled);
    /// Finds the first link with a user id.
    ///
    /// - Param user_id: not 0.
    /// - Param id: receives the link's id; not null.
    /// - Returns: `Ok`, or `NotFound`.
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    Status FindOffMeshLink(u32 user_id, u32* id) const;
    /// Reads a link.
    ///
    /// - Param id: a link's id.
    /// - Param out: receives the state; not null.
    /// - Returns: `Ok`, or `NotFound` for an id that is not held.
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    Status OffMeshLinkInfo(u32 id, OffMeshInfo* out) const;
    /// Returns the number of links held.
    ///
    /// - Fails: never.
    u32 OffMeshLinkCount() const { return link_live_; }
    /// Returns the ids of the links held, in order of adding.
    ///
    /// - Param out: receives the ids; replaced; not null.
    /// - Ownership: nothing is kept.
    /// - Fails: never.
    void OffMeshLinkIds(Vector<u32>* out) const;
    /// Returns whether a query with a filter may cross a link: it is open, resolved and its flags pass the filter.
    ///
    /// - Param id: a link's id.
    /// - Param filter: a filter.
    /// - Returns: false for an id that is not held.
    /// - Fails: never.
    bool OffMeshLinkUsable(u32 id, const Filter& filter) const;
    /// Returns the area a link costs by, or `kAreaNotWalkable` for an id that is not held.
    ///
    /// - Fails: never.
    AreaId OffMeshLinkArea(u32 id) const;
    /// Adds one-way drop links down from the ledges of an agent type's polygons: from the middle of a wall edge to the
    /// surface found below beyond it within the agent's `max_drop` (and more than its climb down) that is in another
    /// component, one link for each pair of polygons. The links have the area `kAreaJump`, the flag `kFlagJump` and the
    /// user id 0.
    ///
    /// - Param agent: below `AgentCount()`.
    /// - Param added: receives the number of links added; may be null.
    /// - Returns: `Ok`; `InvalidParam` for an agent out of range; `Budget` when the links reach `kMaxOffMeshLinks`.
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    Status GenerateDropLinks(u32 agent, u32* added);

    /// Returns a hash of every tile's links (tile and polygon indices, edges and stretches), in tile order: equal for
    /// equal meshes whatever order the tiles were added in or replaced.
    ///
    /// - Fails: never.
    u64 LinkTableHash() const;

private:
    friend class CoarseGraph;

    struct Slot
    {
        u32 salt = 0;
        bool present = false;
        bool known = false;
        u32 stamp = 0;  // counts the changes of the slot
        NavTile tile;
    };

    Status InitFrom(const TileGrid& grid, Span<const AgentType> agents);
    u32 SlotIndex(u32 agent, TileCoord coord) const;
    const Slot* SlotOf(PolyRef ref) const;
    template <class Reader> Status AddFrom(u32 agent, const Reader& reader, TileCoord coord, TileRef* out, bool update);
    void Relink(u32 slot_index);
    void RelinkAround(u32 agent, TileCoord coord);
    void UpdateComponents();
    bool SnapLink(u32 agent_index, const OffMeshLink& def, PolyRef* sp, PolyRef* ep, Vec3* spos, Vec3* epos) const;
    bool HasLinkBetween(PolyRef from, PolyRef to) const;
    void ResolveOffMesh();
    void Refresh();
    void RefreshOrDefer();
    Status AddLinkEntry(u32 agent, const OffMeshLink& link, u32* id);
    PolyRef RefOf(u32 slot_index, u32 poly) const;

    struct LinkEntry
    {
        bool alive = false;
        bool enabled = true;
        bool resolved = false;
        u32 agent = 0;
        OffMeshLink def;
        PolyRef start_poly;
        PolyRef end_poly;
        Vec3 start_pos;
        Vec3 end_pos;
    };

    TileGrid grid_;
    Vector<AgentType> agents_;
    Vector<Slot> slots_;
    Vector<LinkEntry> links_;  // the id of a link is its index plus one
    u32 link_live_ = 0;
    u32 tile_count_ = 0;
    u32 batch_ = 0;
    bool dirty_ = false;
    u32 revision_ = 0;
};

}  // namespace vse::nav
