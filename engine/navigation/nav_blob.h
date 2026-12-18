#pragma once

// The navigation blob (`NAVM`): the baked tiles of a level for one or more agent types, as an asset. It is written
// deterministically, opened with every size, offset and index checked, and read in place.
//
// Layout of the blob's sections (little-endian):
//
//   16 header   64 bytes: tile cells, border cells (u32); cell size, cell height (f32); the world's minimum X, Y, Z and
//               top Y (f32); tiles across, tiles down, agent count, tile count, link count (u32); 12 reserved bytes
//               (zero).
//   17 agents   40 bytes each: a name of up to 15 characters, NUL padded to 16; radius, height, climb, slope, drop
//               (f32); a reserved u32 (zero).
//   18 tiles    24 bytes each, sorted by agent, then row, then column: agent, column, row, payload offset, payload
//               size, payload checksum (u32).
//   20 links    48 bytes each, only when there are any: start, end (3 f32 each), radius (f32), agent (u32), area (u8),
//               two-way (u8, 0 or 1), flags (u16), user id (u32), 8 reserved bytes (zero).
//   19 payloads each tile's payload, 8-byte aligned in the order of the directory; the padding is zero.
//
// A payload is a 32-byte header (polygon count, vertex count, detail polygon count, detail vertex count, detail
// triangle count, three zero words), then the vertices (8 bytes each), polygons (32), detail polygons (16), detail
// vertices (12) and detail triangles (4).

#include "asset/backend.h"
#include "asset/blob.h"
#include "asset/resource_id.h"
#include "asset/resource_type.h"
#include "containers/shared_bytes.h"
#include "containers/span.h"
#include "containers/vector.h"
#include "navigation/nav_bake.h"
#include "navigation/nav_types.h"
#include "navigation/status.h"
#include "navigation/tile_grid.h"
#include "types.h"

namespace vse::nav
{

/// The longest name of an agent type in a blob, in characters.
inline constexpr u32 kMaxAgentNameLength = 15;

/// What `NavBlobView::FindTile` returns for a tile the blob does not hold.
inline constexpr u32 kNoTile = 0xFFFFFFFFu;

/// An agent type of a blob: a name and its shape.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct NavAgentEntry
{
    char name[kMaxAgentNameLength + 1] = {};  ///< The name, NUL terminated, 1 to `kMaxAgentNameLength` characters.
    AgentType agent;                          ///< The agent's shape.
};

/// A baked tile and the agent type it was made for.
///
/// - Thread-safety: thread-compatible; separate values are independent.
/// - Ownership: owns its mesh.
struct BakedTile
{
    u32 agent = 0;  ///< The index of the agent type in the blob's agent list.
    TileMesh mesh;  ///< The tile.
};

/// An off-mesh link of a blob and the agent type it belongs to.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct BlobLink
{
    u32 agent = 0;     ///< The index of the agent type in the blob's agent list.
    OffMeshLink link;  ///< The link.
};

/// Writes the blob of baked tiles, with the same bytes for the same tiles.
///
/// Tiles are ordered by agent, row and column whatever the order they are given in.
///
/// - Param types: the registry; it must hold `kNavMesh`.
/// - Param id: the blob's resource id.
/// - Param grid: the grid the tiles were baked in.
/// - Param agents: 1 to `kMaxAgentTypes` agent types with distinct names; each valid.
/// - Param tiles: the tiles; each with an agent index below the agent count, a coordinate inside the grid, a mesh of
///   the grid's tile size, no two for one agent and tile; each must pass the checks `NavBlobView::Open` makes.
/// - Param out: receives the blob bytes; replaced.
/// - Param target: the target platform code of the blob header.
/// - Returns: `Ok`; `InvalidParam` naming no field: a rule above is broken; `Budget` when the blob would be too large.
/// - Ownership: the arguments are read during the call; `out` receives a copy.
/// - Fails: as the return says.
Status WriteBlob(const asset::TypeRegistry& types, asset::ResourceId id, const TileGrid& grid,
                 Span<const NavAgentEntry> agents, Span<const BakedTile> tiles, Vector<byte>* out, u32 target = 0);

/// Writes the blob of baked tiles and off-mesh links, with the same bytes for the same tiles and links (the links keep
/// the order they are given in).
///
/// - Param links: at most `kMaxOffMeshLinks`; each valid (`Validate`) with an agent index below the agent count.
/// - Returns: as the overload above; `InvalidParam` also for a bad link.
/// - Ownership: the arguments are read during the call; `out` receives a copy.
/// - Fails: as the return says.
Status WriteBlob(const asset::TypeRegistry& types, asset::ResourceId id, const TileGrid& grid,
                 Span<const NavAgentEntry> agents, Span<const BakedTile> tiles, Span<const BlobLink> links,
                 Vector<byte>* out, u32 target = 0);

/// One tile of a blob, read in place: every accessor decodes from the blob's bytes.
///
/// - Thread-safety: thread-compatible; immutable.
/// - Ownership: borrows the bytes of the `NavBlobView` it came from, which must outlive it.
class NavTileView
{
public:
    /// Makes an empty view.
    ///
    /// - Fails: never.
    NavTileView() = default;

    /// Returns the number of polygons.
    ///
    /// - Fails: never.
    u32 PolyCount() const { return polys_; }
    /// Returns the number of vertices.
    ///
    /// - Fails: never.
    u32 VertexCount() const { return verts_; }
    /// Returns the number of polygons that have detail (0, or `PolyCount()`).
    ///
    /// - Fails: never.
    u32 DetailPolyCount() const { return dpolys_; }
    /// Returns a vertex.
    ///
    /// - Param index: below `VertexCount()`.
    /// - Returns: the vertex.
    /// - Aborts: `index` is out of range.
    PolyVertex Vertex(u32 index) const;
    /// Returns a polygon.
    ///
    /// - Param index: below `PolyCount()`.
    /// - Returns: the polygon.
    /// - Aborts: `index` is out of range.
    MeshPoly Poly(u32 index) const;
    /// Returns the table entry of a polygon's detail.
    ///
    /// - Param index: below `DetailPolyCount()`.
    /// - Returns: the entry.
    /// - Aborts: `index` is out of range.
    DetailPoly DetailPolyAt(u32 index) const;
    /// Returns a detail vertex (world coordinates).
    ///
    /// - Param index: below the detail vertex count of the tile.
    /// - Returns: the position.
    /// - Aborts: `index` is out of range.
    Vec3 DetailVertex(u32 index) const;
    /// Returns a detail triangle.
    ///
    /// - Param index: below the detail triangle count of the tile.
    /// - Returns: the triangle.
    /// - Aborts: `index` is out of range.
    DetailTri DetailTriangle(u32 index) const;

private:
    friend class NavBlobView;

    const byte* base_ = nullptr;
    u32 polys_ = 0;
    u32 verts_ = 0;
    u32 dpolys_ = 0;
    u32 dverts_ = 0;
    u32 dtris_ = 0;
    u32 verts_at_ = 0;
    u32 polys_at_ = 0;
    u32 dpolys_at_ = 0;
    u32 dverts_at_ = 0;
    u32 dtris_at_ = 0;
};

/// A navigation blob validated and read in place.
///
/// `Open` checks the container, the header, the agents, the directory, every tile's checksum and every tile's
/// contents (counts, indices, areas, windings, neighbour symmetry and detail ranges) before any accessor is usable.
///
/// - Thread-safety: thread-compatible; immutable after `Open`.
/// - Ownership: shares the buffer it was opened on.
class NavBlobView
{
public:
    /// Makes an empty view.
    ///
    /// - Fails: never.
    NavBlobView() = default;

    /// Validates `bytes` as a navigation blob of the current version and keeps a share of them.
    ///
    /// - Param bytes: the blob; not null.
    /// - Param types: the registry that names the current version of the type.
    /// - Returns: `Ok`; `InvalidParam` for no bytes; `Unsupported` for a blob of another type or version; `Corrupt` for
    ///   anything else that fails a check (the container, a field outside its limits, a size or offset, a checksum, a
    ///   polygon).
    /// - Ownership: shares `bytes`.
    /// - Fails: as the return says; never aborts on any bytes.
    Status Open(const SharedBytesPtr& bytes, const asset::TypeRegistry& types);

    /// Opens a blob by range: reads the container header, the section table, the grid, the agents, the directory and
    /// the links, and checks them as `Open` does, but not one tile's payload (`ReadTile` reads and checks a tile when
    /// it is asked for). A large world so opens in a read of its directory, not of every tile.
    ///
    /// The container's content hash is not verified (that would read everything); a tile's own checksum is.
    ///
    /// - Param reader: an open resource; kept by the caller and passed again to `ReadTile`.
    /// - Param types: the registry that names the current version of the type.
    /// - Returns: `Ok`; `InvalidParam` for no reader; `Unsupported` for a blob of another type or version; `Corrupt`
    ///   for anything else that fails a check, or a read that failed.
    /// - Ownership: the reader is borrowed for the call; the view keeps the directory.
    /// - Fails: as the return says; never aborts on any bytes.
    Status OpenRanged(asset::ResourceReader* reader, const asset::TypeRegistry& types);
    /// Reads one tile of a blob opened with `OpenRanged` (or `Open`), checks its checksum and its contents, and gives a
    /// view of it.
    ///
    /// - Param reader: the resource the blob was opened on.
    /// - Param index: below `TileCount()`.
    /// - Param storage: receives the tile's bytes; replaced; the returned view reads from it.
    /// - Param out: receives the view, valid while `storage` is unchanged; not null.
    /// - Returns: `Ok`; `InvalidParam` for an index out of range, or no reader for a ranged view; `Corrupt` for a
    /// failed read, checksum or
    ///   content check.
    /// - Ownership: the outputs are written during the call.
    /// - Fails: as the return says.
    Status ReadTile(asset::ResourceReader* reader, u32 index, Vector<byte>* storage, NavTileView* out) const;
    /// Returns the size of a tile's payload in the blob, in bytes.
    ///
    /// - Param index: below `TileCount()`.
    /// - Aborts: `index` is out of range.
    u32 TilePayloadBytes(u32 index) const;
    /// Returns where a tile's payload starts in the blob, in bytes from its start.
    ///
    /// - Param index: below `TileCount()`.
    /// - Aborts: `index` is out of range.
    u64 TileByteOffset(u32 index) const;
    /// Returns whether the view was opened by range (its tiles are not in memory).
    ///
    /// - Fails: never.
    bool IsRanged() const { return ranged_; }

    /// Returns the resource id recorded in the blob.
    ///
    /// - Fails: never.
    asset::ResourceId Id() const { return id_; }
    /// Returns the grid the tiles were baked in.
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
    /// - Returns: the entry.
    /// - Aborts: `index` is out of range.
    const NavAgentEntry& Agent(u32 index) const;
    /// Returns the number of tiles.
    ///
    /// - Fails: never.
    u32 TileCount() const { return tile_count_; }
    /// Returns the agent index of a tile of the directory.
    ///
    /// - Param index: below `TileCount()`.
    /// - Returns: the agent.
    /// - Aborts: `index` is out of range.
    u32 TileAgent(u32 index) const;
    /// Returns the coordinate of a tile of the directory.
    ///
    /// - Param index: below `TileCount()`.
    /// - Returns: the tile coordinate.
    /// - Aborts: `index` is out of range.
    TileCoord TileAt(u32 index) const;
    /// Finds a tile by agent and coordinate.
    ///
    /// - Param agent: the agent index.
    /// - Param tile: the coordinate.
    /// - Returns: the directory index, or `kNoTile`.
    /// - Fails: never.
    u32 FindTile(u32 agent, TileCoord tile) const;
    /// Returns the number of off-mesh links.
    ///
    /// - Fails: never.
    u32 LinkCount() const { return static_cast<u32>(links_.Size()); }
    /// Returns an off-mesh link.
    ///
    /// - Param index: below `LinkCount()`.
    /// - Returns: the link, checked by `Open`.
    /// - Aborts: `index` is out of range.
    const BlobLink& Link(u32 index) const;
    /// Returns a tile's contents.
    ///
    /// - Param index: below `TileCount()`.
    /// - Returns: the view, valid while this view lives.
    /// - Aborts: `index` is out of range, or the view was opened by range (use `ReadTile`).
    NavTileView Tile(u32 index) const;

private:
    Status Build(ByteSpan head, ByteSpan agent_bytes, ByteSpan dir, const byte* payloads, u64 payload_size,
                 asset::ResourceId id, const asset::BlobReader* blob, ByteSpan link_section = ByteSpan());
    const byte* DirectoryBase() const;
    static NavTileView TileViewAt(const byte* payload);

    SharedBytesPtr bytes_;
    Vector<byte> meta_dir_;  // the directory, when opened by range
    bool ranged_ = false;
    u64 payload_base_ = 0;  // where the payload section starts in the resource, when opened by range
    asset::ResourceId id_;
    TileGrid grid_;
    Vector<NavAgentEntry> agents_;
    Vector<BlobLink> links_;
    u32 tile_count_ = 0;
    usize directory_ = 0;
    usize payloads_ = 0;
};

}  // namespace vse::nav
