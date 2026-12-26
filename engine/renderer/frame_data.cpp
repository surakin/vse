#include "renderer/frame_data.h"

#include "algorithm.h"

#include "lang/scalar.h"

#include "log/assert.h"
#include "renderer/renderer_log.h"
#include "cstr/mem_ops.h"

namespace vse::renderer
{

namespace
{

u64 AlignUp(u64 v, u64 a)
{
    return (v + a - 1) / a * a;
}

u64 Gcd(u64 a, u64 b)
{
    while (b != 0)
    {
        const u64 t = a % b;
        a = b;
        b = t;
    }
    return a;
}

// A slice of a structured buffer starts on the binding alignment and on a whole element (a Direct3D 12 structured view
// begins at an element; Phase 13 Day 166): the least common multiple of the two.
u64 SliceAlignment(u64 binding_alignment, u64 element)
{
    const u64 a = binding_alignment == 0 ? 1 : binding_alignment;
    return a / Gcd(a, element) * element;
}

ObjectData MakeObjectData(const RenderObject& object, u32 joint_offset)
{
    ObjectData data;
    data.world = object.transform;
    data.normal = NormalMatrix(object.transform);
    if (joint_offset != kNoJoints)
    {
        // The palette offset rides in the normal matrix's unused translation column (exact below 2^24).
        data.normal.col[3].x = static_cast<f32>(joint_offset);
    }
    return data;
}

}  // namespace

FrameData MakeFrameData(const Camera& camera, u32 width, u32 height, f32 time_seconds, f32 delta_seconds,
                        u64 frame_index)
{
    ENGINE_ASSERT(width > 0 && height > 0, "MakeFrameData: the viewport size must be at least 1x1");
    FrameData data;
    data.view = camera.View();
    data.projection = camera.Projection();
    data.view_projection = data.projection * data.view;
    data.inverse_view_projection = camera.InverseViewProjection();
    data.camera_position = Vec4(camera.position, camera.near_plane);
    data.viewport = Vec4(static_cast<f32>(width), static_cast<f32>(height), 1.0f / static_cast<f32>(width),
                         1.0f / static_cast<f32>(height));
    data.time = Vec4(time_seconds, delta_seconds, static_cast<f32>(frame_index), camera.far_plane);
    data.motion_view_projection = data.view_projection;
    data.previous_view_projection = data.view_projection;
    return data;
}

FrameResources::FrameResources(rhi::Device* device, u32 max_objects, u32 max_lights, u32 max_joint_matrices,
                               u32 max_instances, u32 max_casters, u32 max_caster_joints)
    : device_(device), max_lights_(max_lights), max_objects_(max_objects), max_joints_(max_joint_matrices),
      max_casters_(max_casters), max_caster_joints_(max_caster_joints), max_instances_(max_instances)
{
    ENGINE_ASSERT(device != nullptr && max_objects > 0 && max_lights > 0 && max_lights <= kMaxLights &&
                      max_joint_matrices > 0 && max_joint_matrices <= kMaxJointMatrices &&
                      max_caster_joints <= kMaxJointMatrices - max_joint_matrices && max_instances > 0,
                  "FrameResources: need a device, at least one object, one to kMaxLights lights and a joint palette");
    Build();
}

void FrameResources::Build()
{
    rhi::Device* device = device_;
    const u32 max_lights = max_lights_;
    const rhi::DeviceCaps& caps = device->Caps();
    frame_stride_ = AlignUp(sizeof(FrameData), caps.min_uniform_buffer_offset_alignment);
    object_stride_ = AlignUp(ObjectRecords() * sizeof(ObjectData),
                             SliceAlignment(caps.min_storage_buffer_offset_alignment, sizeof(ObjectData)));
    light_element_ = LightDataStride(caps.shader_format);
    light_stride_ = AlignUp(static_cast<u64>(max_lights) * light_element_,
                            SliceAlignment(caps.min_storage_buffer_offset_alignment, light_element_));
    shadow_stride_ = AlignUp(static_cast<u64>(kMaxShadowViews) * sizeof(ShadowViewData),
                             SliceAlignment(caps.min_storage_buffer_offset_alignment, sizeof(ShadowViewData)));

    joint_stride_ = AlignUp((static_cast<u64>(max_joints_) + max_caster_joints_) * kJointMatrixBytes,
                            SliceAlignment(caps.min_storage_buffer_offset_alignment, kJointMatrixBytes));

    instance_stride_ = AlignUp(static_cast<u64>(max_instances_) * sizeof(GpuInstance),
                               SliceAlignment(caps.min_storage_buffer_offset_alignment, sizeof(GpuInstance)));

    rhi::BufferDesc bd;
    bd.location = rhi::MemoryLocation::CpuToGpu;
    bd.size = frame_stride_ * kSlots;
    bd.usage = rhi::BufferUsage::Uniform;
    bd.debug_name = "frame data";
    frame_buffer_ = device->CreateBuffer(bd);
    bd.size = object_stride_ * kSlots;
    bd.usage = rhi::BufferUsage::Storage;
    bd.debug_name = "object data";
    object_buffer_ = device->CreateBuffer(bd);
    bd.size = light_stride_ * kSlots;
    bd.debug_name = "light data";
    light_buffer_ = device->CreateBuffer(bd);
    bd.size = joint_stride_ * kSlots;
    bd.debug_name = "joint palette";
    joint_buffer_ = device->CreateBuffer(bd);
    bd.size = instance_stride_ * kSlots;
    bd.debug_name = "instance records";
    instance_buffer_ = device->CreateBuffer(bd);
    bd.size = shadow_stride_ * kSlots;
    bd.debug_name = "shadow views";
    shadow_buffer_ = device->CreateBuffer(bd);

    if (frame_buffer_.IsValid() && object_buffer_.IsValid() && light_buffer_.IsValid() && joint_buffer_.IsValid() &&
        instance_buffer_.IsValid() && shadow_buffer_.IsValid() && staged_.TryResize(max_lights) &&
        point_scratch_.TryReserve(max_lights))
    {
        frame_mapped_ = static_cast<byte*>(device->MapBuffer(frame_buffer_));
        object_mapped_ = static_cast<byte*>(device->MapBuffer(object_buffer_));
        light_mapped_ = static_cast<byte*>(device->MapBuffer(light_buffer_));
        joint_mapped_ = static_cast<byte*>(device->MapBuffer(joint_buffer_));
        instance_mapped_ = static_cast<byte*>(device->MapBuffer(instance_buffer_));
        shadow_mapped_ = static_cast<byte*>(device->MapBuffer(shadow_buffer_));
    }
    if (!Valid())
    {
        RenderLog(LogVerbosity::Error, "FrameResources: creating or mapping the per-frame buffers failed");
        Release();
    }
}

FrameResources::~FrameResources()
{
    registration_.Reset();
    Release();
}

void FrameResources::Release()
{
    if (device_ == nullptr)
    {
        return;
    }
    if (frame_mapped_ != nullptr)
    {
        device_->UnmapBuffer(frame_buffer_);
    }
    if (object_mapped_ != nullptr)
    {
        device_->UnmapBuffer(object_buffer_);
    }
    if (light_mapped_ != nullptr)
    {
        device_->UnmapBuffer(light_buffer_);
    }
    if (joint_mapped_ != nullptr)
    {
        device_->UnmapBuffer(joint_buffer_);
    }
    if (joint_buffer_.IsValid())
    {
        device_->DestroyBuffer(joint_buffer_);
    }
    if (instance_mapped_ != nullptr)
    {
        device_->UnmapBuffer(instance_buffer_);
    }
    if (instance_buffer_.IsValid())
    {
        device_->DestroyBuffer(instance_buffer_);
    }
    if (shadow_mapped_ != nullptr)
    {
        device_->UnmapBuffer(shadow_buffer_);
    }
    if (shadow_buffer_.IsValid())
    {
        device_->DestroyBuffer(shadow_buffer_);
    }
    if (frame_buffer_.IsValid())
    {
        device_->DestroyBuffer(frame_buffer_);
    }
    if (object_buffer_.IsValid())
    {
        device_->DestroyBuffer(object_buffer_);
    }
    if (light_buffer_.IsValid())
    {
        device_->DestroyBuffer(light_buffer_);
    }
    frame_mapped_ = nullptr;
    object_mapped_ = nullptr;
    light_mapped_ = nullptr;
    joint_mapped_ = nullptr;
    joint_buffer_ = {};
    instance_mapped_ = nullptr;
    instance_buffer_ = {};
    shadow_mapped_ = nullptr;
    shadow_buffer_ = {};
    frame_buffer_ = {};
    object_buffer_ = {};
    light_buffer_ = {};
    begun_ = false;
    joints_written_ = 0;
    casters_written_ = 0;
    caster_joints_written_ = 0;
    instances_written_ = 0;
    objects_written_ = 0;
    lights_written_ = 0;
    shadow_views_written_ = 0;
}

bool FrameResources::Recreate(rhi::Device* device)
{
    device_ = device;
    Build();
    return Valid();
}

bool FrameResources::SetCasterRoom(u32 max_casters, u32 max_caster_joints)
{
    ENGINE_ASSERT(max_caster_joints <= kMaxJointMatrices - max_joints_,
                  "FrameResources::SetCasterRoom: more joint matrices than an offset can name");
    const bool same = max_casters == max_casters_ && max_caster_joints == max_caster_joints_;
    if (same && Valid())
    {
        return true;
    }
    const u32 old_casters = max_casters_;
    const u32 old_joints = max_caster_joints_;
    Release();
    max_casters_ = max_casters;
    max_caster_joints_ = max_caster_joints;
    Build();
    if (Valid())
    {
        return true;
    }
    if (!same)
    {
        max_casters_ = old_casters;
        max_caster_joints_ = old_joints;
        Build();
    }
    return false;
}

void FrameResources::BeginFrame(u64 frame_index)
{
    ENGINE_ASSERT(Valid(), "FrameResources::BeginFrame: the resources are not valid");
    slot_ = static_cast<u32>(frame_index % kSlots);
    begun_ = true;
    objects_written_ = 0;
    lights_written_ = 0;
    joints_written_ = 0;
    casters_written_ = 0;
    caster_joints_written_ = 0;
    instances_written_ = 0;
    shadow_views_written_ = 0;
    motion_written_ = false;
}

void FrameResources::WriteFrameData(const FrameData& data)
{
    ENGINE_ASSERT(begun_, "FrameResources::WriteFrameData: BeginFrame was not called");
    FrameData written = data;
    written.motion = Vec4(static_cast<f32>(max_objects_), 0.0f, 0.0f, 0.0f);
    MemCopy(frame_mapped_ + frame_stride_ * slot_, &written, sizeof(FrameData));
}

u32 FrameResources::WriteObjects(const RenderScene& scene, const u32* slots, u32 count, const u32* joint_offsets)
{
    ENGINE_ASSERT(begun_, "FrameResources::WriteObjects: BeginFrame was not called");
    ENGINE_ASSERT(count <= max_objects_ && (slots != nullptr || count == 0),
                  "FrameResources::WriteObjects: too many objects or null list");
    byte* base = object_mapped_ + object_stride_ * slot_;
    for (u32 i = 0; i < count; ++i)
    {
        const ObjectData data = MakeObjectData(scene.ObjectAt(slots[i]),
                                               joint_offsets != nullptr ? joint_offsets[i] : kNoJoints);
        MemCopy(base + static_cast<usize>(i) * sizeof(ObjectData), &data, sizeof(ObjectData));
    }
    objects_written_ = count;
    return count;
}

void FrameResources::WritePreviousWorld(u32 object, const Mat4& world, u32 joint_offset)
{
    ENGINE_ASSERT(begun_ && object < max_objects_, "FrameResources::WritePreviousWorld: not begun or out of range");
    WriteRecord(max_objects_ + object, world, joint_offset);
}

u32 FrameResources::WriteSetMotion(u32 set, const Mat4& previous_from_current)
{
    ENGINE_ASSERT(begun_, "FrameResources::WriteSetMotion: BeginFrame was not called");
    if (set >= kMaxMovingSets)
    {
        return StillSetMotion();  // past the room: these sets have the camera's motion only
    }
    const u32 at = 2 * max_objects_ + 1 + set;
    WriteRecord(at, previous_from_current);
    return at;
}

u32 FrameResources::StillSetMotion()
{
    ENGINE_ASSERT(begun_, "FrameResources::StillSetMotion: BeginFrame was not called");
    WriteRecord(2 * max_objects_, Mat4::Identity());
    return 2 * max_objects_;
}

void FrameResources::WriteRecord(u32 at, const Mat4& world, u32 joint_offset)
{
    ObjectData data;
    data.world = world;
    data.normal = Mat4::Identity();
    data.normal.col[3].x = static_cast<f32>(joint_offset);  // as in WriteObjects
    MemCopy(object_mapped_ + object_stride_ * slot_ + static_cast<usize>(at) * sizeof(ObjectData), &data,
            sizeof(ObjectData));
    motion_written_ = true;
}

u32 FrameResources::WriteJoints(const f32* matrices, u32 count)
{
    ENGINE_ASSERT(begun_ && matrices != nullptr, "FrameResources::WriteJoints: BeginFrame was not called or null");
    if (count == 0 || count > max_joints_ - joints_written_)
    {
        return kNoJoints;
    }
    const u32 offset = joints_written_;
    MemCopy(joint_mapped_ + joint_stride_ * slot_ + static_cast<usize>(offset) * kJointMatrixBytes, matrices,
            static_cast<usize>(count) * kJointMatrixBytes);
    joints_written_ += count;
    return offset;
}

u32 FrameResources::WriteCaster(const RenderObject& object, u32 joint_offset)
{
    ENGINE_ASSERT(begun_, "FrameResources::WriteCaster: BeginFrame was not called");
    if (casters_written_ == max_casters_)
    {
        return kNoRecord;
    }
    const u32 record = FirstCasterRecord() + casters_written_++;
    const ObjectData data = MakeObjectData(object, joint_offset);
    MemCopy(object_mapped_ + object_stride_ * slot_ + static_cast<usize>(record) * sizeof(ObjectData), &data,
            sizeof(ObjectData));
    return record;
}

u32 FrameResources::WriteCasterJoints(const f32* matrices, u32 count)
{
    ENGINE_ASSERT(begun_ && matrices != nullptr,
                  "FrameResources::WriteCasterJoints: BeginFrame was not called or null");
    if (count == 0 || count > max_caster_joints_ - caster_joints_written_)
    {
        return kNoJoints;
    }
    const u32 offset = max_joints_ + caster_joints_written_;
    MemCopy(joint_mapped_ + joint_stride_ * slot_ + static_cast<usize>(offset) * kJointMatrixBytes, matrices,
            static_cast<usize>(count) * kJointMatrixBytes);
    caster_joints_written_ += count;
    return offset;
}

u32 FrameResources::WriteInstances(const GpuInstance* instances, u32 count)
{
    ENGINE_ASSERT(begun_ && instances != nullptr, "FrameResources::WriteInstances: BeginFrame was not called or null");
    if (count == 0 || count > max_instances_ - instances_written_)
    {
        return kNoInstances;
    }
    const u32 offset = instances_written_;
    MemCopy(instance_mapped_ + instance_stride_ * slot_ + static_cast<usize>(offset) * sizeof(GpuInstance), instances,
            static_cast<usize>(count) * sizeof(GpuInstance));
    instances_written_ += count;
    return offset;
}

BufferRegion FrameResources::InstanceRegion() const
{
    ENGINE_ASSERT(begun_, "FrameResources::InstanceRegion: BeginFrame was not called");
    return BufferRegion{instance_buffer_, instance_stride_ * slot_,
                        static_cast<u64>(max_instances_) * sizeof(GpuInstance)};
}

u32 FrameResources::SelectPointLights(const RenderScene& scene, const FrameData& view, usize room)
{
    u32 culled = 0;
    // Cull against the frustum and sort the rest by distance (nearest first), as far as there is room.
    const Frustum frustum = Frustum::FromViewProjection(view.view_projection);
    const Vec3 eye(view.camera_position.x, view.camera_position.y, view.camera_position.z);
    point_scratch_.Clear();
    for (u32 slot = 0; slot < scene.LightSlotCount(); ++slot)
    {
        if (!scene.LightSlotAlive(slot))
        {
            continue;
        }
        const Light& light = scene.LightAt(slot);
        if (light.type != LightType::Point && light.type != LightType::Spot)
        {
            continue;  // spot lights are point lights with a cone: the same volumes (glTF coverage Day 11)
        }
        BoundingSphere sphere;
        sphere.center = light.position;
        sphere.radius = light.radius;
        if (frustum.TestSphere(sphere) == Containment::Outside)
        {
            ++culled;
            continue;
        }
        const Vec3 to = light.position - eye;
        point_scratch_.Push(PointEntry{to.x * to.x + to.y * to.y + to.z * to.z, slot});
    }
    if (point_scratch_.Size() > 1)
    {
        // Only the nearest that fit are written: select and sort those (container audit Day 6: every visible light was
        // sorted). The order is total (distance, then slot), so the lights and their order are those of a full sort.
        PartialSort(Span<PointEntry>(point_scratch_.Data(), point_scratch_.Size()), room,
                    [](const PointEntry& x, const PointEntry& y)
                    {
                        return x.distance_squared < y.distance_squared ||
                               (x.distance_squared == y.distance_squared && x.slot < y.slot);
                    });
    }
    return culled;
}

void FrameResources::LocalLightSlots(const RenderScene& scene, const FrameData& view, Vector<u32>* out)
{
    usize directional = 0;
    for (u32 slot = 0; slot < scene.LightSlotCount(); ++slot)
    {
        directional += scene.LightSlotAlive(slot) && scene.LightAt(slot).type == LightType::Directional ? 1u : 0u;
    }
    const usize room = directional < max_lights_ ? max_lights_ - directional : 0;
    SelectPointLights(scene, view, room);
    out->Clear();
    for (usize i = 0; i < point_scratch_.Size() && i < room; ++i)
    {
        out->Push(point_scratch_[i].slot);
    }
}

LightSummary FrameResources::WriteLights(const RenderScene& scene, const FrameData& view,
                                         Span<const LightShadow> shadows)
{
    ENGINE_ASSERT(begun_, "FrameResources::WriteLights: BeginFrame was not called");
    shadow_scratch_.Clear();
    for (const LightShadow& shadow : shadows)
    {
        shadow_scratch_.Push(shadow);
    }
    Sort(Span<LightShadow>(shadow_scratch_.Data(), shadow_scratch_.Size()),
         [](const LightShadow& a, const LightShadow& b) { return a.slot < b.slot; });
    const auto give_shadow = [this](LightData* light, u32 slot)
    {
        const usize at = LowerBound(shadow_scratch_, slot,
                                    [](const LightShadow& shadow, u32 value) { return shadow.slot < value; });
        if (at < shadow_scratch_.Size() && shadow_scratch_[at].slot == slot)
        {
            light->shadow_first = shadow_scratch_[at].first_view;
            light->shadow_count = shadow_scratch_[at].view_count;
        }
    };
    LightSummary summary;
    LightData* out = staged_.Data();
    u32 n = 0;
    // Directional lights first, then point lights, so the shader's loops are contiguous ranges.
    for (u32 slot = 0; slot < scene.LightSlotCount(); ++slot)
    {
        if (!scene.LightSlotAlive(slot))
        {
            continue;
        }
        const Light& light = scene.LightAt(slot);
        if (light.type == LightType::Ambient)
        {
            summary.ambient = summary.ambient + light.color * light.intensity;
            continue;
        }
        if (light.type != LightType::Directional)
        {
            continue;
        }
        if (n == max_lights_)
        {
            ++summary.dropped;
            continue;
        }
        LightData d;
        Vec3 dir = light.direction;
        const f32 len = Sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
        // The shader assumes a unit vector; a zero direction stays zero and lights nothing.
        dir = len > 1e-6f ? Vec3(dir.x / len, dir.y / len, dir.z / len) : Vec3(0, 0, 0);
        d.direction = Vec4(dir, 0.0f);
        d.color = Vec4(light.color * light.intensity, 0.0f);
        d.position_radius = Vec4(0, 0, 0, 0);
        give_shadow(&d, slot);
        out[n++] = d;
        ++summary.directional_count;
    }
    summary.point_culled = SelectPointLights(scene, view, n < max_lights_ ? max_lights_ - n : 0);
    for (usize i = 0; i < point_scratch_.Size(); ++i)
    {
        if (n == max_lights_)
        {
            summary.dropped += static_cast<u32>(point_scratch_.Size() - i);
            break;
        }
        const Light& light = scene.LightAt(point_scratch_[i].slot);
        LightData d;
        d.direction = Vec4(0, 0, 0, 1.0f);
        d.color = Vec4(light.color * light.intensity, 0.0f);
        d.position_radius = Vec4(light.position, light.radius);
        if (light.type == LightType::Spot)
        {
            // The cone as glTF writes it: factor = saturate(cos(angle) * scale + offset)^2, carried in the unit
            // direction's length and in color.w.
            Vec3 dir = light.direction;
            const f32 len = Sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
            dir = len > 1e-6f ? Vec3(dir.x / len, dir.y / len, dir.z / len) : Vec3(0, 1, 0);
            const f32 cos_inner = Cos(light.inner_cone);
            const f32 cos_outer = Cos(light.outer_cone);
            const f32 scale = 1.0f / FMax(1e-3f, cos_inner - cos_outer);
            d.direction = Vec4(dir * scale, 1.0f);
            d.color.w = -cos_outer * scale;
        }
        give_shadow(&d, point_scratch_[i].slot);
        out[n++] = d;
        ++summary.point_count;
    }
    if (summary.dropped > 0 && !warned_lights_)
    {
        warned_lights_ = true;
        RenderLog(
            LogVerbosity::Error,
            "FrameResources: %u lights do not fit in the %u the light buffer holds and were left out (logged once)",
            summary.dropped, max_lights_);
    }
    byte* mapped = light_mapped_ + light_stride_ * slot_;
    for (u32 i = 0; i < n; ++i)  // the shader's stride may be shorter than the struct
    {
        MemCopy(mapped + static_cast<usize>(i) * light_element_, &out[i], light_element_);
    }
    lights_written_ = n;
    return summary;
}

void FrameResources::WriteShadowViews(Span<const ShadowViewData> views)
{
    ENGINE_ASSERT(begun_ && views.Size() <= kMaxShadowViews,
                  "FrameResources::WriteShadowViews: BeginFrame was not called or there are too many views");
    shadow_views_written_ = static_cast<u32>(views.Size());
    if (!views.Empty())
    {
        MemCopy(shadow_mapped_ + shadow_stride_ * slot_, views.Data(), views.Size() * sizeof(ShadowViewData));
    }
}

BufferRegion FrameResources::ShadowViewRegion() const
{
    ENGINE_ASSERT(begun_, "FrameResources::ShadowViewRegion: BeginFrame was not called");
    return BufferRegion{shadow_buffer_, shadow_stride_ * slot_,
                        static_cast<u64>(kMaxShadowViews) * sizeof(ShadowViewData)};
}

void FrameResources::Flush()
{
    ENGINE_ASSERT(begun_, "FrameResources::Flush: BeginFrame was not called");
    device_->FlushMappedBuffer(frame_buffer_, frame_stride_ * slot_, sizeof(FrameData));
    if (lights_written_ > 0)
    {
        device_->FlushMappedBuffer(light_buffer_, light_stride_ * slot_,
                                   static_cast<u64>(lights_written_) * light_element_);
    }
    if (shadow_views_written_ > 0)
    {
        device_->FlushMappedBuffer(shadow_buffer_, shadow_stride_ * slot_,
                                   static_cast<u64>(shadow_views_written_) * sizeof(ShadowViewData));
    }
    if (joints_written_ > 0)
    {
        device_->FlushMappedBuffer(joint_buffer_, joint_stride_ * slot_,
                                   static_cast<u64>(joints_written_) * kJointMatrixBytes);
    }
    if (caster_joints_written_ > 0)
    {
        device_->FlushMappedBuffer(joint_buffer_,
                                   joint_stride_ * slot_ + static_cast<u64>(max_joints_) * kJointMatrixBytes,
                                   static_cast<u64>(caster_joints_written_) * kJointMatrixBytes);
    }
    if (casters_written_ > 0 && !motion_written_)  // with motion the whole region is flushed below
    {
        device_->FlushMappedBuffer(object_buffer_,
                                   object_stride_ * slot_ + static_cast<u64>(FirstCasterRecord()) * sizeof(ObjectData),
                                   static_cast<u64>(casters_written_) * sizeof(ObjectData));
    }
    if (instances_written_ > 0)
    {
        device_->FlushMappedBuffer(instance_buffer_, instance_stride_ * slot_,
                                   static_cast<u64>(instances_written_) * sizeof(GpuInstance));
    }
    if (motion_written_)
    {
        device_->FlushMappedBuffer(object_buffer_, object_stride_ * slot_, ObjectRecords() * sizeof(ObjectData));
    }
    else if (objects_written_ > 0)
    {
        device_->FlushMappedBuffer(object_buffer_, object_stride_ * slot_,
                                   static_cast<u64>(objects_written_) * sizeof(ObjectData));
    }
}

BufferRegion FrameResources::FrameRegion() const
{
    ENGINE_ASSERT(begun_, "FrameResources::FrameRegion: BeginFrame was not called");
    return BufferRegion{frame_buffer_, frame_stride_ * slot_, sizeof(FrameData)};
}

BufferRegion FrameResources::ObjectRegion() const
{
    ENGINE_ASSERT(begun_, "FrameResources::ObjectRegion: BeginFrame was not called");
    return BufferRegion{object_buffer_, object_stride_ * slot_, ObjectRecords() * sizeof(ObjectData)};
}

BufferRegion FrameResources::JointRegion() const
{
    ENGINE_ASSERT(begun_, "FrameResources::JointRegion: BeginFrame was not called");
    return BufferRegion{joint_buffer_, joint_stride_ * slot_,
                        (static_cast<u64>(max_joints_) + max_caster_joints_) * kJointMatrixBytes};
}

BufferRegion FrameResources::LightRegion() const
{
    ENGINE_ASSERT(begun_, "FrameResources::LightRegion: BeginFrame was not called");
    return BufferRegion{light_buffer_, light_stride_ * slot_, static_cast<u64>(max_lights_) * light_element_};
}

}  // namespace vse::renderer
