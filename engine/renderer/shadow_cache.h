#pragma once

//! What each tile of the shadow atlas was last drawn from, so that a tile whose light and casters are the same is not
//! drawn again.
//!
//! A [[renderer::ShadowSignature]] is the values a tile's depth follows from, gathered anew each frame: nothing has to
//! announce a change. They are compared as values; no hash decides that two are equal.

#include "containers/span.h"
#include "containers/vector.h"
#include "math/vector.h"
#include "rhi/rhi.h"
#include "types.h"

namespace vse::renderer
{

/// How far apart two positions may be and still be the same after the render origin moved, in metres. The host's
/// positions are rounded to floats around the origin, so the same place is not the same bits around another one.
inline constexpr f64 kShadowPlaceTolerance = 1.0 / 2048.0;

/// What one tile's depth follows from.
///
/// - Thread-safety: thread-compatible plain data.
struct ShadowSignature
{
    Vector<u32> words;       ///< Everything compared exactly.
    Vector<Vec3> places;     ///< Positions in scene space; the same order in two signatures of the same thing.
    Vec3d origin;            ///< The render origin `places` are measured from.
    bool volatile_ = false;  ///< Something in the tile may change unseen: it is drawn every frame.

    /// Empties it, keeping the room.
    /// - Fails: never.
    void Clear();

    /// Makes it equal to another, keeping the room.
    ///
    /// - Param other: the one to copy.
    /// - Fails: never.
    /// - Ownership: `other` is borrowed for the call.
    void CopyFrom(const ShadowSignature& other);

    /// Appends a value.
    /// - Param value: it.
    /// - Fails: never.
    void Add(u32 value) { words.Push(value); }

    /// Appends the two halves of a value.
    /// - Param value: it.
    /// - Fails: never.
    void Add64(u64 value);

    /// Appends the bits of a float.
    /// - Param value: it.
    /// - Fails: never.
    void AddFloat(f32 value);

    /// Appends the bytes of values without padding, a multiple of four of them.
    ///
    /// - Param data: the values.
    /// - Param size: their bytes.
    /// - Aborts: `size` is not a multiple of four.
    /// - Ownership: `data` is borrowed for the call.
    void AddBytes(const void* data, usize size);
};

/// Returns whether a tile drawn from `kept` shows what `now` describes.
///
/// - Param kept: what the tile was drawn from.
/// - Param now: what it would be drawn from.
/// - Returns: true if neither may change unseen, the words are equal and the places are the same: bit for bit while the
///   origin is the same, else within [[renderer::kShadowPlaceTolerance]] in the host's world.
/// - Fails: never.
bool SameShadow(const ShadowSignature& kept, const ShadowSignature& now);

/// The signatures of the tiles an atlas holds.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: plain data.
class ShadowTileCache
{
public:
    /// Says whether a tile still holds what it should, and remembers that it will.
    ///
    /// - Param tile: its texels.
    /// - Param now: what it should show.
    /// - Returns: true to leave the tile as it is. False means the caller draws it now: what was remembered of any tile
    ///   that overlaps it is forgotten and `now` is kept.
    /// - Fails: never.
    /// - Ownership: `now` is borrowed for the call and copied.
    bool Keep(const rhi::ScissorRect& tile, const ShadowSignature& now);

    /// Forgets every tile that overlaps one, so that it is drawn again.
    ///
    /// - Param tile: its texels.
    /// - Fails: never.
    /// - Ownership: `tile` is borrowed for the call.
    void Forget(const rhi::ScissorRect& tile);

    /// Forgets every tile.
    /// - Fails: never.
    void Clear() { entries_.Clear(); }

private:
    struct Entry
    {
        rhi::ScissorRect rect;
        ShadowSignature signature;
    };
    Vector<Entry> entries_;
};

}  // namespace vse::renderer
