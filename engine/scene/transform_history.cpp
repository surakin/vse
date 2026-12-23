#include "scene/transform_history.h"

#include "animation/components.h"
#include "ecs/query.h"
#include "ecs/world.h"
#include "lang/scalar.h"
#include "scene/components.h"

namespace vse::scene
{

namespace
{

// A basis column between two ticks: the direction blended and renormalized, the length blended, so that a turn does
// not shrink what it draws.
Vec4 BlendAxis(const Vec4& from, const Vec4& to, f32 alpha)
{
    const Vec3 a(from.x, from.y, from.z);
    const Vec3 b(to.x, to.y, to.z);
    const Vec3 mixed = a + (b - a) * alpha;
    const f32 length = mixed.Length();
    if (!(length > 0.0f))
    {
        return to;  // a half turn in one tick has no direction between
    }
    const f32 wanted = a.Length() + (b.Length() - a.Length()) * alpha;
    const Vec3 axis = mixed * (wanted / length);
    return Vec4(axis.x, axis.y, axis.z, to.w);
}

}  // namespace

TransformHistory::Entry* TransformHistory::Slot(ecs::Entity entity)
{
    if (!entity.IsValid())
    {
        return nullptr;
    }
    if (entity.index >= entries_.Size())
    {
        entries_.Resize(entity.index + 1);
    }
    Entry& entry = entries_[entity.index];
    if (entry.entity != entity && entry.entity.generation > entity.generation)
    {
        return &entry;  // a stale id: the slot's newer entity keeps its record
    }
    if (entry.entity != entity)
    {
        entry = Entry();
        entry.entity = entity;
    }
    return &entry;
}

const TransformHistory::Entry* TransformHistory::Find(ecs::Entity entity) const
{
    if (entity.index >= entries_.Size())
    {
        return nullptr;
    }
    const Entry& entry = entries_[entity.index];
    // Not recorded by the latest `Record`: the entity was not drawn then, and what is here is older.
    return entry.entity == entity && entry.record == records_ && entry.settled && !entry.snap && !entry.unblended
               ? &entry
               : nullptr;
}

void TransformHistory::Keep(ecs::Entity entity, const ecs::WorldTransform& transform,
                            Span<const animation::Mat3x4> palette)
{
    Entry& entry = *Slot(entity);
    if (entry.entity != entity)
    {
        return;
    }
    if (entry.record == records_)
    {
        return;  // drawn and a camera: kept once, or the second would drop a snap
    }
    // Blended only from the second record in a row: at the first, a new entity's transform may not be propagated yet.
    entry.settled = entry.record != 0 && entry.record + 1 == records_;
    entry.record = records_;
    entry.previous = transform;
    entry.snap = entry.snap_pending;
    entry.snap_pending = false;
    entry.palette.Resize(palette.Size());
    for (usize i = 0; i < palette.Size(); ++i)
    {
        entry.palette[i] = palette[i];
    }
}

void TransformHistory::Record(ecs::World& world)
{
    ++records_;
    drawn_ = false;
    const auto keep = [&](ecs::Entity entity, const ecs::WorldTransform& transform)
    {
        Span<const animation::Mat3x4> palette;
        if (const animation::SkeletonInstance* skeleton = static_cast<const ecs::World&>(world)
                                                              .Get<animation::SkeletonInstance>(entity))
        {
            palette = Span<const animation::Mat3x4>(skeleton->palette.Data(), skeleton->palette.Size());
        }
        Keep(entity, transform, palette);
    };
    auto drawn = world.Query<ecs::Read<ecs::WorldTransform>, ecs::With<RenderHandle>>();
    drawn.ForEach(keep);
    auto cameras = world.Query<ecs::Read<ecs::WorldTransform>, ecs::With<Camera>>();
    cameras.ForEach(keep);
}

void TransformHistory::Snap(ecs::Entity entity)
{
    Entry* entry = Slot(entity);
    if (entry != nullptr && entry->entity == entity)
    {
        entry->snap = true;
        // Made between ticks (after something was drawn), the move reaches the world in the next tick: that one is not
        // blended either.
        entry->snap_pending = drawn_;
    }
}

void TransformHistory::Unblend(ecs::Entity entity)
{
    Entry* entry = Slot(entity);
    if (entry != nullptr && entry->entity == entity)
    {
        entry->unblended = true;
    }
}

bool TransformHistory::Snapped(ecs::Entity entity) const
{
    return entity.IsValid() && entity.index < entries_.Size() && entries_[entity.index].entity == entity &&
           entries_[entity.index].snap;
}

ecs::WorldTransform TransformHistory::Blend(ecs::Entity entity, const ecs::WorldTransform& current, f32 alpha)
{
    drawn_ = true;
    const Entry* entry = Find(entity);
    if (entry == nullptr || !(alpha < 1.0f))
    {
        return current;
    }
    const f32 t = alpha > 0.0f ? alpha : 0.0f;
    const ecs::WorldTransform& from = entry->previous;
    ecs::WorldTransform out = current;
    out.position = from.position + (current.position - from.position) * static_cast<f64>(t);
    for (int c = 0; c < 3; ++c)
    {
        out.matrix.col[c] = BlendAxis(from.matrix.col[c], current.matrix.col[c], t);
    }
    out.matrix.col[3].x = static_cast<f32>(out.position.x);
    out.matrix.col[3].y = static_cast<f32>(out.position.y);
    out.matrix.col[3].z = static_cast<f32>(out.position.z);
    return out;
}

Span<const animation::Mat3x4> TransformHistory::BlendPalette(ecs::Entity entity, Span<const animation::Mat3x4> current,
                                                             f32 alpha)
{
    drawn_ = true;
    if (Find(entity) == nullptr || !(alpha < 1.0f))
    {
        return current;
    }
    Entry& entry = entries_[entity.index];
    if (entry.palette.Size() != current.Size())
    {
        return current;  // another skeleton
    }
    const f32 t = alpha > 0.0f ? alpha : 0.0f;
    entry.blended.Resize(current.Size());
    for (usize i = 0; i < current.Size(); ++i)
    {
        const f32* from = entry.palette[i].Data();
        const f32* to = current[i].Data();
        f32* out = entry.blended[i].Data();
        for (u32 k = 0; k < 12; ++k)
        {
            out[k] = from[k] + (to[k] - from[k]) * t;
        }
    }
    return Span<const animation::Mat3x4>(entry.blended.Data(), entry.blended.Size());
}

}  // namespace vse::scene
