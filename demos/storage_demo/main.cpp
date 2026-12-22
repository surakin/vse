// storage_demo: Phase 19 Day 264. A city of entities with transforms, a parent hierarchy and the spatial sets is saved
// to a SQLite file, loaded into a fresh world, and checked against the original: every stored component equal, the
// derived state (world transforms, spatial sets) rebuilt by the systems and answering the same queries as the original
// and as a brute-force scan. Then the world runs with the autosaver and the last autosave is loaded again. Headless:
// nothing is drawn (the render scene bridge needs the meshes of Phase 22's assets, KNOWN-ISSUES.md).
//
//   storage_demo [--entities N]  entity count (default 20000; a fifth are static blocks)
//                [--frames N]    frames to run with autosave (default 60)
//                [--file PATH]   the database file (default: a scratch file, removed afterwards); sets storage.path
//                [--columns]     keep the column tables too (storage.layout = columns)
#include "app/application.h"
#include "containers/vector.h"
#include "cstr/format.h"
#include "log/output.h"
#include "cstr/cstr.h"
#include "cstr/number.h"
#include "database/database_settings.h"
#include "algorithm.h"
#include "database/sqlite/sqlite_database.h"
#include "ecs/schedule.h"
#include "ecs/transform.h"
#include "ecs/world.h"
#include "io/file_system.h"
#include "io/path.h"
#include "lang/scalar.h"
#include "math/geometry.h"
#include "os/console.h"
#include "os/os.h"
#include "settings/registry.h"
#include "spatial/components.h"
#include "spatial/entity_query.h"
#include "spatial/spatial_sync.h"
#include "spatial/spatial_world.h"
#include "storage/async_storage.h"
#include "storage/builtin_components.h"
#include "storage/identity.h"
#include "storage/local_storage.h"
#include "storage/storage_settings.h"

using namespace vse;

namespace
{

struct Rng
{
    u64 state = 0x9E3779B97F4A7C15ull;
    u32 Next()
    {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<u32>(state >> 33);
    }
    f32 Range(f32 lo, f32 hi)
    {
        return lo + (hi - lo) * (static_cast<f32>(Next() & 0xFFFFFF) / static_cast<f32>(1u << 24));
    }
};

// A world with the systems that derive its state.
struct City
{
    ecs::World world;
    ecs::Schedule schedule;
    storage::KeyIndex index;
    Vector<ecs::Entity> agents;

    bool Setup(jobs::Scheduler* jobs)
    {
        world.SetResource(ecs::TransformReport{});
        world.SetResource(spatial::SpatialWorld());
        schedule.Add(ecs::MakeTransformSystem("transforms"));
        schedule.Add(spatial::MakeSpatialSyncSystem("spatial_sync").InStage(ecs::kPostUpdate));
        schedule.SetScheduler(jobs);
        return schedule.Build().ok;
    }
    void Step(f32 dt) { schedule.Run(world, dt); }
};

Aabb BoxOf(const Vec3& c, const Vec3& h)
{
    return Aabb::FromMinMax(c - h, c + h);
}

// The stored components of every keyed entity, as bytes in key order: "key, then id and bytes of each stored
// component".
bool Image(const storage::ComponentRegistry& registry, City& city, Vector<byte>* out)
{
    Vector<storage::EntityKey> keys;
    Vector<ecs::Entity> entities;
    city.world.Query<ecs::Read<storage::EntityKeyComponent>>().ForEach(
        [&](ecs::Entity e, const storage::EntityKeyComponent& k)
        {
            keys.Push(k.key);
            entities.Push(e);
        });
    Vector<usize> order;
    for (usize i = 0; i < keys.Size(); ++i)
    {
        order.Push(i);
    }
    Sort(Span<usize>(order.Data(), order.Size()), [&](usize a, usize b) { return keys[a] < keys[b]; });
    const storage::CodecLimits limits;
    bytes::ByteWriter w;
    for (usize n = 0; n < order.Size(); ++n)
    {
        const usize i = order[n];
        w.WriteU64(keys[i].high);
        w.WriteU64(keys[i].low);
        for (u32 c = 0; c < registry.Count(); ++c)
        {
            const storage::RegisteredComponent& comp = registry.At(c);
            if (!comp.IsStored() || comp.EcsId() == ecs::kInvalidComponent ||
                !city.world.HasById(entities[i], comp.EcsId()))
            {
                continue;
            }
            w.WriteU32(comp.Id());
            if (comp.Encode(city.world.CellOf(entities[i], comp.EcsId()), w, limits).Failed())
            {
                return false;
            }
        }
        const ecs::Parent* p = city.world.Peek<ecs::Parent>(entities[i]);
        const storage::EntityKey pk = p != nullptr ? city.index.KeyOf(p->entity) : storage::EntityKey{};
        w.WriteU64(pk.high);
        w.WriteU64(pk.low);
    }
    const ByteSpan bytes = w.Bytes();
    for (usize i = 0; i < bytes.Size(); ++i)
    {
        out->Push(bytes[i]);
    }
    return true;
}

bool SameBytes(const Vector<byte>& a, const Vector<byte>& b)
{
    if (a.Size() != b.Size())
    {
        return false;
    }
    for (usize i = 0; i < a.Size(); ++i)
    {
        if (a[i] != b[i])
        {
            return false;
        }
    }
    return true;
}

// The keys of the entities a query returned, sorted.
void KeysOf(City& city, const Vector<ecs::Entity>& entities, Vector<storage::EntityKey>* out)
{
    for (usize i = 0; i < entities.Size(); ++i)
    {
        out->Push(city.index.KeyOf(entities[i]));
    }
    Sort(Span<storage::EntityKey>(out->Data(), out->Size()));
}

bool SameKeys(const Vector<storage::EntityKey>& a, const Vector<storage::EntityKey>& b)
{
    if (a.Size() != b.Size())
    {
        return false;
    }
    for (usize i = 0; i < a.Size(); ++i)
    {
        if (!(a[i] == b[i]))
        {
            return false;
        }
    }
    return true;
}

// The spatial sets of two cities answer the same, and the same as a scan of the world boxes. Returns the number of
// boxes that disagreed.
u32 CompareSpatial(City& a, City& b, f32 half, u32 probes)
{
    Rng rng;
    rng.state = 99;
    u32 bad = 0;
    for (u32 i = 0; i < probes; ++i)
    {
        const Vec3 center(rng.Range(-half, half), 2.0f, rng.Range(-half, half));
        const Aabbd box = BoxOf(center, Vec3(rng.Range(2, 40), 6, rng.Range(2, 40)));
        Vector<ecs::Entity> ha, hb;
        spatial::OverlapEntities(a.world.Resource<spatial::SpatialWorld>(), spatial::kRenderSet, box,
                                 spatial::QueryFilter(), &ha);
        spatial::OverlapEntities(b.world.Resource<spatial::SpatialWorld>(), spatial::kRenderSet, box,
                                 spatial::QueryFilter(), &hb);
        Vector<storage::EntityKey> ka, kb, scan;
        KeysOf(a, ha, &ka);
        KeysOf(b, hb, &kb);
        Vector<ecs::Entity> brute;
        b.world.Query<ecs::Read<spatial::WorldBounds>, ecs::Read<spatial::SpatialMembership>>().ForEach(
            [&](ecs::Entity e, const spatial::WorldBounds& wb, const spatial::SpatialMembership& m)
            {
                if ((m.sets & 1u) != 0 && Overlaps(wb.box, box))
                {
                    brute.Push(e);
                }
            });
        KeysOf(b, brute, &scan);
        if (!SameKeys(ka, kb) || !SameKeys(kb, scan))
        {
            ++bad;
        }
    }
    return bad;
}

bool Failed(const char* what)
{
    out::PrintError("storage_demo: FAILED: %s\n", what);
    return false;
}

const os::CommandLineOption kCliOptions[] = {{"entities", true}, {"file", true}, {"columns", false}};

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "storage_demo";
    desc.usage = "usage: PROGRAM [--entities N] [--frames N] [--file PATH] [--columns]\n";
    desc.options = Span<const os::CommandLineOption>(kCliOptions, 3);
    desc.window = false;
    desc.headless_option = false;
    return desc;
}

// Saves and loads once at the start, runs the autosaver a tick a frame, and checks the last autosave after the last
// one.
class StorageDemo final : public app::Application
{
public:
    StorageDemo() : app::Application(Desc()) {}
    // The scratch directory, to remove once the database is closed.
    const io::Path& Scratch() const { return scratch_; }

protected:
    bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override;
    bool OnStart() override;
    void OnTick(const loop::TickInfo& tick, const app::Input&) override
    {
        if (!Frame(static_cast<u32>(tick.index)))
        {
            Quit(kExitFailure);
        }
        else if (tick.index + 1 == Frames())
        {
            const bool ok = Finish();
            if (ok)
            {
                out::Print("storage_demo: ok\n");
            }
            Quit(ok ? 0 : kExitFailure);
        }
    }

private:
    bool Setup();
    bool Frame(u32 frame);
    bool Finish();

    u32 entities_ = 20000;
    bool columns_ = false;
    String<HeapAllocator> path_{HeapAllocator::Default()};
    const char* file_ = nullptr;
    io::Path scratch_;
    Rng rng_;
    f32 half_ = 0.0f;
    // In this order: each borrows what is above it.
    storage::ComponentRegistry components_;
    settings::Registry registry_;
    database::SqliteDatabase backend_;
    City original_;
    City loaded_;
    UniquePtr<storage::LocalStorage> local_;
    UniquePtr<storage::Autosaver> autosaver_;
};

bool StorageDemo::OnCommandLine(const os::CommandLine<HeapAllocator>& line)
{
    if (line.ArgCount() != 0)
    {
        out::PrintError("usage: storage_demo [--entities N] [--frames N] [--file PATH] [--columns]\n");
        return false;
    }
    StringView value;
    if (line.TryGetOption("entities", value))
    {
        char text[32];
        FormatTo(text, sizeof(text), "%.*s", static_cast<int>(value.Length()), value.Data());
        entities_ = static_cast<u32>(CStrToLong(text));
    }
    if (line.TryGetOption("file", value))
    {
        path_ = String<HeapAllocator>(HeapAllocator::Default(), value);
    }
    columns_ = line.HasFlag("columns");
    if (entities_ == 0 || entities_ > 2000000)
    {
        entities_ = 20000;
    }
    if (Frames() == 0 || Frames() > 100000)
    {
        SetFrames(60);
    }
    return true;
}

bool StorageDemo::OnStart()
{
    // Without --file the database lives in a scratch directory that is removed afterwards.
    if (path_.Length() == 0)
    {
        io::Path tmp;
        if (io::TempDirectory(&tmp).Failed() || io::CreateTempDirectory(tmp, "re_storage_demo", &scratch_).Failed())
        {
            out::PrintError("storage_demo: no scratch directory\n");
            return false;
        }
        const io::Path path = scratch_ / StringView("city.db");
        path_ = String<HeapAllocator>(HeapAllocator::Default(), path.View());
    }
    file_ = path_.CStr();
    return Setup();
}

bool StorageDemo::Setup()
{
    if (storage::RegisterBuiltinComponents(&components_).Failed())
    {
        return Failed("the components did not register");
    }
    storage::RegisterStorageSettings(&registry_);
    database::RegisterDatabaseSettings(&registry_);
    registry_.Publish(registry_.Find(StringView("storage.path")),
                      settings::Value::FromText(StringView(file_, CStrLength(file_))));
    registry_.Publish(registry_.Find(StringView("storage.layout")),
                      settings::Value::FromEnum(
                          static_cast<u32>(columns_ ? storage::StorageLayout::Columns : storage::StorageLayout::Blob)));
    registry_.Publish(registry_.Find(StringView("storage.autosave_seconds")), settings::Value::FromInt(1));

    // A city whose density is fixed: about one entity per 40 square units; every tenth agent carries a child.
    if (!original_.Setup(&Jobs()))
    {
        return Failed("the schedule did not build");
    }
    storage::KeyGenerator keys = storage::KeyGenerator::Seeded(2024);
    half_ = Sqrt(static_cast<f32>(entities_) * 40.0f) * 0.5f;
    Vector<ecs::Entity> made;
    for (u32 i = 0; i < entities_; ++i)
    {
        const bool block = i % 5 == 0;
        ecs::LocalTransform local;
        local.position = Vec3(rng_.Range(-half_, half_), block ? 4.0f : 0.5f, rng_.Range(-half_, half_));
        spatial::SpatialBounds bounds;
        bounds.local = block ? BoxOf(Vec3(0, 0, 0), Vec3(3, 4, 3)) : BoxOf(Vec3(0, 0, 0), Vec3(0.4f, 0.5f, 0.4f));
        spatial::SpatialMembership membership;
        membership.sets = 3;
        const ecs::Entity e = original_.world.Create(storage::EntityKeyComponent{keys.Next()}, local,
                                                     ecs::WorldTransform{}, bounds, membership);
        if (block)
        {
            original_.world.Add<spatial::SpatialStatic>(e, spatial::SpatialStatic{});
        }
        else
        {
            original_.agents.Push(e);
            if (i % 10 == 1)
            {
                ecs::LocalTransform child_local;
                child_local.position = Vec3(1, 0, 1);
                const ecs::Entity child = original_.world.Create(storage::EntityKeyComponent{keys.Next()}, child_local,
                                                                 ecs::WorldTransform{}, bounds, membership);
                if (ecs::SetParent(original_.world, child, e) != ecs::HierarchyStatus::Ok)
                {
                    return Failed("a parent was refused");
                }
                made.Push(child);
            }
        }
    }
    for (u32 i = 0; i < 3; ++i)
    {
        original_.Step(0.016f);
    }
    if (original_.index.Sync(original_.world).Failed())
    {
        return Failed("the keys did not sync");
    }
    out::Print("storage_demo: %u entities (%u with a parent), a city of %.0f x %.0f units, file %s, layout %s\n",
               static_cast<u32>(original_.index.Size()), static_cast<u32>(made.Size()), static_cast<double>(half_ * 2),
               static_cast<double>(half_ * 2), file_, columns_ ? "columns" : "blob");

    // Save, load into a fresh world, compare.
    storage::Status s = storage::LocalStorage::OpenFromSettings(backend_, registry_, components_, &local_);
    if (s.Failed())
    {
        return Failed(s.Message());
    }
    storage::Report saved;
    s = local_->Worlds().Save(original_.world, original_.index, storage::SaveOptions(), &saved);
    if (s.Failed())
    {
        return Failed(s.Message());
    }
    out::Print("storage_demo: saved %u entities, %llu bytes\n", static_cast<u32>(saved.created),
               static_cast<unsigned long long>(saved.bytes));

    if (!loaded_.Setup(&Jobs()))
    {
        return Failed("the second schedule did not build");
    }
    storage::Report loaded_report;
    s = local_->Worlds().Load(loaded_.world, loaded_.index, storage::LoadOptions(), &loaded_report);
    if (s.Failed())
    {
        return Failed(s.Message());
    }
    for (u32 i = 0; i < 3; ++i)
    {
        loaded_.Step(0.016f);
    }
    if (loaded_.index.Sync(loaded_.world).Failed())
    {
        return Failed("the keys of the loaded world did not sync");
    }
    Vector<byte> image_a, image_b;
    if (!Image(components_, original_, &image_a) || !Image(components_, loaded_, &image_b))
    {
        return Failed("a component did not encode");
    }
    if (!SameBytes(image_a, image_b))
    {
        return Failed("the loaded world differs from the original");
    }
    out::Print("storage_demo: the loaded world equals the original (%u bytes of components)\n",
               static_cast<u32>(image_a.Size()));
    original_.Step(0.0f);  // the same frame on both: the world transforms and the sets are derived again, not stored
    loaded_.Step(0.0f);
    const u32 bad = CompareSpatial(original_, loaded_, half_, 200);
    if (bad != 0)
    {
        out::PrintError("storage_demo: %u of 200 boxes saw different entities\n", bad);
        return Failed("the spatial sets of the loaded world answer differently");
    }
    out::Print("storage_demo: 200 box queries agree between the original, the loaded world and a scan of the boxes\n");
    if (columns_)
    {
        usize mismatches = 1;
        if (local_->Records().VerifyColumns(&mismatches).Failed() || mismatches != 0)
        {
            return Failed("the column tables do not match the records");
        }
    }

    autosaver_ = MakeUnique<storage::Autosaver>(local_->Worlds(), Jobs(), loaded_.world, loaded_.index,
                                                static_cast<f64>(local_->AutosaveSeconds()) * 0.25);
    return true;
}

bool StorageDemo::Frame(u32 frame)
{
    storage::Status s;
    for (usize i = 0; i < loaded_.agents.Size() && i < 400; ++i)
    {
        ecs::LocalTransform* l = loaded_.world.Get<ecs::LocalTransform>(loaded_.agents[i]);
        if (l != nullptr)
        {
            l->position = l->position + Vec3(rng_.Range(-0.1f, 0.1f), 0, rng_.Range(-0.1f, 0.1f));
        }
    }
    loaded_.Step(1.0f / 60.0f);
    s = autosaver_->Update(1.0 / 60.0);
    if (s.Failed())
    {
        return Failed(s.Message());
    }
    if (frame % 15 == 14)
    {
        s = autosaver_
                ->Flush();  // the loop here is faster than a disk; a game would simply collect it on a later frame
        if (s.Failed())
        {
            return Failed(s.Message());
        }
    }
    return true;
}

bool StorageDemo::Finish()
{
    storage::Status s;
    s = autosaver_->SaveNow();
    if (s.Failed())
    {
        return Failed(s.Message());
    }
    s = autosaver_->Flush();
    if (s.Failed())
    {
        return Failed(s.Message());
    }
    out::Print("storage_demo: %u frames, %u autosaves\n", static_cast<u32>(Frames()),
               static_cast<u32>(autosaver_->Completed()));
    if (autosaver_->Completed() < 2)
    {
        return Failed("the autosaver saved too rarely");
    }
    City again;
    if (!again.Setup(&Jobs()))
    {
        return Failed("the third schedule did not build");
    }
    s = local_->Worlds().Load(again.world, again.index, storage::LoadOptions(), nullptr);
    if (s.Failed())
    {
        return Failed(s.Message());
    }
    if (again.index.Sync(again.world).Failed())
    {
        return Failed("the keys of the autosaved world did not sync");
    }
    Vector<byte> image_c, image_d;
    if (!Image(components_, loaded_, &image_c) || !Image(components_, again, &image_d))
    {
        return Failed("a component did not encode");
    }
    if (!SameBytes(image_c, image_d))
    {
        return Failed("the autosaved world differs from the running one");
    }
    out::Print("storage_demo: the autosaved world equals the running one\n");
    return true;
}

}  // namespace

int main(int argc, char** argv)
{
    io::Path scratch;
    i32 result = 0;
    {
        StorageDemo demo;
        result = demo.Main(argc, argv);
        scratch = demo.Scratch();
    }
    if (scratch.View().Length() != 0)
    {
        io::RemoveAll(scratch);
    }
    return result;
}
