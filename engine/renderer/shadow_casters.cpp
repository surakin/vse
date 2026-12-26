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
    instances_.Clear();
    instance_begin_.Clear();
    instance_begin_.Push(0);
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
        const u32 found = view.unused ? 0
                                      : scene.Cull(view.frustum, cull_scratch_.Data(), slots,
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
    for (const ShadowView& view : views)
    {
        if (!view.unused)
        {
            GatherInstanced(scene, view, gbuffer);
        }
        instance_begin_.Push(static_cast<u32>(instances_.Size()));
    }
    stats_.instance_draws = static_cast<u32>(instances_.Size());

    const bool dropped = stats_.records_dropped != 0 || stats_.joints_dropped != 0 || stats_.instances_dropped != 0;
    if (dropped && !reported_)
    {
        RenderLog(LogVerbosity::Warn,
                  "shadows: no room for the data of %u casters out of view (room for %u), the joints of %u skinned "
                  "ones and %u instances: they cast no shadow",
                  stats_.records_dropped, frame_->MaxCasters(), stats_.joints_dropped, stats_.instances_dropped);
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

bool ShadowCasters::CastsInstanced(const GpuMesh* mesh, MaterialId material)
{
    // What the G-buffer pass refuses to draw casts no shadow either.
    if (mesh == nullptr || !mesh->Valid() || !mesh->Ready() || mesh->Skinned() || HasColor(mesh->Layout()) ||
        mesh->MorphTargetCount() != 0 || !material.IsValid() || !materials_->IsInstanced(material))
    {
        ++stats_.refused;
        return false;
    }
    if (materials_->IsBlended(material))
    {
        ++stats_.blended;
        return false;
    }
    return true;
}

void ShadowCasters::AddInstances(u32 slot, u32 tree_mesh, MaterialId material, const WrittenInstances& written)
{
    stats_.instances += written.count;
    stats_.instances_dropped += written.dropped;
    if (written.count != 0)
    {
        instances_.Push(ShadowInstances{slot, tree_mesh, material, written.first, written.count});
    }
}

void ShadowCasters::GatherInstanced(const RenderScene& scene, const ShadowView& view, GBufferPass* gbuffer)
{
    const bool stream = materials_->ObjectIndexStream().IsValid();
    jobs::Scheduler* scheduler = gbuffer != nullptr ? gbuffer->Scheduler() : nullptr;
    for (u32 slot = 0; slot < scene.InstancedSlotCount(); ++slot)
    {
        if (!scene.InstancedSlotAlive(slot))
        {
            continue;
        }
        const InstancedObject& object = scene.InstancedAt(slot);
        if ((object.flags & (ObjectFlags::kHidden | ObjectFlags::kNoShadow)) != 0)
        {
            continue;
        }
        const Frustum frustum = FrustumInInstanceSpace(view.frustum, object);
        // Without a camera there is nothing to measure a distance from.
        const Vec3 camera = gbuffer != nullptr ? PointInInstanceSpace(gbuffer->ViewPosition(), object) : Vec3(0, 0, 0);
        if (object.tree.Get() != nullptr)
        {
            const InstanceTree& tree = *object.tree.Get();
            if (tree.NodeCount() == 0)
            {
                continue;
            }
            TreeCullParams params;
            params.frustum = frustum;
            params.render_origin = Vec3d(0, 0, 0);
            params.camera_position = camera;
            params.keep_lod_state = true;
            TreeLodState* levels = gbuffer != nullptr ? gbuffer->TreeLodOf(slot, &tree) : nullptr;
            CullInstanceTree(tree, params, levels, scheduler, &tree_cull_);
            for (const TreeDrawRun& run : tree_cull_.runs)
            {
                const GpuMesh* mesh = run.mesh < kMaxSceneTreeMeshes ? object.tree_meshes[run.mesh] : nullptr;
                const u32 index = run.material_slot < kMaxSceneTreeMeshes ? object.tree_materials[run.material_slot]
                                                                          : 0;
                const MaterialId material = materials_->MaterialAtIndex(index);
                if (!CastsInstanced(mesh, material))
                {
                    continue;
                }
                CompactTreeNodes(tree, Span<const TreeVisibleNode>(tree_cull_.nodes.Data() + run.first, run.count),
                                 Vec3d(0, 0, 0), &tree_records_, &tree_extras_);
                AddInstances(slot, run.mesh, material,
                             WriteTreeInstances(frame_, object,
                                                Span<const InstanceRecord>(tree_records_.Data(), tree_records_.Size()),
                                                Span<const InstanceExtra>(tree_extras_.Data(), tree_extras_.Size()), 0,
                                                InstanceRoom(*frame_, stream)));
            }
            continue;
        }
        const MaterialId material = materials_->MaterialAtIndex(object.material);
        if (object.set.Get() == nullptr || object.set->Count() == 0 || !CastsInstanced(object.mesh, material))
        {
            continue;
        }
        InstanceCullParams params;
        params.frustum = frustum;
        params.render_origin = Vec3d(0, 0, 0);
        params.camera_position = camera;
        params.mesh_radius = InstanceMeshRadius(*object.mesh);
        params.max_distance = gbuffer != nullptr ? object.max_distance / object.scale : 0.0f;
        params.min_size_ratio = gbuffer != nullptr ? object.min_size_ratio : 0.0f;
        CullInstances(*object.set.Get(), params, scheduler, &set_cull_);
        stats_.instance_chunks_tested += set_cull_.stats.chunks_tested;
        if (set_cull_.stats.instances_emitted != 0)
        {
            AddInstances(slot, kNoTreeMeshSlot, material,
                         WriteSetInstances(frame_, object,
                                           Span<const InstanceRun>(set_cull_.runs.Data(), set_cull_.runs.Size()),
                                           set_cull_.stats.instances_emitted, 0, InstanceRoom(*frame_, stream)));
        }
    }
}

Span<const ShadowInstances> ShadowCasters::InstancesInView(u32 view) const
{
    ENGINE_ASSERT(static_cast<usize>(view) + 1 < instance_begin_.Size(),
                  "ShadowCasters::InstancesInView: the view is out of range");
    return Span<const ShadowInstances>(instances_.Data() + instance_begin_[view],
                                       instance_begin_[view + 1] - instance_begin_[view]);
}

Span<const u32> ShadowCasters::InView(u32 view) const
{
    ENGINE_ASSERT(static_cast<usize>(view) + 1 < view_begin_.Size(), "ShadowCasters::InView: the view is out of range");
    return Span<const u32>(view_items_.Data() + view_begin_[view], view_begin_[view + 1] - view_begin_[view]);
}

}  // namespace vse::renderer
