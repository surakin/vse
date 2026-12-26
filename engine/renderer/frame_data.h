#pragma once

//! The data every frame feeds to the shaders: one `FrameData` uniform and one storage buffer of per-object data, both
//! rewritten each frame. A draw picks its object by instance index, so no bind group is created per draw.

#include "containers/span.h"
#include "containers/vector.h"
#include "renderer/device_resources.h"
#include "renderer/camera.h"
#include "renderer/render_scene.h"
#include "renderer/shadows.h"
#include "rhi/rhi.h"
#include "types.h"

namespace vse::renderer
{

/// The per-frame uniform block (set 0, binding 0 in the shaders). Laid out as std140: every member is a `mat4` or a
/// `vec4`, so the C++ struct needs no padding.
///
/// - Thread-safety: thread-compatible plain data.
struct FrameData
{
    /// World to view.
    Mat4 view;
    /// View to clip ([[renderer::PerspectiveVulkan]]).
    Mat4 projection;
    /// World to clip.
    Mat4 view_projection;
    /// Clip to world (homogeneous: divide by w).
    Mat4 inverse_view_projection;
    /// xyz: the camera position; w: the near plane distance.
    Vec4 camera_position;
    /// x, y: the viewport size in pixels; z, w: their reciprocals.
    Vec4 viewport;
    /// x: time in seconds; y: the last frame's duration in seconds; z: the frame number as a float (exact up to 2^24
    /// frames, about 78 hours at 60 fps); w: the far plane distance.
    Vec4 time;
    Mat4 motion_view_projection;    ///< This frame's view-projection without jitter, for motion vectors.
    Mat4 previous_view_projection;  ///< The previous frame's; equal to the above where there is none.
    /// x: where the previous transforms start in the object buffer, written by `FrameResources`.
    Vec4 motion;
};
static_assert(sizeof(FrameData) == 448, "FrameData is 6 mat4 + 4 vec4 (std140)");

/// One entry of the per-object storage buffer (std430): the draw's instance index selects it.
///
/// - Thread-safety: thread-compatible plain data.
struct ObjectData
{
    /// Object to world.
    Mat4 world;
    /// Carries normals to world space ([[renderer::NormalMatrix]] of `world`).
    Mat4 normal;
};
static_assert(sizeof(ObjectData) == 128, "ObjectData is 2 mat4");

/// The bytes of one joint matrix in the palette: a row-major 3x4 matrix of `f32` (the layout of the skeleton's inverse
/// bind matrices and of the animation runtime's palette).
inline constexpr u32 kJointMatrixBytes = 48;
/// The `WriteJoints` result for a palette that did not fit.
inline constexpr u32 kNoJoints = 0xffffffffu;
/// The most joint matrices a palette holds: the offset travels in a `f32` of the object data, exact up to 2^24.
inline constexpr u32 kMaxJointMatrices = 1u << 24;

/// One instance of an instanced mesh as the vertex shader reads it (std430, 64 bytes, every member 4 bytes): the
/// position of the instance in the space of the frame's view-projection, a unit rotation, a scale, a tint (sRGB-encoded
/// like a vertex color) and a custom value. Written by the G-buffer pass from the visible records of an
/// [[renderer::InstanceSet]], with the set's own transform composed in.
///
/// - Thread-safety: thread-compatible plain data.
struct GpuInstance
{
    f32 position[3];  ///< Position.
    f32 rotation[4];  ///< Unit quaternion `(x, y, z, w)`.
    f32 scale[3];     ///< Scale on each axis, above 0.
    f32 tint[4];      ///< Colour multiplier.
    u32 custom;       ///< The set's custom value; the standard material ignores it.
    u32 pad;          ///< Zero.
};
static_assert(sizeof(GpuInstance) == 64, "GpuInstance is 16 words");
/// The `WriteCaster` result for an object buffer that did not have the room.
inline constexpr u32 kNoRecord = 0xffffffffu;
/// The `WriteInstances` result for a buffer that did not have the room.
inline constexpr u32 kNoInstances = 0xffffffffu;
/// The default room of a frame's instance buffer, in instances (16 MiB a frame).
inline constexpr u32 kDefaultFrameInstances = 1u << 18;

/// Fills a [[renderer::FrameData]].
///
/// - Param camera: the camera; its projection parameters must be valid.
/// - Param width: render target width in pixels, at least 1.
/// - Param height: render target height in pixels, at least 1.
/// - Param time_seconds: seconds since the start.
/// - Param delta_seconds: duration of the previous frame in seconds.
/// - Param frame_index: the frame number.
/// - Returns: the block.
/// - Aborts: the camera's projection parameters are out of range, or the size is 0.
/// - Thread-safety: thread-safe. A pure function of its arguments.
FrameData MakeFrameData(const Camera& camera, u32 width, u32 height, f32 time_seconds, f32 delta_seconds,
                        u64 frame_index);

/// A region of a buffer to bind: `offset` and `size` go in a bind group entry.
///
/// - Thread-safety: thread-compatible plain data.
struct BufferRegion
{
    /// The buffer; invalid if the resources could not be created.
    rhi::BufferHandle buffer;
    /// Byte offset of the region.
    u64 offset = 0;
    /// Byte size of the region.
    u64 size = 0;
};

/// One light as the lighting shaders read it (std430, 64 bytes).
///
/// - Thread-safety: thread-compatible plain data.
struct LightData
{
    /// xyz: the direction from the surface toward the light; w: the type (0 directional, 1 point or spot).
    ///
    /// A directional light's is a unit vector. A spot light's is that unit vector times the cone's angle scale, `1 /
    /// (cos(inner) - cos(outer))`; a point light's is zero.
    Vec4 direction;
    /// rgb: the light's color times its intensity (linear); w: a spot light's angle offset, `-cos(outer)` times the
    /// angle scale (0 otherwise).
    Vec4 color;
    /// xyz: a point light's position; w: its radius. Unused (zero) for a directional light.
    Vec4 position_radius;
    /// The light's first entry among the shadow views.
    u32 shadow_first = 0;
    /// How many shadow views it has; 0 for a light without shadows.
    u32 shadow_count = 0;
    /// Zero.
    u32 pad[2] = {0, 0};
};
static_assert(sizeof(LightData) == 64, "LightData is 4 vec4");

/// Returns the bytes of a [[renderer::LightData]] that a device's lighting shaders read: 64 where they are minted with
/// shadows ([[renderer::HasShadowShaders]]), else the 48 before the shadow views.
///
/// - Param format: the device's shader format.
/// - Returns: the stride of the light buffer.
/// - Fails: never.
constexpr u32 LightDataStride(rhi::ShaderFormat format)
{
    return HasShadowShaders(format) ? 64 : 48;
}

/// One shadow view as the lighting shaders read it (std430, 112 bytes); see [[renderer::MakeShadowViewData]].
///
/// - Thread-safety: thread-compatible plain data.
struct ShadowViewData
{
    /// Scene space to the depth texture: xy are texture coordinates in the whole texture and z the depth, times w.
    Mat4 to_map;
    /// Where in the texture a comparison may be centered: the smallest xy, then the largest.
    Vec4 bounds;
    /// x: the distance along the camera's axis where the mix with the next view begins; y: where this view ends;
    /// z: how far a lit point is moved along its normal, in metres (the sun); w: the same for each metre along the
    /// view's axis (a spot or point light, whose view has nothing beside its picture or behind it). x and y are a sun
    /// cascade's.
    Vec4 range;
    /// x, y: the side of a texel in texture coordinates; z: the filter's width in texels: 1, 3 or 5.
    Vec4 texel;
};
static_assert(sizeof(ShadowViewData) == 112, "ShadowViewData is a mat4 and 3 vec4");

/// The most shadow views one frame writes.
inline constexpr u32 kMaxShadowViews = 256;

/// Names the shadow views of one light for [[renderer::FrameResources::WriteLights]].
///
/// - Thread-safety: thread-compatible plain data.
struct LightShadow
{
    u32 slot = 0;        ///< The light's slot in the scene.
    u32 first_view = 0;  ///< Its first view among those of [[renderer::FrameResources::WriteShadowViews]].
    u32 view_count = 0;  ///< Its views.
};

/// What [[renderer::FrameResources::WriteLights]] found in the scene.
///
/// - Thread-safety: thread-compatible plain data.
struct LightSummary
{
    /// The sum of every ambient light's color times its intensity (linear).
    Vec3 ambient = Vec3(0, 0, 0);
    /// Directional lights written to the buffer (they come first).
    u32 directional_count = 0;
    /// Point lights written to the buffer after the directional ones: the visible ones, nearest the camera first.
    u32 point_count = 0;
    /// Point lights left out because their sphere is entirely outside the view frustum.
    u32 point_culled = 0;
    /// Lights that did not fit in the buffer and were not written (directional, or visible point lights).
    ///
    /// Not zero is an error: the picture is missing light. It is also logged once per [[renderer::FrameResources]].
    u32 dropped = 0;
};

/// The per-frame buffers, in `kSlots` rotating regions so the CPU never writes data the GPU is still reading.
///
/// Call [[renderer::FrameResources::BeginFrame]] after `Device::BeginFrame`, write the frame block, the objects and the
/// lights, then bind the regions. The buffers are persistently mapped `CpuToGpu` memory; they are flushed for devices
/// whose memory is not coherent by [[renderer::FrameResources::Flush]].
///
/// - Thread-safety: thread-compatible. Not copyable.
/// - Ownership: owns its buffers; the device must outlive it.
class FrameResources final : public Recreatable
{
public:
    /// The number of rotating regions; the largest frames in flight a device allows.
    static constexpr u32 kSlots = 3;
    /// The most instanced sets of one frame whose own movement gives motion.
    static constexpr u32 kMaxMovingSets = 1024;

    /// Creates the buffers.
    ///
    /// - Param device: the device; must outlive this object.
    /// - Param max_objects: the most objects one frame writes, at least 1.
    /// - Param max_lights: the most lights one frame writes, from 1 to [[renderer::kMaxLights]].
    /// - Param max_joint_matrices: the joint palette's room per frame, in 48-byte matrices, from 1 to
    ///   [[renderer::kMaxJointMatrices]] (the setting `renderer.joint_palette_bytes` divided by 48).
    /// - Param max_instances: the room for instances per frame, at least 1.
    /// - Param max_casters: the room per frame for objects that only cast a shadow, beside `max_objects`; 0 without
    ///   shadows.
    /// - Param max_caster_joints: the room for their joint matrices, beside `max_joint_matrices`.
    /// - Ownership: check [[renderer::FrameResources::Valid]].
    /// - Aborts: `device` is null, `max_objects` is 0, `max_lights` is 0 or above [[renderer::kMaxLights]], or
    ///   `max_joint_matrices` is 0, or with `max_caster_joints` above [[renderer::kMaxJointMatrices]].
    FrameResources(rhi::Device* device, u32 max_objects, u32 max_lights = 64, u32 max_joint_matrices = 1024,
                   u32 max_instances = kDefaultFrameInstances, u32 max_casters = 0, u32 max_caster_joints = 0);
    /// Unmaps and destroys the buffers.
    ~FrameResources() override;
    FrameResources(const FrameResources&) = delete;
    FrameResources& operator=(const FrameResources&) = delete;

    /// Registers the buffers with a registry so they survive a device reset. Nothing else needs saving: every frame
    /// writes the whole frame, object and light data again from the scene.
    ///
    /// - Param resources: the registry; null does nothing.
    /// - Returns: true if registered or `resources` is null.
    /// - Fails: returns false if the registry refused.
    /// - Ownership: the registry is borrowed.
    bool RegisterWith(DeviceResources* resources) { return registration_.Attach(resources, this, tiers::kPasses); }

    /// Destroys the three buffers; `Valid` is false until `Recreate`.
    void Release() override;

    /// Creates the buffers again at their capacities.
    ///
    /// - Param device: the new device.
    /// - Returns: true if `Valid` afterwards.
    /// - Fails: returns false, logging the reason, if a buffer cannot be made or mapped.
    /// - Ownership: the device is borrowed.
    bool Recreate(rhi::Device* device) override;
    bool Live() const override { return frame_buffer_.IsValid(); }
    const char* RecreatableName() const override { return "frame resources"; }

    /// Returns whether both buffers were created and mapped.
    /// - Fails: never; false means creation failed (logged) and every write will fail.
    bool Valid() const
    {
        return frame_mapped_ != nullptr && object_mapped_ != nullptr && light_mapped_ != nullptr &&
               joint_mapped_ != nullptr && instance_mapped_ != nullptr && shadow_mapped_ != nullptr;
    }

    /// Gives the objects that only cast a shadow another amount of room, by making the buffers again. Call it between
    /// `Device::BeginFrame` and `BeginFrame`, or outside a frame.
    ///
    /// - Param max_casters: as for the constructor.
    /// - Param max_caster_joints: as for the constructor.
    /// - Returns: true with the new room; the same room as before changes nothing, unless the buffers are missing.
    /// - Fails: returns false, logging the reason, if the buffers cannot be made; the room is then what it was, and
    ///   `Valid` says whether the old buffers could be made again. If not, another call tries again.
    /// - Aborts: `max_caster_joints` is more than [[renderer::kMaxJointMatrices]] leaves.
    bool SetCasterRoom(u32 max_casters, u32 max_caster_joints);

    /// Selects the region for this frame: `frame_index % kSlots`.
    ///
    /// - Param frame_index: the device's frame number.
    /// - Aborts: the resources are not valid.
    void BeginFrame(u64 frame_index);

    /// Writes the frame block into this frame's region.
    ///
    /// - Param data: the block.
    /// - Aborts: [[renderer::FrameResources::BeginFrame]] was not called.
    void WriteFrameData(const FrameData& data);

    /// Writes one [[renderer::ObjectData]] per listed object, in list order: draw `i` uses instance index `i`.
    ///
    /// - Param scene: the scene.
    /// - Param slots: object slots, as [[renderer::RenderScene::Cull]] returns them; each must be live.
    /// - Param count: number of slots; at most the capacity given at construction.
    /// - Returns: the number written (`count`).
    /// - Aborts: `BeginFrame` was not called, `count` exceeds the capacity, or a slot is dead.
    /// - Ownership: `slots` is borrowed for the call.
    u32 WriteObjects(const RenderScene& scene, const u32* slots, u32 count, const u32* joint_offsets = nullptr);

    /// Writes the transform a drawn object had in the previous frame, for motion vectors.
    ///
    /// - Param object: the object's index in the list given to `WriteObjects`.
    /// - Param world: its previous transform.
    /// - Param joint_offset: where its previous palette starts, for a skinned object.
    /// - Aborts: `BeginFrame` was not called or `object` is out of range.
    void WritePreviousWorld(u32 object, const Mat4& world, u32 joint_offset = 0);

    /// Writes the matrix that carries a moving instanced set's positions back to the previous frame.
    ///
    /// - Param set: which moving set of this frame, from 0.
    /// - Param previous_from_current: previous world position = this matrix times the current one.
    /// - Returns: the record the set's instances name; an identity record past `kMaxMovingSets`.
    /// - Aborts: `BeginFrame` was not called.
    u32 WriteSetMotion(u32 set, const Mat4& previous_from_current);

    /// Writes the identity record that instances of a still set name.
    ///
    /// - Returns: the record.
    /// - Aborts: `BeginFrame` was not called.
    u32 StillSetMotion();
    /// Appends one skinned instance's joint matrices to this frame's palette.
    ///
    /// - Param matrices: `count` row-major 3x4 matrices (12 `f32` each), copied.
    /// - Param count: from 1 to the remaining room.
    /// - Returns: the index of the first matrix (the offset to give [[renderer::FrameResources::WriteObjects]]), or
    ///   [[renderer::kNoJoints]] when the palette does not have `count` matrices left (nothing is written).
    /// - Aborts: `BeginFrame` was not called, or `matrices` is null.
    /// - Thread-safety: thread-compatible; call from the thread that prepares the frame.
    u32 WriteJoints(const f32* matrices, u32 count);

    /// Appends the record of an object that casts a shadow and has no record from `WriteObjects`. These records have
    /// room of their own, so they never take a drawn object's.
    ///
    /// - Param object: the object.
    /// - Param joint_offset: where its palette starts ([[renderer::FrameResources::WriteCasterJoints]]), or
    ///   [[renderer::kNoJoints]] for a rigid one.
    /// - Returns: the record, an index into the object buffer as a draw's instance index is, or
    ///   [[renderer::kNoRecord]] when `MaxCasters()` are written (nothing is written then).
    /// - Aborts: `BeginFrame` was not called.
    u32 WriteCaster(const RenderObject& object, u32 joint_offset = kNoJoints);
    /// Appends the joint matrices of an object that only casts a shadow, in the room set aside for them.
    ///
    /// - Param matrices: as for [[renderer::FrameResources::WriteJoints]].
    /// - Param count: from 1 to the remaining room.
    /// - Returns: the index of the first matrix in the palette, or [[renderer::kNoJoints]] without the room.
    /// - Aborts: `BeginFrame` was not called, or `matrices` is null.
    u32 WriteCasterJoints(const f32* matrices, u32 count);
    /// Returns the record the first `WriteCaster` of a frame gets.
    /// - Fails: never.
    u32 FirstCasterRecord() const { return 2 * max_objects_ + 1 + kMaxMovingSets; }
    /// Returns the room for casters.
    /// - Fails: never.
    u32 MaxCasters() const { return max_casters_; }
    /// Returns the casters written so far this frame.
    /// - Fails: never.
    u32 CastersWritten() const { return casters_written_; }
    /// Returns the casters' joint matrices written so far this frame.
    /// - Fails: never.
    u32 CasterJointsWritten() const { return caster_joints_written_; }

    /// Appends instances to this frame's instance buffer.
    ///
    /// - Param instances: `count` instances, copied.
    /// - Param count: from 1 to the remaining room.
    /// - Returns: the index of the first instance (the first instance of the draw), or [[renderer::kNoInstances]] when
    ///   the buffer does not have `count` left (nothing is written).
    /// - Aborts: `BeginFrame` was not called, or `instances` is null.
    /// - Thread-safety: thread-compatible; call from the thread that prepares the frame.
    u32 WriteInstances(const GpuInstance* instances, u32 count);
    /// Returns the region of the instance buffer for this frame: `MaxInstances()` instances.
    BufferRegion InstanceRegion() const;
    /// Returns the instance buffer's room in instances.
    /// - Fails: never.
    u32 MaxInstances() const { return max_instances_; }
    /// Returns the instances written so far this frame.
    /// - Fails: never.
    u32 InstancesWritten() const { return instances_written_; }

    /// Returns the region of the joint palette buffer for this frame: `MaxJointMatrices()` matrices, then the casters'.
    BufferRegion JointRegion() const;
    /// Returns the palette's room in matrices.
    /// - Fails: never.
    u32 MaxJointMatrices() const { return max_joints_; }
    /// Returns the matrices written so far this frame.
    /// - Fails: never.
    u32 JointsWritten() const { return joints_written_; }

    /// Writes the scene's lights into this frame's region: directional lights first, then the visible point lights, and
    /// sums the ambient lights.
    ///
    /// Directional light directions are normalized (a zero direction lights nothing). A point light whose sphere
    /// (position, radius) is entirely outside the view frustum is left out ([[renderer::LightSummary::point_culled]]);
    /// the rest are sorted by squared distance from the camera to the light position, nearest first, ties broken by the
    /// light's slot, so the order is the same on every run. If the lights do not fit in `max_lights`, directional
    /// lights are written first and the farthest point lights are left out; the number left out is
    /// [[renderer::LightSummary::dropped]] and an error is logged (once per object). The capacity should be at least
    /// the scene's `RenderSceneDesc::max_lights`, which makes that impossible.
    ///
    /// - Param scene: the scene.
    /// - Param view: the frame block of the view being lit; its `view_projection` and `camera_position` are used.
    /// - Param shadows: the shadow views of the lights that have some, each light once; the others cast none.
    /// - Returns: the ambient sum, the counts written and the counts left out.
    /// - Aborts: [[renderer::FrameResources::BeginFrame]] was not called.
    /// - Ownership: `shadows` is borrowed for the call.
    LightSummary WriteLights(const RenderScene& scene, const FrameData& view, Span<const LightShadow> shadows = {});

    /// Lists the point and spot lights [[renderer::FrameResources::WriteLights]] would write for a view, nearest the
    /// camera first. Shadows are planned for these only.
    ///
    /// - Param scene: the scene.
    /// - Param view: as for [[renderer::FrameResources::WriteLights]].
    /// - Param out: receives the lights' slots; cleared first. Must not be null.
    /// - Fails: never.
    /// - Ownership: `out` is borrowed for the call.
    void LocalLightSlots(const RenderScene& scene, const FrameData& view, Vector<u32>* out);

    /// Writes the frame's shadow views, replacing those written before.
    ///
    /// - Param views: at most [[renderer::kMaxShadowViews]].
    /// - Aborts: `BeginFrame` was not called, or there are too many.
    /// - Ownership: `views` is borrowed for the call.
    void WriteShadowViews(Span<const ShadowViewData> views);
    /// Returns the region of the shadow view buffer for this frame: all [[renderer::kMaxShadowViews]] entries.
    /// - Aborts: `BeginFrame` was not called.
    BufferRegion ShadowViewRegion() const;

    /// Returns the lights written by the last `WriteLights`, in buffer order.
    ///
    /// It is a CPU copy, because the mapped buffer is write-only memory. Valid until the next `BeginFrame`.
    /// - Fails: never.
    /// - Ownership: borrowed.
    const LightData* WrittenLights() const { return staged_.Data(); }
    /// Returns the number of lights written by the last `WriteLights`.
    u32 WrittenLightCount() const { return lights_written_; }

    /// Makes this frame's writes visible to the GPU on devices without coherent host memory; call before submitting.
    ///
    /// - Aborts: `BeginFrame` was not called.
    void Flush();

    /// Returns the region of the frame uniform for this frame (a uniform binding).
    /// - Aborts: `BeginFrame` was not called.
    BufferRegion FrameRegion() const;
    /// Returns the region of the object storage buffer for this frame (a storage binding): every record, the
    /// casters' included.
    /// - Aborts: `BeginFrame` was not called.
    BufferRegion ObjectRegion() const;
    /// Returns the region of the light storage buffer for this frame: all `max_lights` entries.
    /// - Aborts: `BeginFrame` was not called.
    BufferRegion LightRegion() const;
    /// Returns the capacity in lights.
    u32 MaxLights() const { return max_lights_; }
    /// Returns the capacity in objects.
    u32 MaxObjects() const { return max_objects_; }

private:
    void Build();

    ScopedRegistration registration_;
    rhi::Device* device_ = nullptr;
    rhi::BufferHandle frame_buffer_;
    rhi::BufferHandle object_buffer_;
    rhi::BufferHandle light_buffer_;
    byte* light_mapped_ = nullptr;
    u32 light_element_ = 0;  // LightDataStride of the device
    rhi::BufferHandle shadow_buffer_;
    byte* shadow_mapped_ = nullptr;
    u64 shadow_stride_ = 0;
    u32 shadow_views_written_ = 0;
    struct PointEntry
    {
        f32 distance_squared;
        u32 slot;
    };
    // Fills `point_scratch_` with the point and spot lights in view, the first `room` of them the nearest in order;
    // returns how many were outside the view.
    u32 SelectPointLights(const RenderScene& scene, const FrameData& view, usize room);
    Vector<LightData> staged_;            // the written lights, in buffer order (the mapped memory is write-only)
    Vector<LightShadow> shadow_scratch_;  // the frame's shadows, sorted by slot
    Vector<PointEntry> point_scratch_;    // visible point lights while sorting; keeps its capacity between frames
    u64 light_stride_ = 0;
    u32 max_lights_ = 0;
    u32 lights_written_ = 0;
    bool warned_lights_ = false;
    byte* frame_mapped_ = nullptr;
    byte* object_mapped_ = nullptr;
    u64 frame_stride_ = 0;   // bytes between the frame regions: sizeof(FrameData) rounded to the offset alignment
    u64 object_stride_ = 0;  // bytes between the object regions
    // A region holds this frame's objects, their previous transforms, an identity, the moving sets and the casters
    // that are not drawn.
    u64 ObjectRecords() const { return 2 * static_cast<u64>(max_objects_) + 1 + kMaxMovingSets + max_casters_; }
    void WriteRecord(u32 at, const Mat4& world, u32 joint_offset = 0);
    bool motion_written_ = false;
    u32 max_objects_ = 0;
    rhi::BufferHandle joint_buffer_;
    byte* joint_mapped_ = nullptr;
    u64 joint_stride_ = 0;
    u32 max_joints_ = 0;
    u32 joints_written_ = 0;
    u32 max_casters_ = 0;
    u32 casters_written_ = 0;
    u32 max_caster_joints_ = 0;  // after the max_joints_ matrices of the drawn objects
    u32 caster_joints_written_ = 0;
    rhi::BufferHandle instance_buffer_;
    byte* instance_mapped_ = nullptr;
    u64 instance_stride_ = 0;
    u32 max_instances_ = 0;
    u32 instances_written_ = 0;
    u32 slot_ = 0;
    bool begun_ = false;
    u32 objects_written_ = 0;
};

}  // namespace vse::renderer
