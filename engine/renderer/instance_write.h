#pragma once

//! Turning the visible instances of an instanced object into the records a frame draws, for the passes that draw them:
//! the same numbers for the G-buffer and for the shadow maps, so a shadow is where its instance is.

#include "containers/span.h"
#include "math/geometry.h"
#include "math/vector.h"
#include "renderer/frame_data.h"
#include "renderer/instance_cull.h"
#include "renderer/instance_tree_cull.h"
#include "renderer/render_scene.h"
#include "types.h"

namespace vse::renderer
{

/// The radius about an instance's origin that holds the whole mesh, for a cull by instance position: the bounding
/// sphere's radius and its centre's distance from the origin.
///
/// - Param mesh: a valid mesh.
/// - Fails: never.
f32 InstanceMeshRadius(const GpuMesh& mesh);

/// The instances of one draw in a frame's instance buffer.
///
/// - Thread-safety: thread-compatible plain data.
struct WrittenInstances
{
    u32 first = kNoInstances;  ///< Where they start; [[renderer::kNoInstances]] when none was written.
    u32 count = 0;             ///< Instances written.
    u32 dropped = 0;           ///< Instances asked for that had no room.
};

/// Returns how many more instances the frame may write: what its instance buffer still holds and, where the shaders
/// read the instance index from the object index stream (Direct3D 12), no index past the stream's end.
///
/// - Param frame: the frame resources.
/// - Param index_stream: whether the device draws with an object index stream.
/// - Fails: never.
u32 InstanceRoom(const FrameResources& frame, bool index_stream);

/// Returns a set culled's frustum: a scene-space frustum carried into the object's own space, where its records are.
///
/// - Param frustum: in scene space.
/// - Param object: the instanced object.
/// - Fails: never.
Frustum FrustumInInstanceSpace(const Frustum& frustum, const InstancedObject& object);

/// Returns a scene position in the object's own space.
///
/// - Param point: in scene space.
/// - Param object: the instanced object.
/// - Fails: never.
Vec3 PointInInstanceSpace(const Vec3& point, const InstancedObject& object);

/// Appends the instances of a set's visible runs to the frame's instance buffer, composed with the object's transform,
/// in one contiguous range.
///
/// - Param frame: the frame resources.
/// - Param object: the instanced object; its `set` is the one the runs were found in.
/// - Param runs: the runs.
/// - Param visible: the instances in the runs.
/// - Param record: what each instance names as the record of its set's movement.
/// - Param room: the most to write ([[renderer::InstanceRoom]]).
/// - Returns: where they went and how many had no room.
/// - Ownership: borrows its arguments for the call.
/// - Aborts: the frame or the set is null.
/// - Fails: never; what does not fit is counted.
WrittenInstances WriteSetInstances(FrameResources* frame, const InstancedObject& object, Span<const InstanceRun> runs,
                                   u32 visible, u32 record, u32 room);

/// Appends the records of a tree's nodes ([[renderer::CompactTreeNodes]]) the same way.
///
/// - Param frame: the frame resources.
/// - Param object: the instanced object the tree belongs to.
/// - Param records: one per node, relative to the object's own origin.
/// - Param extras: one per record.
/// - Param record: as for [[renderer::WriteSetInstances]].
/// - Param room: the most to write.
/// - Returns: where they went and how many had no room.
/// - Ownership: borrows its arguments for the call.
/// - Aborts: the frame or the tree is null, or `records` and `extras` differ in size.
/// - Fails: never.
WrittenInstances WriteTreeInstances(FrameResources* frame, const InstancedObject& object,
                                    Span<const InstanceRecord> records, Span<const InstanceExtra> extras, u32 record,
                                    u32 room);

}  // namespace vse::renderer
