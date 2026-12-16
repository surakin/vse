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
    Vec3 low;                           ///< The lowest corner of the box around it and its detail.
    Vec3 high;                          ///< The highest corner of that box.
};

/// A tile of the loaded mesh, in world coordinates.
///
/// - Thread-safety: thread-compatible; the mesh owns it and changes it only when a tile is added, removed or relinked.
/// - Ownership: owned by the mesh.
struct NavTile
{
    TileCoord coord;                ///< Where the tile is in the grid.
    u32 agent = 0;                  ///< The agent type the tile was baked for.
    Vector<Vec3> verts;             ///< The corners in world space.
    Vector<PolyVertex> cells;       ///< The same corners in cells of the tile and voxels, as baked (exact for linking).
    Vector<NavPoly> polys;          ///< The polygons.
    Vector<NavLink> links;          ///< The links across tile borders, grouped by polygon in edge order.
    Vector<DetailPoly> detail;      ///< The detail of each polygon (empty when the tile has none).
    Vector<Vec3> detail_verts;      ///< The detail vertices in world space.
    Vector<DetailTri> detail_tris;  ///< The detail triangles.
    Vector<u32> component;          ///< The connected component of each polygon, from 1.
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
    /// - Param view: an opened blob.
    /// - Returns: `Ok`, or the failure of `Init`; a tile that cannot be added leaves the mesh empty.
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

    /// Returns the grid.
    ///
    /// - Fails: never.
    const TileGrid& Grid() const { return grid_; }
    /// Returns the number of agent types.
    ///
    /// - Fails: never.
    u32 AgentCount() const { return agents_.Size(); }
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
    /// Returns whether two polygons share a component: whether any route exists, ignoring filters.
    ///
    /// - Fails: never.
    bool Connected(PolyRef a, PolyRef b) const;

    /// Returns a hash of every tile's links (tile and polygon indices, edges and stretches), in tile order: equal for
    /// equal meshes whatever order the tiles were added in or replaced.
    ///
    /// - Fails: never.
    u64 LinkTableHash() const;

private:
    struct Slot
    {
        u32 salt = 0;
        bool present = false;
        NavTile tile;
    };

    Status InitFrom(const TileGrid& grid, Span<const AgentType> agents);
    u32 SlotIndex(u32 agent, TileCoord coord) const;
    const Slot* SlotOf(PolyRef ref) const;
    template <class Reader> Status AddFrom(u32 agent, const Reader& reader, TileCoord coord, TileRef* out, bool update);
    void Relink(u32 slot_index);
    void RelinkAround(u32 agent, TileCoord coord);
    void UpdateComponents();
    PolyRef RefOf(u32 slot_index, u32 poly) const;

    TileGrid grid_;
    Vector<AgentType> agents_;
    Vector<Slot> slots_;
    u32 tile_count_ = 0;
};

}  // namespace vse::nav
