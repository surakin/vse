#include "renderer/instance_write.h"

#include "log/assert.h"
#include "renderer/material.h"

namespace vse::renderer
{

namespace
{

// Gathers records in small batches into one range of the frame's buffer.
class Batch
{
public:
    Batch(FrameResources* frame, const InstancedObject& object, u32 record)
        : frame_(frame), object_(object), record_(record)
    {
    }

    // False once the buffer refused a batch.
    bool Add(const Vec3& position, const InstanceRecord& r, const InstanceExtra* extra)
    {
        const Vec3 world = object_.position + object_.rotation.RotateVector(position * object_.scale);
        const Quaternion q = object_.rotation * r.rotation;
        GpuInstance& g = batch_[filled_++];
        g.position[0] = world.x;
        g.position[1] = world.y;
        g.position[2] = world.z;
        g.rotation[0] = q.x;
        g.rotation[1] = q.y;
        g.rotation[2] = q.z;
        g.rotation[3] = q.w;
        g.scale[0] = r.scale.x * object_.scale;
        g.scale[1] = r.scale.y * object_.scale;
        g.scale[2] = r.scale.z * object_.scale;
        if (extra != nullptr)
        {
            g.tint[0] = extra->tint.x;
            g.tint[1] = extra->tint.y;
            g.tint[2] = extra->tint.z;
            g.tint[3] = extra->tint.w;
            g.custom = extra->custom;
        }
        else
        {
            g.tint[0] = g.tint[1] = g.tint[2] = g.tint[3] = 1.0f;
            g.custom = 0;
        }
        g.pad = record_;
        return filled_ != kSize || Flush();
    }

    bool Flush()
    {
        if (filled_ == 0 || full_)
        {
            return !full_;
        }
        const u32 at = frame_->WriteInstances(batch_, filled_);
        if (at == kNoInstances)
        {
            full_ = true;
            return false;
        }
        result_.first = result_.first == kNoInstances ? at : result_.first;
        result_.count += filled_;
        filled_ = 0;
        return true;
    }

    WrittenInstances Finish(u32 asked)
    {
        Flush();
        result_.dropped = asked - result_.count;
        return result_;
    }

private:
    static constexpr u32 kSize = 256;
    FrameResources* frame_;
    const InstancedObject& object_;
    u32 record_;
    GpuInstance batch_[kSize];
    u32 filled_ = 0;
    bool full_ = false;
    WrittenInstances result_;
};

}  // namespace

u32 InstanceRoom(const FrameResources& frame, bool index_stream)
{
    const u32 written = frame.InstancesWritten();
    u32 room = frame.MaxInstances() - written;
    if (index_stream)
    {
        const u32 stream = written < kObjectIndexStreamEntries ? kObjectIndexStreamEntries - written : 0;
        room = stream < room ? stream : room;
    }
    return room;
}

f32 InstanceMeshRadius(const GpuMesh& mesh)
{
    const Sphere& sphere = mesh.GetBounds().sphere;
    return sphere.center.Length() + sphere.radius;
}

Frustum FrustumInInstanceSpace(const Frustum& frustum, const InstancedObject& object)
{
    const Quaternion inverse = object.rotation.Conjugate();
    const f32 inverse_scale = 1.0f / object.scale;
    Frustum out;
    for (u32 i = 0; i < 6; ++i)
    {
        const Plane& p = frustum.planes[i];
        out.planes[i].normal = inverse.RotateVector(p.normal);
        out.planes[i].d = (p.normal.Dot(object.position) + p.d) * inverse_scale;
    }
    return out;
}

Vec3 PointInInstanceSpace(const Vec3& point, const InstancedObject& object)
{
    return object.rotation.Conjugate().RotateVector(point - object.position) * (1.0f / object.scale);
}

WrittenInstances WriteSetInstances(FrameResources* frame, const InstancedObject& object, Span<const InstanceRun> runs,
                                   u32 visible, u32 record, u32 room)
{
    ENGINE_ASSERT(frame != nullptr && object.set.Get() != nullptr, "WriteSetInstances: no frame or no set");
    Batch batch(frame, object, record);
    const u32 limit = visible < room ? visible : room;
    u32 produced = 0;
    for (const InstanceRun& run : runs)
    {
        const InstanceChunkInfo info = object.set->Chunk(run.chunk);
        const Span<const InstanceRecord> records = object.set->Records(run.chunk);
        const Span<const InstanceExtra> extras = object.set->Extras(run.chunk);
        for (u32 k = 0; k < run.count && produced < limit; ++k)
        {
            ++produced;
            const InstanceRecord& r = records[run.first + k];
            const Vec3d local = info.origin + Vec3d(r.position);
            if (!batch.Add(Vec3(static_cast<f32>(local.x), static_cast<f32>(local.y), static_cast<f32>(local.z)), r,
                           extras.Size() != 0 ? &extras[run.first + k] : nullptr))
            {
                return batch.Finish(visible);
            }
        }
        if (produced == limit)
        {
            break;
        }
    }
    return batch.Finish(visible);
}

WrittenInstances WriteTreeInstances(FrameResources* frame, const InstancedObject& object,
                                    Span<const InstanceRecord> records, Span<const InstanceExtra> extras, u32 record,
                                    u32 room)
{
    ENGINE_ASSERT(frame != nullptr && extras.Size() == records.Size(), "WriteTreeInstances: bad arguments");
    Batch batch(frame, object, record);
    const u32 asked = static_cast<u32>(records.Size());
    const u32 limit = asked < room ? asked : room;
    for (u32 k = 0; k < limit; ++k)
    {
        if (!batch.Add(records[k].position, records[k], &extras[k]))
        {
            break;
        }
    }
    return batch.Finish(asked);
}

}  // namespace vse::renderer
