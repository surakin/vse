#include "navigation/nav_cache.h"

#include "containers/array.h"
#include "jobs/parallel_for.h"
#include "lang/scalar.h"
#include "navigation/nav_math.h"

namespace vse::nav
{

namespace
{

bool TcOverlapXZ(const Aabb& a, const Aabb& b)
{
    return a.min.x <= b.max.x && a.max.x >= b.min.x && a.min.z <= b.max.z && a.max.z >= b.min.z;
}

bool TcFiniteBox(const Aabb& b)
{
    return IsFinitePoint(b.min) && IsFinitePoint(b.max) && !b.IsEmpty();
}

}  // namespace

TileCache::TileCache(NavMesh* mesh, const TileGrid* grid, const TriangleSet* triangles, const TileBins* bins,
                     const AgentType& agent, Span<const AreaVolume> volumes, const TileCacheConfig& config,
                     jobs::Scheduler* scheduler)
    : mesh_(mesh), grid_(grid), triangles_(triangles), bins_(bins), agent_(agent), config_(config),
      scheduler_(scheduler)
{
    config_.rebuilds_per_frame = config_.rebuilds_per_frame < 1
                                     ? 1
                                     : (config_.rebuilds_per_frame > 256 ? 256 : config_.rebuilds_per_frame);
    config_.max_obstacles = config_.max_obstacles < 1
                                ? 1
                                : (config_.max_obstacles > kMaxObstacles ? kMaxObstacles : config_.max_obstacles);
    if (config_.agent >= mesh->AgentCount())
    {
        config_.agent = 0;
    }
    for (const AreaVolume& v : volumes)
    {
        base_.Push(v);
    }
    layers_.Resize(grid->TileCount());
    queued_.Resize(grid->TileCount());
}

u32 TileCache::KeptLayers() const
{
    u32 n = 0;
    for (const Layer& l : layers_)
    {
        n += l.valid ? 1u : 0u;
    }
    return n;
}

Status TileCache::Insert(const AreaVolume& volume, const Aabb& bounds, u32* id)
{
    if (obstacles_.Size() >= config_.max_obstacles)
    {
        return Status::Budget;
    }
    Obstacle o;
    o.id = next_id_++;
    o.volume = volume;
    o.bounds = bounds;
    obstacles_.Push(o);
    *id = o.id;
    Queue(bounds, false);
    return Status::Ok;
}

void TileCache::Queue(const Aabb& bounds, bool drop_layers)
{
    Vector<TileCoord> tiles;
    grid_->TilesTouching(bounds, &tiles);
    for (const TileCoord c : tiles)
    {
        const u32 i = grid_->IndexOf(c);
        if (i >= layers_.Size())
        {
            continue;
        }
        if (drop_layers)
        {
            layers_[i] = Layer();
        }
        if (queued_[i] == 0)
        {
            queued_[i] = 1;
            queue_.Push(i);
        }
    }
}

Status TileCache::AddCylinder(const Vec3& centre, f32 radius, f32 min_y, f32 max_y, u32* id)
{
    *id = 0;
    AreaVolume v;
    const f32 grown = radius + agent_.radius;
    const Status st = MakeCylinderVolume(centre, grown, min_y, max_y, kAreaNotWalkable, &v);
    if (st != Status::Ok)
    {
        return Status::InvalidParam;
    }
    return Insert(v,
                  Aabb::FromMinMax(Vec3(centre.x - grown, min_y, centre.z - grown),
                                   Vec3(centre.x + grown, max_y, centre.z + grown)),
                  id);
}

Status TileCache::AddBox(const Aabb& box, u32* id)
{
    *id = 0;
    if (!TcFiniteBox(box))
    {
        return Status::InvalidParam;
    }
    const f32 r = agent_.radius;
    const Aabb grown = Aabb::FromMinMax(Vec3(box.min.x - r, box.min.y, box.min.z - r),
                                        Vec3(box.max.x + r, box.max.y, box.max.z + r));
    AreaVolume v;
    if (MakeBoxVolume(grown, kAreaNotWalkable, &v) != Status::Ok)
    {
        return Status::InvalidParam;
    }
    return Insert(v, grown, id);
}

Status TileCache::AddOrientedBox(const Vec3& centre, const Vec3& half_extents, const Vec3& forward, u32* id)
{
    *id = 0;
    if (!IsFinitePoint(centre) || !IsFinitePoint(half_extents) || !IsFinitePoint(forward) || !(half_extents.x > 0.0f) ||
        !(half_extents.y > 0.0f) || !(half_extents.z > 0.0f))
    {
        return Status::InvalidParam;
    }
    const f32 len = Sqrt(forward.x * forward.x + forward.z * forward.z);
    if (!(len > 1.0e-6f))
    {
        return Status::InvalidParam;
    }
    const f32 fx = forward.x / len;
    const f32 fz = forward.z / len;
    const f32 rx = fz;  // across: forward turned a quarter
    const f32 rz = -fx;
    const f32 hx = half_extents.x + agent_.radius;
    const f32 hz = half_extents.z + agent_.radius;
    Array<Vec3, 4> c;
    const Array<f32, 4> sx = {1.0f, 1.0f, -1.0f, -1.0f};
    const Array<f32, 4> sz = {1.0f, -1.0f, -1.0f, 1.0f};
    f32 lo_x = 1.0e30f;
    f32 hi_x = -1.0e30f;
    f32 lo_z = 1.0e30f;
    f32 hi_z = -1.0e30f;
    for (u32 i = 0; i < 4; ++i)
    {
        c[i] = Vec3(centre.x + fx * hx * sx[i] + rx * hz * sz[i], 0.0f, centre.z + fz * hx * sx[i] + rz * hz * sz[i]);
        lo_x = c[i].x < lo_x ? c[i].x : lo_x;
        hi_x = c[i].x > hi_x ? c[i].x : hi_x;
        lo_z = c[i].z < lo_z ? c[i].z : lo_z;
        hi_z = c[i].z > hi_z ? c[i].z : hi_z;
    }
    AreaVolume v;
    if (MakePolygonVolume(Span<const Vec3>(c.Data(), 4), centre.y - half_extents.y, centre.y + half_extents.y,
                          kAreaNotWalkable, &v) != Status::Ok)
    {
        return Status::InvalidParam;
    }
    return Insert(
        v, Aabb::FromMinMax(Vec3(lo_x, centre.y - half_extents.y, lo_z), Vec3(hi_x, centre.y + half_extents.y, hi_z)),
        id);
}

Status TileCache::RemoveObstacle(u32 id)
{
    for (usize i = 0; i < obstacles_.Size(); ++i)
    {
        if (obstacles_[i].id != id)
        {
            continue;
        }
        const Aabb bounds = obstacles_[i].bounds;
        for (usize k = i + 1; k < obstacles_.Size(); ++k)
        {
            obstacles_[k - 1] = obstacles_[k];
        }
        obstacles_.Pop();
        Queue(bounds, false);
        return Status::Ok;
    }
    return Status::NotFound;
}

Status TileCache::RebuildRegion(const Aabb& bound)
{
    if (!TcFiniteBox(bound))
    {
        return Status::InvalidParam;
    }
    Queue(bound, true);
    return Status::Ok;
}

Status TileCache::Rebuild(u32 tile_index, TileMesh* out)
{
    const TileCoord coord = grid_->CoordOf(tile_index);
    Layer& layer = layers_[tile_index];
    if (!layer.valid)
    {
        const Status st = BakeTileCompact(*grid_, coord, *triangles_, bins_->Triangles(tile_index), agent_,
                                          config_.options, &layer.field);
        if (st != Status::Ok)
        {
            return st;
        }
        layer.valid = true;
    }
    // The base volumes, then the obstacles that reach this tile, in the order they were added.
    const Aabb reach = grid_->BuildBounds(coord);
    Vector<AreaVolume> volumes;
    for (const AreaVolume& v : base_)
    {
        volumes.Push(v);
    }
    for (const Obstacle& o : obstacles_)
    {
        if (TcOverlapXZ(o.bounds, reach))
        {
            volumes.Push(o.volume);
        }
    }
    return BakeTileFromCompact(*grid_, coord, layer.field, Span<const AreaVolume>(volumes.Data(), volumes.Size()),
                               config_.options, out);
}

struct TileCache::RebuildJob
{
    TileCache* self = nullptr;
    const Vector<u32>* batch = nullptr;
    Vector<TileMesh>* meshes = nullptr;
    Vector<Status>* statuses = nullptr;
};

void TileCache::RebuildRange(void* user, usize begin, usize end)
{
    RebuildJob* job = static_cast<RebuildJob*>(user);
    for (usize i = begin; i < end; ++i)
    {
        (*job->statuses)[i] = job->self->Rebuild((*job->batch)[i], &(*job->meshes)[i]);
    }
}

u32 TileCache::Update()
{
    const u32 take = static_cast<u32>(queue_.Size()) < config_.rebuilds_per_frame ? static_cast<u32>(queue_.Size())
                                                                                  : config_.rebuilds_per_frame;
    if (take == 0)
    {
        return 0;
    }
    Vector<u32> batch;
    for (u32 i = 0; i < take; ++i)
    {
        batch.Push(queue_[i]);
        queued_[queue_[i]] = 0;
    }
    for (u32 i = take; i < queue_.Size(); ++i)
    {
        queue_[i - take] = queue_[i];
    }
    queue_.Resize(queue_.Size() - take);

    Vector<TileMesh> meshes;
    meshes.Resize(take);
    Vector<Status> statuses;
    statuses.Resize(take);
    RebuildJob job;
    job.self = this;
    job.batch = &batch;
    job.meshes = &meshes;
    job.statuses = &statuses;
    jobs::ParallelForBlocking(scheduler_, take, 1, &RebuildRange, &job);

    // The swap, in queue order: the mesh does not depend on which rebuild finished first.
    u32 swapped = 0;
    mesh_->BeginBatch();  // one refresh of the components and links for the whole frame's swaps
    for (u32 i = 0; i < take; ++i)
    {
        if (statuses[i] == Status::Ok && mesh_->AddTile(config_.agent, meshes[i], nullptr) == Status::Ok)
        {
            ++swapped;
        }
        else
        {
            ++failed_;
        }
    }
    mesh_->EndBatch();
    return swapped;
}

}  // namespace vse::nav
