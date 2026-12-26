#pragma once

//! The tiles of the texture that spot and point lights' shadows share: which light gets how large a tile, and where.
//!
//! [[renderer::ShadowAtlasTiles]] is the quadtree of power-of-two squares. [[renderer::ShadowAtlasPlan]] sizes each
//! light by its radius on screen, keeps tiles where nothing changed, and when the atlas is full makes the least
//! important lights smaller and then leaves them without. Neither needs a device, and the same requests in the same
//! order of calls give the same places on every machine.

#include "containers/array.h"
#include "containers/span.h"
#include "containers/vector.h"
#include "lang/limits.h"
#include "rhi/rhi.h"
#include "types.h"

namespace vse::renderer
{

/// The most tiles one light has: a point light's six faces.
inline constexpr u32 kMaxAtlasLightTiles = 6;

/// Returns the side of the tile a light asks for.
///
/// A side `s` serves a radius on screen of above `s / 2` up to `s` pixels, and a light keeps the side it had until the
/// radius is more than a quarter past either end.
///
/// - Param radius_pixels: the radius of the light's sphere on screen; may be very large.
/// - Param previous: the side it asked for last time; 0 for none.
/// - Param max_size: the largest side, a power of two at least `kMinShadowTile`.
/// - Returns: a power of two from `kMinShadowTile` to `max_size`.
/// - Fails: never.
u32 ShadowTileSize(f32 radius_pixels, u32 previous, u32 max_size);

/// Squares of power-of-two sides in a square texture, handed out as a quadtree.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: plain data.
class ShadowAtlasTiles
{
public:
    /// Frees everything and sets the sizes.
    ///
    /// - Param atlas_size: the texture's side, a power of two.
    /// - Param min_size: the smallest tile, a power of two no larger than `atlas_size`.
    /// - Aborts: the sizes are not such powers of two.
    void Reset(u32 atlas_size, u32 min_size);

    /// Takes a free square: the first in a fixed order of the quadtree.
    ///
    /// - Param size: its side, a power of two from `min_size` to `atlas_size`.
    /// - Param out: receives the texels. Must not be null.
    /// - Returns: false if no square of the size is free.
    /// - Fails: returns false as above.
    /// - Aborts: `size` is not such a power of two.
    /// - Ownership: `out` is borrowed for the call.
    bool Allocate(u32 size, rhi::ScissorRect* out);

    /// Gives a square back and joins it with its free neighbours.
    ///
    /// - Param tile: what `Allocate` returned, not yet freed.
    /// - Aborts: `tile` is not an allocated square.
    void Free(const rhi::ScissorRect& tile);

    /// Returns the texels that are handed out.
    /// - Fails: never.
    u64 UsedTexels() const { return used_; }

    /// Returns the texture's side; 0 before `Reset`.
    /// - Fails: never.
    u32 Size() const { return atlas_size_; }

private:
    enum class Node : u8
    {
        Free,
        Split,
        Used,
    };
    u32 IndexOf(u32 level, u32 x, u32 y) const;
    bool Take(u32 level, u32 x, u32 y, u32 target, u32* out_x, u32* out_y);

    u32 atlas_size_ = 0;
    u32 min_size_ = 0;
    u64 used_ = 0;
    Vector<Node> nodes_;  // level by level, the whole texture first
};

/// One light's wish for tiles.
///
/// - Thread-safety: thread-compatible plain data.
struct AtlasRequest
{
    u32 light = 0;             ///< What names the light from one plan to the next; no two requests share one.
    u32 tiles = 1;             ///< 1 for a spot light, 6 for a point light.
    f32 radius_pixels = 0.0f;  ///< The radius of its sphere on screen: its size and its importance.
};

/// What one light got.
///
/// - Thread-safety: thread-compatible plain data.
struct AtlasGrant
{
    u32 light = 0;                                            ///< The request's.
    u32 tiles = 0;                                            ///< The request's.
    u32 size = 0;                                             ///< The side of each tile.
    Array<rhi::ScissorRect, kMaxAtlasLightTiles> rects = {};  ///< The first `tiles` are set.
};

/// What a plan could not give.
///
/// - Thread-safety: thread-compatible plain data.
struct AtlasPlanStats
{
    u32 halved = 0;   ///< Lights that got smaller tiles than they asked for.
    u32 dropped = 0;  ///< Lights that got none.
};

/// Plans the atlas's tiles from one frame to the next.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: plain data.
class ShadowAtlasPlan
{
public:
    /// Forgets every tile: each light is new to the next `Plan`.
    ///
    /// - Param atlas_size: the texture's side, a power of two.
    /// - Param max_size: the largest tile, a power of two from `kMinShadowTile` to `atlas_size`.
    /// - Aborts: as for [[renderer::ShadowAtlasTiles::Reset]].
    void Reset(u32 atlas_size, u32 max_size);

    /// Gives the lights their tiles.
    ///
    /// The lights are ordered by radius on screen, the largest first, and by `light` when equal. Lights past
    /// `max_tiles` tiles are left out first, from the least important up. While the rest do not all fit, sizes are
    /// halved one light at a time from the least important up, as often round as is needed; when all are at
    /// `kMinShadowTile`, lights are left out from the least important up. A light whose size did not change keeps its
    /// tiles, unless room can only be made by placing everything again.
    ///
    /// - Param requests: the lights of this frame.
    /// - Param out: receives the grants, in the order above; cleared first. Must not be null.
    /// - Param max_tiles: the most tiles all the grants may have together.
    /// - Returns: what did not fit.
    /// - Fails: never.
    /// - Ownership: `requests` and `out` are borrowed for the call.
    AtlasPlanStats Plan(Span<const AtlasRequest> requests, Vector<AtlasGrant>* out, u32 max_tiles = Limits<u32>::Max());

    /// Returns the texture's side; 0 before `Reset`.
    /// - Fails: never.
    u32 AtlasSize() const { return tiles_.Size(); }

    /// Returns the largest tile.
    /// - Fails: never.
    u32 MaxTile() const { return max_size_; }

private:
    struct Held
    {
        AtlasGrant grant;
        u32 wanted = 0;  // the side it asked for, before the atlas's room
    };
    bool Place(AtlasGrant* grant);
    const Held* Find(u32 light) const;

    ShadowAtlasTiles tiles_;
    u32 max_size_ = 0;
    Vector<Held> held_;  // last frame's, sorted by light
};

}  // namespace vse::renderer
