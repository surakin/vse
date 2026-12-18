#pragma once

//! Streams the tiles of a large navigation blob into a mesh: the blob is opened by range (its directory only), tiles
//! are read when a caller needs them and removed again, least recently needed first, when the tiles in memory pass a
//! budget. The streamer has no policy of its own about which tiles matter: the world, the crowd or a query calls
//! `Need` for the tiles it uses, and `Update` (at a sync point) does the loads and the evictions.

#include "asset/backend.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "navigation/nav_blob.h"
#include "navigation/nav_mesh.h"
#include "navigation/status.h"
#include "types.h"

namespace vse::nav
{

/// The limits of a `TileStreamer`.
///
/// - Thread-safety: thread-compatible plain data.
struct TileStreamConfig
{
    u64 memory_bytes = 256ull << 20;  ///< The memory the loaded tiles may take (`nav.tile_memory_mb` times 1 MiB).
    u32 loads_per_update = 64;        ///< The most tiles one `Update` reads; the rest wait for the next.
};

/// Loads and evicts the tiles of a mesh from a blob read by range.
///
/// - Thread-safety: thread-compatible; every call is made at the mesh's sync point, none while queries run.
/// - Ownership: owns the reader; borrows the mesh, which must outlive it.
class TileStreamer
{
public:
    /// Makes a streamer that holds nothing.
    ///
    /// - Fails: never.
    TileStreamer() = default;
    TileStreamer(const TileStreamer&) = delete;
    TileStreamer& operator=(const TileStreamer&) = delete;

    /// Opens a blob by range and sets the mesh from its grid and agents, with no tile loaded. Every tile of the blob's
    /// directory is made known to the mesh (`NavMesh::SetTileKnown`), so a search that reaches the border of one that
    /// is not loaded can name it.
    ///
    /// - Param reader: an open navigation blob; the streamer keeps it.
    /// - Param types: the registry that names the current version of the type.
    /// - Param mesh: the mesh to fill; not null; it is made empty first.
    /// - Param config: the limits.
    /// - Returns: `Ok`; `InvalidParam` for no reader or mesh; otherwise as `NavBlobView::OpenRanged` and
    ///   `NavMesh::Init`.
    /// - Ownership: takes the reader; borrows the mesh and the registry for the call only (the mesh for the life of the
    ///   streamer).
    /// - Fails: as the return says.
    Status Open(UniquePtr<asset::ResourceReader> reader, const asset::TypeRegistry& types, NavMesh* mesh,
                const TileStreamConfig& config);

    /// Says that a tile is needed now: its use stamps it as the most recently needed, and when it is not loaded it is
    /// queued for the next `Update`.
    ///
    /// - Param agent: below the blob's agent count.
    /// - Param coord: a tile coordinate.
    /// - Returns: `Ok`; `NotFound` when the blob has no such tile (open ground or the world's edge: nothing to load);
    ///   `InvalidParam` for an agent or coordinate out of range or a streamer that is not open.
    /// - Fails: as the return says.
    Status Need(u32 agent, TileCoord coord);
    /// Says that the tiles around a place are needed: every tile of the agent type whose box the square around the
    /// circle on the ground plane touches (a huge radius means every tile).
    ///
    /// - Param agent: below the blob's agent count.
    /// - Param center: the place; finite.
    /// - Param radius: not negative, finite.
    /// - Returns: `Ok`; `InvalidParam` for a bad number, an agent out of range or a streamer that is not open.
    /// - Fails: as the return says.
    Status NeedAround(u32 agent, const Vec3& center, f32 radius);

    /// Does the work of a frame at the sync point: reads the queued tiles (at most `loads_per_update`, in the order
    /// they were first asked for) and adds them to the mesh, then removes the loaded tiles that were not needed in this
    /// frame, least recently needed first, until the tiles fit the budget. Tiles needed in this frame stay even over
    /// the budget
    /// (`OverBudget` says so). Every reference into a tile that is added or removed goes stale.
    ///
    /// - Returns: `Ok`; `Corrupt` when a tile failed its checks or its read (it is not tried again; `FailedLoads`
    /// counts
    ///   them); `InvalidParam` for a streamer that is not open.
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    Status Update();
    /// Loads a tile now, without waiting for `Update`.
    ///
    /// - Param agent: below the blob's agent count.
    /// - Param coord: a tile coordinate.
    /// - Returns: `Ok` (also when it was loaded); `NotFound` for a tile the blob does not have; `Corrupt` for a tile
    /// that
    ///   fails its checks; `InvalidParam`.
    /// - Fails: as the return says.
    Status Load(u32 agent, TileCoord coord);
    /// Removes a tile now, whether it is needed or not.
    ///
    /// - Param agent: below the blob's agent count.
    /// - Param coord: a tile coordinate.
    /// - Returns: `Ok`; `NotFound` when it is not loaded; `InvalidParam`.
    /// - Fails: as the return says.
    Status Evict(u32 agent, TileCoord coord);

    /// Returns whether a tile is loaded.
    ///
    /// - Fails: never.
    bool IsLoaded(u32 agent, TileCoord coord) const;
    /// Returns the number of tiles loaded.
    ///
    /// - Fails: never.
    u32 LoadedCount() const { return loaded_; }
    /// Returns the memory the loaded tiles hold, in bytes.
    ///
    /// - Fails: never.
    u64 LoadedBytes() const { return bytes_; }
    /// Returns the number of tiles waiting for an `Update`.
    ///
    /// - Fails: never.
    u32 PendingCount() const { return static_cast<u32>(queue_.Size()); }
    /// Returns the number of tiles that failed to load.
    ///
    /// - Fails: never.
    u32 FailedLoads() const { return failed_; }
    /// Returns whether the last `Update` ended with more memory than the budget because every loaded tile was needed.
    ///
    /// - Fails: never.
    bool OverBudget() const { return over_budget_; }
    /// Returns the number of the frame (the number of `Update` calls so far).
    ///
    /// - Fails: never.
    u64 Frame() const { return frame_; }
    /// Returns the opened blob.
    ///
    /// - Fails: never.
    const NavBlobView& Blob() const { return view_; }

private:
    struct Entry
    {
        u64 needed = 0;  // the frame it was last needed in, plus one (0: never)
        u64 bytes = 0;
        bool loaded = false;
        bool queued = false;
        bool failed = false;
    };

    u32 Find(u32 agent, TileCoord coord) const { return view_.FindTile(agent, coord); }
    Status LoadEntry(u32 index);
    void EvictEntry(u32 index);
    void RefreshBytes(u32 index);
    void AddLinks();

    UniquePtr<asset::ResourceReader> reader_;
    NavBlobView view_;
    NavMesh* mesh_ = nullptr;
    TileStreamConfig config_;
    Vector<Entry> entries_;
    Vector<u32> queue_;
    Vector<u8> link_added_;  // per link of the blob: whether the mesh holds it
    Vector<byte> storage_;
    u32 loaded_ = 0;
    u64 bytes_ = 0;
    u32 failed_ = 0;
    u64 frame_ = 0;
    bool over_budget_ = false;
};

}  // namespace vse::nav
