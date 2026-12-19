#include "particles/particle_sort.h"

#include "cstr/mem_ops.h"
#include "lang/scalar.h"
#include "log/assert.h"

namespace vse::particles
{

u32 SortKeyOfDepth(f32 depth)
{
    if (!IsFinite(depth))
    {
        return 0xFFFFFFFEu;  // after every number, before the dead (0xFFFFFFFF) of the GPU's keys
    }
    if (depth == 0.0f)
    {
        depth = 0.0f;  // -0 and +0 are one depth
    }
    u32 bits = 0;
    MemCopy(&bits, &depth, sizeof(bits));
    // Floats as integers that order like the numbers: flip every bit of a negative one, the sign of a positive one.
    const u32 ordered = (bits & 0x80000000u) != 0 ? ~bits : (bits | 0x80000000u);
    return ~ordered;  // ascending keys: the largest depth first
}

f32 SortDepth(const SortView& view, f32 x, f32 y, f32 z)
{
    return (x - view.eye.x) * view.forward.x + (y - view.eye.y) * view.forward.y + (z - view.eye.z) * view.forward.z;
}

Status SortParticles(const ParticleBuffer& buffer, SortMode mode, const SortView& view, SortScratch* scratch,
                     Vector<u32>* order)
{
    ENGINE_ASSERT(scratch != nullptr && order != nullptr, "SortParticles: null argument");
    order->Clear();
    const u32 n = buffer.count;
    if (n == 0)
    {
        return Status::Ok;
    }
    if (!order->TryResize(n))
    {
        return Status::Budget;
    }
    u32 live = 0;
    if (mode == SortMode::Distance)
    {
        if (!scratch->keys.TryResize(n) || !scratch->slots.TryResize(n) || !scratch->keys_tmp.TryResize(n) ||
            !scratch->slots_tmp.TryResize(n))
        {
            order->Clear();
            return Status::Budget;
        }
    }
    for (u32 i = 0; i < n; ++i)
    {
        const u32 s = buffer.Slot(i);
        if ((buffer.flags[s] & kParticleDead) != 0)
        {
            continue;
        }
        if (mode == SortMode::Distance)
        {
            scratch->keys[live] = SortKeyOfDepth(
                SortDepth(view, buffer.position_x[s], buffer.position_y[s], buffer.position_z[s]));
            scratch->slots[live] = s;
        }
        else
        {
            (*order)[live] = s;
        }
        ++live;
    }
    if (mode == SortMode::Distance)
    {
        // Least significant byte first: each pass is stable, so equal keys keep the window (spawn) order.
        u32* keys = scratch->keys.Data();
        u32* slots = scratch->slots.Data();
        u32* keys_out = scratch->keys_tmp.Data();
        u32* slots_out = scratch->slots_tmp.Data();
        for (u32 shift = 0; shift < 32; shift += 8)
        {
            u32 count[256] = {};
            for (u32 i = 0; i < live; ++i)
            {
                ++count[(keys[i] >> shift) & 0xFFu];
            }
            u32 sum = 0;
            for (u32 b = 0; b < 256; ++b)
            {
                const u32 c = count[b];
                count[b] = sum;
                sum += c;
            }
            for (u32 i = 0; i < live; ++i)
            {
                const u32 at = count[(keys[i] >> shift) & 0xFFu]++;
                keys_out[at] = keys[i];
                slots_out[at] = slots[i];
            }
            u32* t = keys;
            keys = keys_out;
            keys_out = t;
            t = slots;
            slots = slots_out;
            slots_out = t;
        }
        // Four passes: the data is back in the first arrays.
        for (u32 i = 0; i < live; ++i)
        {
            (*order)[i] = slots[i];
        }
    }
    else if (mode == SortMode::YoungestFirst)
    {
        for (u32 i = 0; i < live / 2; ++i)
        {
            const u32 t = (*order)[i];
            (*order)[i] = (*order)[live - 1 - i];
            (*order)[live - 1 - i] = t;
        }
    }
    order->Resize(live);
    return Status::Ok;
}

}  // namespace vse::particles
