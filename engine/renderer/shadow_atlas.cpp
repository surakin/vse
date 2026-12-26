#include "renderer/shadow_atlas.h"

#include "algorithm.h"
#include "lang/scalar.h"
#include "log/assert.h"
#include "renderer/shadows.h"

namespace vse::renderer
{

namespace
{

bool PowerOfTwo(u32 n)
{
    return n != 0 && (n & (n - 1)) == 0;
}

}  // namespace

u32 ShadowTileSize(f32 radius_pixels, u32 previous, u32 max_size)
{
    const f32 held = static_cast<f32>(previous);
    if (previous >= kMinShadowTile && previous <= max_size && radius_pixels <= held * 1.25f &&
        (radius_pixels > held * 0.375f || previous == kMinShadowTile))
    {
        return previous;
    }
    u32 size = kMinShadowTile;
    while (size < max_size && static_cast<f32>(size) < radius_pixels)
    {
        size *= 2;
    }
    return size;
}

void ShadowAtlasTiles::Reset(u32 atlas_size, u32 min_size)
{
    ENGINE_ASSERT(PowerOfTwo(atlas_size) && PowerOfTwo(min_size) && min_size <= atlas_size,
                  "ShadowAtlasTiles::Reset: the sizes are not powers of two, or the smallest is larger than the whole");
    atlas_size_ = atlas_size;
    min_size_ = min_size;
    used_ = 0;
    usize count = 0;
    for (u32 size = atlas_size; size >= min_size; size /= 2)
    {
        const usize side = atlas_size / size;
        count += side * side;
    }
    nodes_.Clear();
    nodes_.Resize(count);
    for (Node& node : nodes_)
    {
        node = Node::Free;
    }
}

u32 ShadowAtlasTiles::IndexOf(u32 level, u32 x, u32 y) const
{
    // The levels before it hold 1 + 4 + 16 + ... nodes.
    return ((1u << (2 * level)) - 1) / 3 + (y << level) + x;
}

bool ShadowAtlasTiles::Take(u32 level, u32 x, u32 y, u32 target, u32* out_x, u32* out_y)
{
    Node& node = nodes_[IndexOf(level, x, y)];
    if (node == Node::Used)
    {
        return false;
    }
    if (level == target)
    {
        if (node != Node::Free)
        {
            return false;
        }
        node = Node::Used;
        *out_x = x;
        *out_y = y;
        return true;
    }
    // Below a free node every square is free, so splitting it never has to be undone.
    node = Node::Split;
    for (u32 child = 0; child < 4; ++child)
    {
        if (Take(level + 1, 2 * x + (child & 1), 2 * y + (child >> 1), target, out_x, out_y))
        {
            return true;
        }
    }
    return false;
}

bool ShadowAtlasTiles::Allocate(u32 size, rhi::ScissorRect* out)
{
    ENGINE_ASSERT(out != nullptr && PowerOfTwo(size) && size >= min_size_ && size <= atlas_size_,
                  "ShadowAtlasTiles::Allocate: not a tile size of this atlas");
    u32 target = 0;
    for (u32 s = atlas_size_; s > size; s /= 2)
    {
        ++target;
    }
    u32 x = 0;
    u32 y = 0;
    if (!Take(0, 0, 0, target, &x, &y))
    {
        return false;
    }
    used_ += static_cast<u64>(size) * size;
    *out = rhi::ScissorRect{static_cast<i32>(x * size), static_cast<i32>(y * size), size, size};
    return true;
}

void ShadowAtlasTiles::Free(const rhi::ScissorRect& tile)
{
    const u32 size = tile.width;
    ENGINE_ASSERT(PowerOfTwo(size) && size >= min_size_ && size <= atlas_size_ && tile.height == size,
                  "ShadowAtlasTiles::Free: not a tile of this atlas");
    u32 level = 0;
    for (u32 s = atlas_size_; s > size; s /= 2)
    {
        ++level;
    }
    u32 x = static_cast<u32>(tile.x) / size;
    u32 y = static_cast<u32>(tile.y) / size;
    ENGINE_ASSERT(x < (1u << level) && y < (1u << level) && nodes_[IndexOf(level, x, y)] == Node::Used,
                  "ShadowAtlasTiles::Free: the tile is not allocated");
    nodes_[IndexOf(level, x, y)] = Node::Free;
    used_ -= static_cast<u64>(size) * size;
    while (level > 0)
    {
        const u32 px = x / 2;
        const u32 py = y / 2;
        for (u32 child = 0; child < 4; ++child)
        {
            if (nodes_[IndexOf(level, 2 * px + (child & 1), 2 * py + (child >> 1))] != Node::Free)
            {
                return;
            }
        }
        --level;
        x = px;
        y = py;
        nodes_[IndexOf(level, x, y)] = Node::Free;
    }
}

void ShadowAtlasPlan::Reset(u32 atlas_size, u32 max_size)
{
    ENGINE_ASSERT(PowerOfTwo(max_size) && max_size >= kMinShadowTile && max_size <= atlas_size,
                  "ShadowAtlasPlan::Reset: the largest tile is not a tile of this atlas");
    tiles_.Reset(atlas_size, kMinShadowTile);
    max_size_ = max_size;
    held_.Clear();
}

bool ShadowAtlasPlan::Place(AtlasGrant* grant)
{
    for (u32 i = 0; i < grant->tiles; ++i)
    {
        if (!tiles_.Allocate(grant->size, &grant->rects[i]))
        {
            return false;
        }
    }
    return true;
}

const ShadowAtlasPlan::Held* ShadowAtlasPlan::Find(u32 light) const
{
    const usize at = LowerBound(held_, light, [](const Held& held, u32 value) { return held.grant.light < value; });
    return at < held_.Size() && held_[at].grant.light == light ? &held_[at] : nullptr;
}

AtlasPlanStats ShadowAtlasPlan::Plan(Span<const AtlasRequest> requests, Vector<AtlasGrant>* out, u32 max_tiles)
{
    AtlasPlanStats stats;
    out->Clear();
    Vector<AtlasRequest> order;
    for (const AtlasRequest& request : requests)
    {
        order.Push(request);
    }
    Sort(Span<AtlasRequest>(order.Data(), order.Size()), [](const AtlasRequest& a, const AtlasRequest& b)
         { return a.radius_pixels > b.radius_pixels || (a.radius_pixels == b.radius_pixels && a.light < b.light); });
    // Sizes first: by area, which a quadtree of power-of-two squares can always fill when placing the largest first.
    Vector<Held> next;
    u64 area = 0;
    u64 tiles = 0;
    for (const AtlasRequest& request : order)
    {
        const Held* before = Find(request.light);
        Held held;
        held.wanted = ShadowTileSize(request.radius_pixels, before != nullptr ? before->wanted : 0, max_size_);
        held.grant.light = request.light;
        held.grant.tiles = Min(request.tiles, kMaxAtlasLightTiles);
        held.grant.size = held.wanted;
        tiles += held.grant.tiles;
        next.Push(held);
    }
    // The count of tiles first, so that no light is made smaller for one that gets none.
    while (tiles > max_tiles)
    {
        tiles -= next[next.Size() - 1].grant.tiles;
        next.Pop();
        ++stats.dropped;
    }
    for (const Held& held : next)
    {
        area += static_cast<u64>(held.wanted) * held.wanted * held.grant.tiles;
    }
    const u64 room = static_cast<u64>(tiles_.Size()) * tiles_.Size();
    for (bool smaller = true; area > room && smaller;)
    {
        smaller = false;
        for (usize i = next.Size(); i > 0 && area > room; --i)
        {
            AtlasGrant& grant = next[i - 1].grant;
            if (grant.size > kMinShadowTile)
            {
                area -= static_cast<u64>(grant.size) * grant.size * grant.tiles * 3 / 4;
                grant.size /= 2;
                smaller = true;
            }
        }
    }
    while (area > room)
    {
        const AtlasGrant& last = next[next.Size() - 1].grant;
        area -= static_cast<u64>(last.size) * last.size * last.tiles;
        next.Pop();
        ++stats.dropped;
    }

    // Keep the tiles of the lights whose size is the same; free the rest before anything new is placed. `by_light`
    // finds this frame's entry for one of last frame's.
    Vector<u32> by_light;
    for (u32 i = 0; i < next.Size(); ++i)
    {
        by_light.Push(i);
    }
    Sort(Span<u32>(by_light.Data(), by_light.Size()),
         [&next](u32 a, u32 b) { return next[a].grant.light < next[b].grant.light; });
    for (const Held& old : held_)
    {
        const usize at = LowerBound(by_light, old.grant.light,
                                    [&next](u32 index, u32 light) { return next[index].grant.light < light; });
        Held* now = at < by_light.Size() && next[by_light[at]].grant.light == old.grant.light ? &next[by_light[at]]
                                                                                              : nullptr;
        if (now != nullptr && now->grant.size == old.grant.size && now->grant.tiles == old.grant.tiles)
        {
            now->grant.rects = old.grant.rects;
            continue;
        }
        for (u32 i = 0; i < old.grant.tiles; ++i)
        {
            tiles_.Free(old.grant.rects[i]);
        }
    }
    const auto is_new = [this](const AtlasGrant& grant)
    {
        const Held* old = Find(grant.light);
        return old == nullptr || old->grant.size != grant.size || old->grant.tiles != grant.tiles;
    };
    bool fits = true;
    for (u32 size = max_size_; size >= kMinShadowTile && fits; size /= 2)
    {
        for (Held& held : next)
        {
            if (held.grant.size == size && is_new(held.grant))
            {
                fits = fits && Place(&held.grant);
            }
        }
    }
    if (!fits)
    {
        // The free room is in pieces: place everything again, the largest first.
        tiles_.Reset(tiles_.Size(), kMinShadowTile);
        for (u32 size = max_size_; size >= kMinShadowTile; size /= 2)
        {
            for (Held& held : next)
            {
                if (held.grant.size == size)
                {
                    const bool placed = Place(&held.grant);
                    ENGINE_ASSERT(placed, "ShadowAtlasPlan: tiles whose area fits did not find a place");
                }
            }
        }
    }
    for (const Held& held : next)
    {
        stats.halved += held.grant.size < held.wanted ? 1u : 0u;
        out->Push(held.grant);
    }
    Vector<Held> sorted;
    for (const u32 index : by_light)
    {
        sorted.Push(next[index]);
    }
    held_ = Move(sorted);
    return stats;
}

}  // namespace vse::renderer
