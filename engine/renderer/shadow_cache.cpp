#include "renderer/shadow_cache.h"

#include "cstr/mem_ops.h"
#include "lang/scalar.h"
#include "log/assert.h"

namespace vse::renderer
{

void ShadowSignature::Clear()
{
    words.Clear();
    places.Clear();
    origin = Vec3d();
    volatile_ = false;
}

void ShadowSignature::CopyFrom(const ShadowSignature& other)
{
    words.Clear();
    words.Append(other.words.Data(), other.words.Size());
    places.Clear();
    places.Append(other.places.Data(), other.places.Size());
    origin = other.origin;
    volatile_ = other.volatile_;
}

void ShadowSignature::Add64(u64 value)
{
    words.Push(static_cast<u32>(value));
    words.Push(static_cast<u32>(value >> 32));
}

void ShadowSignature::AddFloat(f32 value)
{
    u32 bits = 0;
    MemCopy(&bits, &value, sizeof(bits));
    words.Push(bits);
}

void ShadowSignature::AddBytes(const void* data, usize size)
{
    ENGINE_ASSERT(size % sizeof(u32) == 0, "ShadowSignature::AddBytes: not whole words");
    const usize at = words.Size();
    words.Resize(at + size / sizeof(u32));
    MemCopy(words.Data() + at, data, size);
}

bool SameShadow(const ShadowSignature& kept, const ShadowSignature& now)
{
    if (kept.volatile_ || now.volatile_ || kept.words.Size() != now.words.Size() ||
        kept.places.Size() != now.places.Size() ||
        MemCompare(kept.words.Data(), now.words.Data(), kept.words.Size() * sizeof(u32)) != 0)
    {
        return false;
    }
    const bool same_origin = kept.origin.x == now.origin.x && kept.origin.y == now.origin.y &&
                             kept.origin.z == now.origin.z;
    for (usize i = 0; i < kept.places.Size(); ++i)
    {
        const Vec3& a = kept.places[i];
        const Vec3& b = now.places[i];
        if (same_origin)
        {
            if (MemCompare(&a, &b, sizeof(Vec3)) != 0)
            {
                return false;
            }
            continue;
        }
        const f64 dx = (static_cast<f64>(a.x) + kept.origin.x) - (static_cast<f64>(b.x) + now.origin.x);
        const f64 dy = (static_cast<f64>(a.y) + kept.origin.y) - (static_cast<f64>(b.y) + now.origin.y);
        const f64 dz = (static_cast<f64>(a.z) + kept.origin.z) - (static_cast<f64>(b.z) + now.origin.z);
        if (!(Abs(dx) <= kShadowPlaceTolerance && Abs(dy) <= kShadowPlaceTolerance && Abs(dz) <= kShadowPlaceTolerance))
        {
            return false;
        }
    }
    return true;
}

void ShadowTileCache::Forget(const rhi::ScissorRect& tile)
{
    usize kept = 0;
    for (usize i = 0; i < entries_.Size(); ++i)
    {
        const rhi::ScissorRect& other = entries_[i].rect;
        const bool overlaps = tile.x < other.x + static_cast<i32>(other.width) &&
                              other.x < tile.x + static_cast<i32>(tile.width) &&
                              tile.y < other.y + static_cast<i32>(other.height) &&
                              other.y < tile.y + static_cast<i32>(tile.height);
        if (!overlaps)
        {
            if (kept != i)
            {
                entries_[kept] = Move(entries_[i]);
            }
            ++kept;
        }
    }
    while (entries_.Size() > kept)
    {
        entries_.Pop();
    }
}

bool ShadowTileCache::Keep(const rhi::ScissorRect& tile, const ShadowSignature& now)
{
    for (Entry& entry : entries_)
    {
        const rhi::ScissorRect& r = entry.rect;
        if (r.x == tile.x && r.y == tile.y && r.width == tile.width && r.height == tile.height &&
            SameShadow(entry.signature, now))
        {
            // What was drawn stays remembered: taking `now`, within the tolerance of it, would let small moves add up.
            return true;
        }
    }
    Forget(tile);
    Entry entry;
    entry.rect = tile;
    entry.signature.CopyFrom(now);
    entries_.Push(Move(entry));
    return false;
}

}  // namespace vse::renderer
