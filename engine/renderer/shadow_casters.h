#pragma once

//! Which objects cast into a frame's shadow views, with the data to draw them: also the ones the camera does not see.

#include "containers/hash_map.h"
#include "containers/span.h"
#include "containers/vector.h"
#include "renderer/frame_data.h"
#include "renderer/gbuffer.h"
#include "renderer/material.h"
#include "renderer/render_scene.h"
#include "renderer/shadow_views.h"
#include "types.h"

namespace vse::renderer
{

/// One object that casts a shadow this frame. Its mesh and index range are the scene object's.
///
/// - Thread-safety: thread-compatible plain data.
struct ShadowCaster
{
    u32 slot = 0;                  ///< The object's slot in the scene.
    u32 record = 0;                ///< Its record in the frame's object buffer: the instance index of its draw.
    u32 joint_offset = kNoJoints;  ///< Where its palette starts, or [[renderer::kNoJoints]] for a rigid object.
    u32 morph_job = kNoMorphJob;   ///< Its job in the G-buffer pass's morph work, or [[renderer::kNoMorphJob]].
    MaterialId material;           ///< Its material.
};

/// What [[renderer::ShadowCasters::Gather]] found and left out.
///
/// - Thread-safety: thread-compatible plain data.
struct ShadowCasterStats
{
    /// Objects that cast into at least one view.
    u32 casters = 0;
    /// The casters of every view added up: the draws an uninstanced pass makes.
    u32 view_casters = 0;
    /// Casters that use the record the G-buffer pass wrote.
    u32 shared = 0;
    /// Casters whose record was written here: the camera does not see them.
    u32 written = 0;
    /// Objects left out because their material blends; a blended surface casts no shadow.
    u32 blended = 0;
    /// Objects left out because they cannot be drawn: the mesh is missing or not prepared, the material does not exist,
    /// the two disagree about per-vertex colors, or a skinned object has no palette or one with too few joints.
    u32 refused = 0;
    /// Objects left out because the frame has no room for another record ([[renderer::FrameResources::MaxCasters]]), or
    /// on Direct3D 12 because the record is past the object index stream ([[renderer::kObjectIndexStreamEntries]]).
    u32 records_dropped = 0;
    /// Skinned objects left out because the frame has no room for their joint matrices.
    u32 joints_dropped = 0;
};

/// Gathers the casters of a frame's shadow views and writes the records and palettes of those the G-buffer pass did not
/// write.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: borrows the material system and the frame resources, which must outlive it. It owns no device objects.
class ShadowCasters
{
public:
    /// Creates the gatherer.
    ///
    /// - Param materials: the material system the scene's materials live in.
    /// - Param frame: the frame resources, made with room for casters.
    /// - Ownership: both are borrowed.
    /// - Aborts: `materials` or `frame` is null.
    ShadowCasters(MaterialSystem* materials, FrameResources* frame);

    /// Finds the objects each view sees, and gives each one its data once.
    ///
    /// Left out are objects with `ObjectFlags::kHidden` or `kNoShadow`, and those the counts of
    /// [[renderer::ShadowCasterStats]] name. When the room is short, the objects in the highest slots are left out; a
    /// drawn object never is.
    ///
    /// Call it after `GBufferPass::Prepare` and before `FrameResources::Flush` and `GBufferPass::AddToGraph`, once a
    /// frame.
    ///
    /// - Param scene: the scene.
    /// - Param views: the shadow views of the frame, of every light.
    /// - Param gbuffer: the pass that was prepared for this scene and frame, whose records, palettes and morph jobs are
    ///   shared; null when there is none, and then no caster morphs.
    /// - Aborts: `FrameResources::BeginFrame` was not called.
    /// - Ownership: the arguments are borrowed for the call.
    void Gather(const RenderScene& scene, Span<const ShadowView> views, GBufferPass* gbuffer);

    /// Returns the casters of the last `Gather`, each once, in slot order.
    /// - Fails: never.
    /// - Ownership: valid until the next `Gather`.
    Span<const ShadowCaster> Casters() const { return Span<const ShadowCaster>(casters_.Data(), casters_.Size()); }
    /// Returns the casters of one view, as indices into `Casters()`, in slot order.
    ///
    /// - Param view: the view's index in the list given to `Gather`.
    /// - Aborts: `view` is out of range.
    /// - Ownership: valid until the next `Gather`.
    Span<const u32> InView(u32 view) const;
    /// Returns the counts of the last `Gather`.
    /// - Fails: never.
    const ShadowCasterStats& Stats() const { return stats_; }

private:
    // A palette of this frame: how many matrices and where they start.
    struct Palette
    {
        u32 count = 0;
        u32 offset = kNoJoints;
    };
    // Gives the object in `slot` its data and appends it to casters_; returns its index there, or kLeftOut.
    u32 Accept(const RenderScene& scene, u32 slot, u32 drawn_record, GBufferPass* gbuffer);

    MaterialSystem* materials_ = nullptr;
    FrameResources* frame_ = nullptr;
    Vector<ShadowCaster> casters_;
    Vector<u32> view_items_;     // the views' lists, one after another: slots while culling, then caster indices
    Vector<u32> view_begin_;     // where each view's list starts, and the end of the last one
    Vector<u32> cull_scratch_;   // one view's slots
    Vector<u32> of_slot_;        // by slot: unseen, seen, left out, or the index in casters_
    Vector<u32> drawn_of_slot_;  // by slot: the G-buffer's record, or kNoRecord
    HashMap<const f32*, Palette, HeapAllocator> palettes_{HeapAllocator::Default()};  // by the matrices' address
    ShadowCasterStats stats_;
    bool reported_ = false;  // that casters were dropped was logged; again after a frame without
};

}  // namespace vse::renderer
