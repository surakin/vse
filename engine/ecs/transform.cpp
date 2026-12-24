#include "ecs/transform.h"

#include "algorithm.h"
#include "containers/hash_map.h"
#include "ecs/query.h"
#include "math/transform.h"
#include "mem/heap_allocator.h"
#include "sync/atomic.h"

namespace vse::ecs
{

namespace
{

bool SameWorld(const WorldTransform& wa, const WorldTransform& wb)
{
    if (wa.position != wb.position)
    {
        return false;
    }
    const Mat4& a = wa.matrix;
    const Mat4& b = wb.matrix;
    for (int c = 0; c < 4; ++c)
    {
        if (a.col[c].x != b.col[c].x || a.col[c].y != b.col[c].y || a.col[c].z != b.col[c].z ||
            a.col[c].w != b.col[c].w)
        {
            return false;
        }
    }
    return true;
}

// The children of every parent, kept beside the hierarchy as a world resource (query and hierarchy indices series,
// Day 2): SetParent, ClearParent and DestroyRecursive walk a subtree through it instead of collecting every Parent link
// in the world. It is current while the world's Parent version equals `version`; anything else that changed a Parent (a
// raw Set<Parent>, a Remove, a destruction, the propagation's repair of an orphan) moves the version, and the next call
// makes the index again with one pass.
struct HierarchyIndex
{
    HierarchyIndex() : children(HeapAllocator::Default()) {}

    HashMap<Entity, Vector<Entity>, HeapAllocator> children;
    u64 version = 0;
    bool made = false;
};

void AddChild(HierarchyIndex& index, Entity parent, Entity child)
{
    Vector<Entity>* list = index.children.Find(parent);
    if (list == nullptr)
    {
        list = index.children.Emplace(parent).value;
    }
    list->Push(child);
}

void RemoveChild(HierarchyIndex& index, Entity parent, Entity child)
{
    Vector<Entity>* list = index.children.Find(parent);
    if (list == nullptr)
    {
        return;
    }
    for (usize i = 0; i < list->Size(); ++i)
    {
        if ((*list)[i] == child)
        {
            list->SwapRemove(i);
            break;
        }
    }
    if (list->Empty())
    {
        index.children.Remove(parent);
    }
}

// The world's index, made again when the world's Parent links changed behind it.
HierarchyIndex& IndexOf(World& world)
{
    world.TrackComponentVersion<Parent>();
    HierarchyIndex* index = world.TryResource<HierarchyIndex>();
    if (index == nullptr)
    {
        index = &world.SetResource(HierarchyIndex());
    }
    const u64 version = world.ComponentVersion<Parent>();
    if (!index->made || index->version != version)
    {
        index->children.Clear();
        world.Query<Read<Parent>>().ForEach([&](Entity e, const Parent& p) { AddChild(*index, p.entity, e); });
        index->version = version;
        index->made = true;
        if (TransformReport* report = world.TryResource<TransformReport>())
        {
            ++report->index_rebuilds;
        }
    }
    return *index;
}

// One entity below a root: its distance below it, and its place in a query's visiting order at the moment the subtree
// was found (the order the link pass of the old code visited them in).
struct Below
{
    Entity entity;
    u32 distance = 0;
    u64 order = 0;
};

// The descendants of `root` (not root itself) with their distance below it, in the order a query over `Parent` visits
// them now; the height of the subtree in `*height`. A forced cycle through the root ends at the root.
void Descendants(const World& world, const HierarchyIndex& index, Entity root, Vector<Below>* out, u32* height)
{
    out->Clear();
    *height = 0;
    if (index.children.Find(root) == nullptr)
    {
        return;  // a leaf, the common case when a hierarchy is built: nothing to walk or allocate
    }
    HashMap<Entity, u32, HeapAllocator> seen(HeapAllocator::Default());
    seen.Insert(root, 0);
    Vector<Entity> frontier;
    frontier.Push(root);
    for (u32 distance = 1; !frontier.Empty(); ++distance)
    {
        Vector<Entity> next;
        for (const Entity parent : frontier)
        {
            const Vector<Entity>* list = index.children.Find(parent);
            if (list == nullptr)
            {
                continue;
            }
            for (const Entity child : *list)
            {
                if (seen.Find(child) == nullptr)
                {
                    seen.Insert(child, distance);
                    Below b;
                    b.entity = child;
                    b.distance = distance;
                    b.order = world.StorageOrder(child);
                    out->Push(b);
                    next.Push(child);
                    *height = distance;
                }
            }
        }
        frontier.Swap(next);
    }
    Sort(Span<Below>(out->Data(), out->Size()), [](const Below& a, const Below& b) { return a.order < b.order; });
}

// Sets the depth of every entity of `below` to `root_depth` plus its distance, in the order of `below`.
void RebaseDepths(World& world, const Vector<Below>& below, u32 root_depth)
{
    for (const Below& b : below)
    {
        world.Set<HierarchyDepth>(b.entity, HierarchyDepth{root_depth + b.distance});
    }
}

}  // namespace

Placement LocalTransform::ToPlacement() const
{
    Transform t;
    t.rotation = rotation;
    t.scale = scale;
    return Placement::From(position, t.ToMatrix());
}

Placement WorldTransform::ToPlacement() const
{
    return Placement::From(position, matrix);
}

WorldTransform WorldTransform::FromPlacement(const Placement& placement)
{
    WorldTransform w;
    w.matrix = placement.RelativeTo(Vec3d(0, 0, 0));
    w.position = placement.position;
    return w;
}

WorldTransform WorldTransform::FromMatrix(const Mat4& m)
{
    WorldTransform w;
    w.matrix = m;
    w.position = Vec3d(m.col[3].x, m.col[3].y, m.col[3].z);
    return w;
}

namespace
{

// The world transform of `local` under `above` (null for a root): the rotation and scale multiply in single
// precision, the translation is `above.position + above.linear * local.position` in double precision.
WorldTransform ComposeWorld(const WorldTransform* above, const LocalTransform& local)
{
    WorldTransform w;
    if (above == nullptr)
    {
        w.matrix = local.ToMatrix();
        w.position = local.position;
        return w;
    }
    w.matrix = above->matrix * local.ToMatrix();
    const Mat4& a = above->matrix;
    const Vec3d& p = local.position;
    w.position = Vec3d(above->position.x + static_cast<f64>(a.col[0].x) * p.x + static_cast<f64>(a.col[1].x) * p.y +
                           static_cast<f64>(a.col[2].x) * p.z,
                       above->position.y + static_cast<f64>(a.col[0].y) * p.x + static_cast<f64>(a.col[1].y) * p.y +
                           static_cast<f64>(a.col[2].y) * p.z,
                       above->position.z + static_cast<f64>(a.col[0].z) * p.x + static_cast<f64>(a.col[1].z) * p.y +
                           static_cast<f64>(a.col[2].z) * p.z);
    w.matrix.col[3] = Vec4(static_cast<f32>(w.position.x), static_cast<f32>(w.position.y),
                           static_cast<f32>(w.position.z), 1.0f);
    return w;
}

}  // namespace

Mat4 LocalTransform::ToMatrix() const
{
    Transform t;
    t.position = position.Narrow();
    t.rotation = rotation;
    t.scale = scale;
    return t.ToMatrix();
}

LocalTransform Decompose(const Mat4& m)
{
    LocalTransform out;
    const Vec3 x(m.col[0].x, m.col[0].y, m.col[0].z);
    const Vec3 y(m.col[1].x, m.col[1].y, m.col[1].z);
    const Vec3 z(m.col[2].x, m.col[2].y, m.col[2].z);
    out.position = Vec3d(m.col[3].x, m.col[3].y, m.col[3].z);
    out.scale = Vec3(x.Length(), y.Length(), z.Length());
    if (x.Dot(y.Cross(z)) < 0.0f)
    {
        out.scale.x = -out.scale.x;  // a mirrored basis is no rotation: one axis takes the mirror
    }
    if (out.scale.x != 0.0f && out.scale.y > 0.0f && out.scale.z > 0.0f)
    {
        Mat3 rotation;
        rotation.col[0] = x * (1.0f / out.scale.x);
        rotation.col[1] = y * (1.0f / out.scale.y);
        rotation.col[2] = z * (1.0f / out.scale.z);
        out.rotation = Quaternion::FromMat3(rotation).Normalized();
    }
    return out;
}

LocalTransform LookAt(const Vec3& eye, const Vec3& target, const Vec3& up)
{
    LocalTransform out;
    out.position = eye;  // widened (exact)
    const Vec3 toward = target - eye;
    if (toward.LengthSquared() == 0.0f)
    {
        return out;
    }
    const Vec3 forward = toward.Normalized();
    const Vec3 side = forward.Cross(up);
    if (side.LengthSquared() == 0.0f)
    {
        return out;
    }
    const Vec3 right = side.Normalized();
    const Vec3 true_up = right.Cross(forward);
    Mat3 basis;
    basis.col[0] = right;
    basis.col[1] = true_up;
    basis.col[2] = forward * -1.0f;  // the local +Z axis points away from the target, so -Z looks at it
    out.rotation = Quaternion::FromMat3(basis).Normalized();
    return out;
}

Entity CreateTransformEntity(World& world, const LocalTransform& local)
{
    return world.Create(local, WorldTransform{});
}

HierarchyStatus SetParent(World& world, Entity child, Entity parent)
{
    if (!world.Exists(child) || !world.Exists(parent))
    {
        return HierarchyStatus::DeadEntity;
    }
    if (child == parent)
    {
        return HierarchyStatus::SelfParent;
    }
    // Walk up from the new parent: meeting the child means a cycle; the number of steps is the parent's depth.
    u32 parent_depth = 0;
    for (Entity up = parent;;)
    {
        const Parent* above = world.Peek<Parent>(up);
        if (above == nullptr)
        {
            break;
        }
        up = above->entity;
        ++parent_depth;
        if (up == child)
        {
            return HierarchyStatus::Cycle;
        }
        if (parent_depth > kMaxHierarchyDepth)
        {
            break;  // a deeper, malformed chain: refused below
        }
    }
    HierarchyIndex& index = IndexOf(world);
    Vector<Below> below;
    u32 height = 0;
    Descendants(world, index, child, &below, &height);
    if (parent_depth + 1 + height > kMaxHierarchyDepth)
    {
        if (TransformReport* report = world.TryResource<TransformReport>())
        {
            ++report->refused_depth;
        }
        return HierarchyStatus::TooDeep;
    }
    const Parent* before = world.Peek<Parent>(child);
    const bool had_parent = before != nullptr;
    const Entity old_parent = had_parent ? before->entity : Entity{};
    if (world.Set<Parent>(child, Parent{parent}) != Status::Ok)
    {
        return HierarchyStatus::Refused;
    }
    if (world.Set<HierarchyDepth>(child, HierarchyDepth{parent_depth + 1}) != Status::Ok)
    {
        if (!had_parent)
        {
            world.Remove<Parent>(child);  // no half-made link: a Parent without a depth is visited by no query
        }
        else
        {
            // Roll back the Parent change: restore the old parent. The
            // children index was not touched (RemoveChild/AddChild only
            // run on the success path below), so the world is unchanged.
            world.Set<Parent>(child, Parent{old_parent});
        }
        index.version = world.ComponentVersion<Parent>();  // its own writes; the index follows them
        return HierarchyStatus::Refused;
    }
    if (had_parent)
    {
        RemoveChild(index, old_parent, child);
    }
    AddChild(index, parent, child);
    index.version = world.ComponentVersion<Parent>();
    // The subtree's order was taken before the child's own migration, as the link pass of the old code took it.
    RebaseDepths(world, below, parent_depth + 1);
    return HierarchyStatus::Ok;
}

HierarchyStatus ClearParent(World& world, Entity child)
{
    if (!world.Exists(child))
    {
        return HierarchyStatus::DeadEntity;
    }
    if (!world.Has<Parent>(child))
    {
        return HierarchyStatus::Ok;
    }
    HierarchyIndex& index = IndexOf(world);
    const Entity old_parent = world.Peek<Parent>(child)->entity;
    world.Remove<Parent>(child);
    world.Remove<HierarchyDepth>(child);
    RemoveChild(index, old_parent, child);
    index.version = world.ComponentVersion<Parent>();
    Vector<Below> below;
    u32 height = 0;
    Descendants(world, index, child, &below, &height);
    RebaseDepths(world, below, 0);
    return HierarchyStatus::Ok;
}

u32 DestroyRecursive(World& world, CommandBuffer& commands, Entity root)
{
    const HierarchyIndex& index = IndexOf(world);
    Vector<Below> below;
    u32 height = 0;
    Descendants(world, index, root, &below, &height);
    u32 recorded = 0;
    // Deepest first, so a reader of the commands sees children go before their parent; within a depth, in the order a
    // query over Parent visits them (the order of the old link pass).
    for (u32 d = height; d > 0; --d)
    {
        for (const Below& b : below)
        {
            if (b.distance == d)
            {
                commands.Destroy(b.entity);
                ++recorded;
            }
        }
    }
    commands.Destroy(root);
    return recorded + 1;
}

namespace
{

using RootQuery = Query<Changed<LocalTransform>, Read<LocalTransform>, LazyWrite<WorldTransform>, Without<Parent>>;
using ChildQuery = Query<Read<Parent>, Read<HierarchyDepth>, With<LocalTransform>, With<WorldTransform>>;
using DirtyLocalQuery = Query<Changed<LocalTransform>, With<Parent>, With<HierarchyDepth>, With<WorldTransform>>;
using DirtyParentQuery = Query<Changed<Parent>, With<LocalTransform>, With<WorldTransform>>;
using DirtyDepthQuery = Query<Changed<HierarchyDepth>, With<Parent>, With<LocalTransform>, With<WorldTransform>>;

// The state of one propagation system: its queries (kept between frames so their Changed filters remember), and scratch
// buffers.
class Propagation
{
public:
    Propagation() = default;
    Propagation(Propagation&&) = default;

    void operator()(SystemContext& context)
    {
        if (roots_ == nullptr || world_id_ != context.WorldId())
        {
            roots_ = MakeUnique<RootQuery>(context.Query<Changed<LocalTransform>, Read<LocalTransform>,
                                                         LazyWrite<WorldTransform>, Without<Parent>>());
            children_ = MakeUnique<ChildQuery>(
                context.Query<Read<Parent>, Read<HierarchyDepth>, With<LocalTransform>, With<WorldTransform>>());
            dirty_local_ = MakeUnique<DirtyLocalQuery>(
                context.Query<Changed<LocalTransform>, With<Parent>, With<HierarchyDepth>, With<WorldTransform>>());
            dirty_parent_ = MakeUnique<DirtyParentQuery>(
                context.Query<Changed<Parent>, With<LocalTransform>, With<WorldTransform>>());
            dirty_depth_ = MakeUnique<DirtyDepthQuery>(
                context.Query<Changed<HierarchyDepth>, With<Parent>, With<LocalTransform>, With<WorldTransform>>());
            world_id_ = context.WorldId();
        }
        TransformReport& report = context.Resource<TransformReport>();
        ++report.frames;

        // Roots: only chunks whose local transform changed.
        const u64 visited_before = roots_->Stats().chunks_visited;
        Atomic<u64> recomputed{0};
        Atomic<u64> written{0};
        context.ForEachChunkParallel(*roots_,
                                     [&](ChunkView& view, CommandBuffer&)
                                     {
                                         Span<const LocalTransform> locals = view.Read<LocalTransform>();
                                         Span<WorldTransform> worlds = view.Write<WorldTransform>();
                                         bool any = false;
                                         u64 wrote = 0;
                                         for (usize i = 0; i < locals.Size(); ++i)
                                         {
                                             const WorldTransform w = ComposeWorld(nullptr, locals[i]);
                                             if (!SameWorld(worlds[i], w))
                                             {
                                                 worlds[i] = w;
                                                 any = true;
                                                 ++wrote;
                                             }
                                         }
                                         if (any)
                                         {
                                             view.MarkWritten<WorldTransform>();
                                         }
                                         recomputed.FetchAdd(locals.Size(), MemoryOrder::Relaxed);
                                         written.FetchAdd(wrote, MemoryOrder::Relaxed);
                                     });
        const bool roots_changed = written.Load(MemoryOrder::Relaxed) != 0 ||
                                   roots_->Stats().chunks_visited != visited_before;

        // Children: only when something could have changed.
        // A destroyed entity leaves no mark, so any destruction since the last run means a parent may have gone: look
        // at the children once.
        const u64 destroyed = context.DestroyedCount();
        bool dirty = roots_changed || destroyed != destroyed_seen_;
        destroyed_seen_ = destroyed;
        dirty_local_->ForEachChunk(
            [&](ChunkView&)
            {
                dirty = true;
                return false;
            });
        dirty_parent_->ForEachChunk(
            [&](ChunkView&)
            {
                dirty = true;
                return false;
            });
        dirty_depth_->ForEachChunk(
            [&](ChunkView&)
            {
                dirty = true;
                return false;
            });
        if (dirty)
        {
            Children(context, &report, &recomputed, &written);
        }
        report.recomputed += recomputed.Load(MemoryOrder::Relaxed);
        report.written += written.Load(MemoryOrder::Relaxed);
        roots_->Finish();
        dirty_local_->Finish();
        dirty_parent_->Finish();
        dirty_depth_->Finish();
    }

    bool TakeStats(QueryStats* out)
    {
        if (roots_ == nullptr)
        {
            return false;
        }
        *out = roots_->Stats();
        roots_->ResetStats();
        return true;
    }

private:
    // Sorts the children into depth buckets (repairing stale depths, removing dangling parents), then computes each
    // bucket in parallel, shallowest first.
    void Children(SystemContext& context, TransformReport* report, Atomic<u64>* recomputed, Atomic<u64>* written)
    {
        for (usize d = 0; d < buckets_.Size(); ++d)
        {
            buckets_[d].Clear();
        }
        children_->ForEachChunk(
            [&](ChunkView& view)
            {
                Span<const Entity> entities = view.Entities();
                Span<const Parent> parents = view.Read<Parent>();
                Span<const HierarchyDepth> depths = view.Read<HierarchyDepth>();
                for (usize i = 0; i < entities.Size(); ++i)
                {
                    const Entity parent = parents[i].entity;
                    if (!context.Exists(parent))
                    {
                        context.Commands().Remove<Parent>(entities[i]);
                        context.Commands().Remove<HierarchyDepth>(entities[i]);
                        ++report->dangling_fixed;
                        continue;
                    }
                    u32 expected = 0;
                    bool known = true;
                    if (context.Peek<Parent>(parent) != nullptr)
                    {
                        const HierarchyDepth* above = context.Peek<HierarchyDepth>(parent);
                        known = above != nullptr;
                        expected = known ? above->depth : 0;
                    }
                    u32 depth = depths[i].depth;
                    if (!known || depth != expected + 1 || depth > kMaxHierarchyDepth)
                    {
                        u32 resolved = 0;
                        if (!Resolve(context, entities[i], &resolved))
                        {
                            ++report->unresolved;
                            continue;
                        }
                        ++report->depth_repaired;
                        context.Commands().Set<HierarchyDepth>(entities[i], HierarchyDepth{resolved});
                        depth = resolved;
                    }
                    while (buckets_.Size() <= depth)
                    {
                        buckets_.Push(Vector<Entity>());
                    }
                    buckets_[depth].Push(entities[i]);
                }
            });
        for (usize d = 1; d < buckets_.Size(); ++d)
        {
            Vector<Entity>& bucket = buckets_[d];
            if (bucket.Size() == 0)
            {
                continue;
            }
            flags_.Clear();
            flags_.Resize(bucket.Size());
            auto compute = [&](usize begin, usize end)
            {
                u64 wrote = 0;
                for (usize i = begin; i < end; ++i)
                {
                    const Entity e = bucket[i];
                    const Parent* link = context.Peek<Parent>(e);
                    const LocalTransform* local = context.Peek<LocalTransform>(e);
                    WorldTransform* mine = context.Poke<WorldTransform>(e);
                    if (link == nullptr || local == nullptr || mine == nullptr)
                    {
                        continue;
                    }
                    const WorldTransform* above = context.Peek<WorldTransform>(link->entity);
                    const WorldTransform w = ComposeWorld(above, *local);
                    if (!SameWorld(*mine, w))
                    {
                        *mine = w;
                        flags_[i] = 1;
                        ++wrote;
                    }
                }
                written->FetchAdd(wrote, MemoryOrder::Relaxed);
            };
            context.ParallelFor(bucket.Size(), 0, compute);
            recomputed->FetchAdd(bucket.Size(), MemoryOrder::Relaxed);
            // Stamping touches shared chunk headers, so it happens here, on one thread, after the depth's jobs are
            // done.
            for (usize i = 0; i < bucket.Size(); ++i)
            {
                if (flags_[i] != 0)
                {
                    context.Stamp<WorldTransform>(bucket[i]);
                }
            }
        }
    }

    // Follows the parent chain from `entity` to a root: its depth, or false for a cycle, a dead link, or a chain deeper
    // than the maximum.
    static bool Resolve(SystemContext& context, Entity entity, u32* depth)
    {
        u32 steps = 0;
        for (Entity at = entity;;)
        {
            const Parent* link = context.Peek<Parent>(at);
            if (link == nullptr)
            {
                *depth = steps;
                return true;
            }
            if (!context.Exists(link->entity) || ++steps > kMaxHierarchyDepth)
            {
                return false;
            }
            at = link->entity;
        }
    }

    UniquePtr<RootQuery> roots_;
    UniquePtr<ChildQuery> children_;
    u64 destroyed_seen_ = 0;
    UniquePtr<DirtyLocalQuery> dirty_local_;
    UniquePtr<DirtyParentQuery> dirty_parent_;
    UniquePtr<DirtyDepthQuery> dirty_depth_;
    u64 world_id_ = 0;
    Vector<Vector<Entity>> buckets_;
    Vector<u8> flags_;
};

}  // namespace

SystemDesc MakeTransformSystem(const char* name)
{
    SystemDesc desc(name, detail::SystemFn(Propagation()));
    return Move(desc)
        .Reads<LocalTransform, Parent, HierarchyDepth>()
        .Writes<WorldTransform>()
        .WritesResource<TransformReport>();
}

}  // namespace vse::ecs
