#include "renderer/shadow_casters.h"

#include "log/assert.h"
#include "renderer/mesh.h"
#include "renderer/renderer_log.h"

namespace vse::renderer
{

namespace
{

// The states of a slot in of_slot_ that are not an index.
constexpr u32 kUnseen = 0xffffffffu;
constexpr u32 kSeen = 0xfffffffeu;
constexpr u32 kLeftOut = 0xfffffffdu;

void FillWith(Vector<u32>* v, u32 count, u32 value)
{
    v->Resize(count);
    for (u32& x : *v)
    {
        x = value;
    }
}

}  // namespace

ShadowCasters::ShadowCasters(MaterialSystem* materials, FrameResources* frame) : materials_(materials), frame_(frame)
{
    ENGINE_ASSERT(materials != nullptr && frame != nullptr, "ShadowCasters: materials or frame is null");
}

void ShadowCasters::Gather(const RenderScene& scene, Span<const ShadowView> views, GBufferPass* gbuffer)
{
    stats_ = ShadowCasterStats{};
    casters_.Clear();
    view_items_.Clear();
    view_begin_.Clear();
    view_begin_.Push(0);
    palettes_.Clear();
    const u32 slots = scene.SlotCount();
    FillWith(&of_slot_, slots, kUnseen);
    FillWith(&drawn_of_slot_, slots, kNoRecord);
    cull_scratch_.Resize(slots == 0 ? 1 : slots);

    const u32 drawn_count = gbuffer != nullptr ? gbuffer->Stats().drawn_objects : 0;
    for (u32 record = 0; record < drawn_count; ++record)
    {
        const GBufferDrawn drawn = gbuffer->DrawnAt(record);
        drawn_of_slot_[drawn.slot] = record;
        if (drawn.joint_offset != kNoJoints)
        {
            const RenderObject& object = scene.ObjectAt(drawn.slot);
            palettes_.Insert(object.joint_matrices, Palette{object.joint_count, drawn.joint_offset});
        }
    }

    for (const ShadowView& view : views)
    {
        const u32 found = scene.Cull(view.frustum, cull_scratch_.Data(), slots,
                                     ObjectFlags::kHidden | ObjectFlags::kNoShadow);
        for (u32 i = 0; i < found; ++i)
        {
            of_slot_[cull_scratch_[i]] = kSeen;
        }
        view_items_.Append(cull_scratch_.Data(), found);
        view_begin_.Push(static_cast<u32>(view_items_.Size()));
    }
    // One pass in slot order, whatever the order of the views: the result does not depend on it.
    for (u32 slot = 0; slot < slots; ++slot)
    {
        if (of_slot_[slot] == kSeen)
        {
            of_slot_[slot] = Accept(scene, slot, drawn_of_slot_[slot], gbuffer);
        }
    }
    // The lists name casters instead of slots, without what was left out.
    u32 kept = 0;
    u32 at = 0;
    for (usize v = 0; v < views.Size(); ++v)
    {
        const u32 end = view_begin_[v + 1];
        for (; at < end; ++at)
        {
            const u32 index = of_slot_[view_items_[at]];
            if (index != kLeftOut)
            {
                view_items_[kept++] = index;
            }
        }
        view_begin_[v + 1] = kept;
    }
    view_items_.Resize(kept);
    stats_.casters = static_cast<u32>(casters_.Size());
    stats_.view_casters = kept;

    const bool dropped = stats_.records_dropped != 0 || stats_.joints_dropped != 0;
    if (dropped && !reported_)
    {
        RenderLog(LogVerbosity::Warn,
                  "shadows: no room for the data of %u casters out of view (room for %u) and the joints of %u skinned "
                  "ones: they cast no shadow",
                  stats_.records_dropped, frame_->MaxCasters(), stats_.joints_dropped);
    }
    reported_ = dropped;
}

u32 ShadowCasters::Accept(const RenderScene& scene, u32 slot, u32 drawn_record, GBufferPass* gbuffer)
{
    const RenderObject& object = scene.ObjectAt(slot);
    ShadowCaster caster;
    caster.slot = slot;
    caster.material = materials_->MaterialAtIndex(object.material);
    const GpuMesh* mesh = object.mesh;
    if (!caster.material.IsValid() || mesh == nullptr || !mesh->Valid() || !mesh->Ready())
    {
        ++stats_.refused;
        return kLeftOut;
    }
    if (materials_->IsBlended(caster.material))
    {
        ++stats_.blended;
        return kLeftOut;
    }
    if (drawn_record != kNoRecord)
    {
        const GBufferDrawn drawn = gbuffer->DrawnAt(drawn_record);
        caster.record = drawn_record;
        caster.joint_offset = drawn.joint_offset;
        caster.morph_job = drawn.morph_job;
        ++stats_.shared;
        casters_.Push(caster);
        return static_cast<u32>(casters_.Size() - 1);
    }
    // What the G-buffer pass refuses to draw casts no shadow either.
    if (HasColor(mesh->Layout()) != materials_->ReadsVertexInput(caster.material, kColorLocation) ||
        (mesh->Skinned() &&
         (object.joint_matrices == nullptr || object.joint_count == 0 || object.joint_count < mesh->SkinJointCount())))
    {
        ++stats_.refused;
        return kLeftOut;
    }
    // Direct3D 12 reads the record's index from a stream of limited length.
    const u32 record = frame_->FirstCasterRecord() + frame_->CastersWritten();
    if (frame_->CastersWritten() == frame_->MaxCasters() ||
        (materials_->ObjectIndexStream().IsValid() && record >= kObjectIndexStreamEntries))
    {
        ++stats_.records_dropped;
        return kLeftOut;
    }
    if (mesh->Skinned())
    {
        // The objects of one entity, one per material slot, name the same palette: it is written once.
        const Palette* shared = palettes_.Find(object.joint_matrices);
        if (shared != nullptr && shared->count >= object.joint_count)
        {
            caster.joint_offset = shared->offset;
        }
        else
        {
            caster.joint_offset = frame_->WriteCasterJoints(object.joint_matrices, object.joint_count);
            if (caster.joint_offset == kNoJoints)
            {
                ++stats_.joints_dropped;
                return kLeftOut;
            }
            palettes_.Insert(object.joint_matrices, Palette{object.joint_count, caster.joint_offset});
        }
    }
    if (gbuffer != nullptr)
    {
        caster.morph_job = gbuffer->RequestMorph(object);
    }
    caster.record = frame_->WriteCaster(object, caster.joint_offset);
    ++stats_.written;
    casters_.Push(caster);
    return static_cast<u32>(casters_.Size() - 1);
}

Span<const u32> ShadowCasters::InView(u32 view) const
{
    ENGINE_ASSERT(static_cast<usize>(view) + 1 < view_begin_.Size(), "ShadowCasters::InView: the view is out of range");
    return Span<const u32>(view_items_.Data() + view_begin_[view], view_begin_[view + 1] - view_begin_[view]);
}

}  // namespace vse::renderer
