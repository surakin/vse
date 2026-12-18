#pragma once

//! Generational references: a place on the mesh, a tile, a node of a running search. A reference names its tile's
//! salt, so one that outlives its tile fails as stale instead of reading whatever took its place.

#include "navigation/status.h"
#include "types.h"

namespace vse::nav
{

/// The most tiles a mesh has: the width of the tile field of a reference.
inline constexpr u32 kMaxTiles = 1u << 24;

/// The most polygons one tile has: the width of the polygon field of a `PolyRef`.
inline constexpr u32 kMaxPolysPerTile = 1u << 24;

/// The salt of a tile: it starts at 1 and changes each time the tile is replaced or removed; 0 is never a salt, so a
/// reference of all zeros is the null reference. The salt has 16 bits and wraps from `kMaxSalt` to 1, so a reference
/// held across 65,535 replacements of the same tile is no longer detected as stale: refresh references from positions
/// after a tile changes rather than keeping them.
inline constexpr u32 kMaxSalt = 0xFFFFu;

/// A tile of the mesh: its index in the mesh's tile table and the salt that index had when the reference was made.
///
/// - Thread-safety: thread-compatible plain value.
struct TileRef
{
    u64 value = 0;  ///< The packed reference: salt (16 bits) above the tile index (24 bits); 0 is null.

    /// Packs a reference.
    ///
    /// - Param salt: 1 to `kMaxSalt`.
    /// - Param tile: below `kMaxTiles`.
    /// - Param out: receives the reference; not null; set to null on a failure.
    /// - Ownership: the output is written during the call.
    /// - Returns: `Ok`, or `InvalidParam` when a field is out of range.
    /// - Fails: `InvalidParam` as above.
    static Status Make(u32 salt, u32 tile, TileRef* out);

    /// The salt, 0 for the null reference.
    u32 Salt() const { return static_cast<u32>((value >> 24) & kMaxSalt); }
    /// The tile index.
    u32 Tile() const { return static_cast<u32>(value & (kMaxTiles - 1)); }
    /// Returns whether this is not the null reference (it may still be stale).
    ///
    /// - Fails: never.
    bool IsValid() const { return Salt() != 0; }

    friend bool operator==(TileRef a, TileRef b) { return a.value == b.value; }
    friend bool operator!=(TileRef a, TileRef b) { return a.value != b.value; }
    /// Orders by value, so a sort of references has one answer on every machine.
    friend bool operator<(TileRef a, TileRef b) { return a.value < b.value; }
};

/// A polygon of the mesh: the salt and index of its tile and its index in the tile.
///
/// - Thread-safety: thread-compatible plain value.
struct PolyRef
{
    u64 value = 0;  ///< The packed reference: salt (16 bits), tile index (24 bits), polygon index (24 bits); 0 is null.

    /// Packs a reference.
    ///
    /// - Param salt: 1 to `kMaxSalt`.
    /// - Param tile: below `kMaxTiles`.
    /// - Param poly: below `kMaxPolysPerTile`.
    /// - Param out: receives the reference; not null; set to null on a failure.
    /// - Ownership: the output is written during the call.
    /// - Returns: `Ok`, or `InvalidParam` when a field is out of range.
    /// - Fails: `InvalidParam` as above.
    static Status Make(u32 salt, u32 tile, u32 poly, PolyRef* out);

    /// The salt, 0 for the null reference.
    u32 Salt() const { return static_cast<u32>((value >> 48) & kMaxSalt); }
    /// The tile index.
    u32 Tile() const { return static_cast<u32>((value >> 24) & (kMaxTiles - 1)); }
    /// The polygon index within the tile.
    u32 Poly() const { return static_cast<u32>(value & (kMaxPolysPerTile - 1)); }
    /// Returns whether this is not the null reference (it may still be stale).
    ///
    /// - Fails: never.
    bool IsValid() const { return Salt() != 0; }
    /// The reference to this polygon's tile.
    TileRef ToTileRef() const;

    friend bool operator==(PolyRef a, PolyRef b) { return a.value == b.value; }
    friend bool operator!=(PolyRef a, PolyRef b) { return a.value != b.value; }
    /// Orders by value, so a sort of references has one answer on every machine.
    friend bool operator<(PolyRef a, PolyRef b) { return a.value < b.value; }
};

/// A node of one running search: its index in the query's node pool and the run it belongs to. Starting a new search
/// changes the run, so a node of an earlier search is `Stale`.
///
/// - Thread-safety: thread-compatible plain value.
struct NodeRef
{
    u64 value = 0;  ///< The packed reference: run (32 bits, from 1) above the node index (32 bits); 0 is null.

    /// Packs a reference.
    ///
    /// - Param run: 1 or more.
    /// - Param node: the index in the node pool.
    /// - Returns: the reference; null when `run` is 0.
    /// - Fails: never.
    static NodeRef Make(u32 run, u32 node);

    /// The run, 0 for the null reference.
    u32 Run() const { return static_cast<u32>(value >> 32); }
    /// The node index.
    u32 Node() const { return static_cast<u32>(value & 0xFFFFFFFFu); }
    /// Returns whether this is not the null reference.
    ///
    /// - Fails: never.
    bool IsValid() const { return Run() != 0; }

    friend bool operator==(NodeRef a, NodeRef b) { return a.value == b.value; }
    friend bool operator!=(NodeRef a, NodeRef b) { return a.value != b.value; }
};

}  // namespace vse::nav
