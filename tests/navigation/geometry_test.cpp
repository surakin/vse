// The geometry sources of navigation (Phase 30 Day 543): cleaning, meshes, a terrain read in place, instances and the
// ordered list; with hostile input.
#include <catch2/catch_test_macros.hpp>

#include "algorithm.h"
#include "asset/blob.h"
#include "asset/height_map.h"
#include "containers/shared_bytes.h"
#include "containers/shared_ptr.h"
#include "lang/limits.h"
#include "lang/scalar.h"
#include "navigation/nav_geometry.h"
#include "renderer/instance_set.h"
#include "renderer/mesh.h"

using namespace vse;
using namespace vse::nav;

namespace
{

const f32 kBadNumber = Limits<f32>::QuietNaN();

Aabb Everything()
{
    return Aabb::FromMinMax(Vec3(-1.0e5f, -1.0e5f, -1.0e5f), Vec3(1.0e5f, 1.0e5f, 1.0e5f));
}

Vec3 Normal(const SourceTriangle& t)
{
    return (t.b - t.a).Cross(t.c - t.a);
}

renderer::MeshDataConstPtr GroundPlane(f32 size, u32 segments)
{
    renderer::MeshDataPtr mesh = MakeShared<renderer::MeshData>();
    REQUIRE(renderer::MakePlaneMesh(size, size, segments, segments, mesh.Get()) == nullptr);
    return mesh;
}

asset::HeightMapView Terrain(u32 w, u32 h, u16 (*f)(u32, u32), f32 cell_size)
{
    Vector<byte> samples;
    samples.Resize(static_cast<usize>(w) * h * 2);
    for (u32 z = 0; z < h; ++z)
    {
        for (u32 x = 0; x < w; ++x)
        {
            const u16 v = f(x, z);
            samples[(static_cast<usize>(z) * w + x) * 2] = static_cast<byte>(v & 0xFF);
            samples[(static_cast<usize>(z) * w + x) * 2 + 1] = static_cast<byte>(v >> 8);
        }
    }
    asset::HeightMapHeader header;
    header.width = w;
    header.height = h;
    header.range_min = 0.0f;
    header.range_max = 65535.0f;  // one metre a sample value
    header.cell_size = cell_size;
    asset::TypeRegistry types;
    Vector<byte> blob;
    REQUIRE(asset::BuildHeightMapBlob(types, asset::ResourceId::FromValue(7), header,
                                      ByteSpan(samples.Data(), samples.Size()), &blob)
                .Ok());
    asset::HeightMapView view;
    REQUIRE(view.Open(CopyShared(blob), types).Ok());
    return view;
}

u16 Ramp(u32 x, u32)
{
    return static_cast<u16>(x * 2);
}

u16 Bump(u32 x, u32 z)
{
    return static_cast<u16>((x * 7 + z * 3) % 5);
}

}  // namespace

TEST_CASE("TriangleSet: finite triangles are kept, bad ones are dropped and counted", "[nav][geometry]")
{
    TriangleSet set;
    CHECK(set.Add(Vec3(0, 0, 0), Vec3(0, 0, 1), Vec3(1, 0, 0), kAreaGround, 0, 0) == Status::Ok);
    CHECK(set.Count() == 1);
    CHECK(set.Add(Vec3(kBadNumber, 0, 0), Vec3(0, 0, 1), Vec3(1, 0, 0), kAreaGround, 0, 1) == Status::Ok);
    CHECK(set.Add(Vec3(0, 0, 0), Vec3(0, 0, 1), Vec3(Limits<f32>::Infinity(), 0, 0), kAreaGround, 0, 2) == Status::Ok);
    CHECK(set.Add(Vec3(1, 1, 1), Vec3(1, 1, 1), Vec3(2, 2, 2), kAreaGround, 0, 3) == Status::Ok);  // a point and a line
    CHECK(set.Add(Vec3(0, 0, 0), Vec3(1, 0, 0), Vec3(2, 0, 0), kAreaGround, 0, 4) == Status::Ok);  // collinear
    CHECK(set.Count() == 1);
    CHECK(set.Stats().dropped_non_finite == 2);
    CHECK(set.Stats().dropped_degenerate == 2);
    set.Clear();
    CHECK(set.Count() == 0);
    CHECK(set.Stats().dropped_non_finite == 0);
}

TEST_CASE("TriangleSet: a coordinate beyond the world, a bad area and a full set are refused", "[nav][geometry]")
{
    TriangleSet set(2);
    CHECK(set.Limit() == 2);
    CHECK(set.Add(Vec3(0, 0, 0), Vec3(0, 0, 1), Vec3(1, 0, 0), kAreaGround, 0, 0) == Status::Ok);
    CHECK(set.Add(Vec3(2e6f, 0, 0), Vec3(0, 0, 1), Vec3(1, 0, 0), kAreaGround, 0, 1) == Status::InvalidParam);
    CHECK(set.Add(Vec3(0, 0, 0), Vec3(0, 0, 1), Vec3(1, 0, 0), 64, 0, 1) == Status::InvalidParam);
    CHECK(set.Add(Vec3(0, 0, 0), Vec3(0, 0, 2), Vec3(2, 0, 0), kAreaWater, 1, 0) == Status::Ok);
    CHECK(set.Add(Vec3(0, 0, 0), Vec3(0, 0, 3), Vec3(3, 0, 0), kAreaGround, 0, 2) == Status::Budget);
    CHECK(set.Count() == 2);
    CHECK(set.At(1).area == kAreaWater);
    CHECK(set.At(1).source == 1);
    // The limit is clamped, and zero means one.
    CHECK(TriangleSet(0).Limit() == 1);
    CHECK(TriangleSet(0xFFFFFFFFu).Limit() == kMaxTriangleLimit);
    // A billion triangles are claimed by a limit but the set is not allocated for them.
    TriangleSet huge(1000000000u);
    CHECK(huge.Count() == 0);
}

TEST_CASE("MeshSource: a plane at a placement faces up, turns with the rotation and scales", "[nav][geometry]")
{
    const renderer::MeshDataConstPtr plane = GroundPlane(8.0f, 4);
    TriangleSet set;
    MeshSource flat(plane, Transform::Identity());
    REQUIRE(flat.Emit(Everything(), 3, &set) == Status::Ok);
    CHECK(set.Count() == 32);  // 4 by 4 cells, two triangles each
    for (u32 i = 0; i < set.Count(); ++i)
    {
        CHECK(Normal(set.At(i)).y > 0.0f);
        CHECK(set.At(i).source == 3);
        CHECK(set.At(i).index == i);
    }
    Aabb box;
    REQUIRE(flat.GetBounds(&box) == Status::Ok);
    CHECK(box.min.x == -4.0f);
    CHECK(box.max.z == 4.0f);
    // Turned a quarter about X, the plane stands (its normal is along the Z axis now) and the scale stretches it.
    Transform stood;
    stood.position = Vec3(10, 0, 0);
    stood.rotation = Quaternion::FromAxisAngle(Vec3(1, 0, 0), 1.57079633f);
    stood.scale = Vec3(2, 1, 3);
    MeshSource standing(plane, stood, kAreaRoad);
    TriangleSet second;
    REQUIRE(standing.Emit(Everything(), 0, &second) == Status::Ok);
    CHECK(second.Count() == 32);
    for (u32 i = 0; i < second.Count(); ++i)
    {
        const Vec3 n = Normal(second.At(i));
        CHECK(Abs(n.y) < 1.0e-3f * n.Length());
        CHECK(second.At(i).area == kAreaRoad);
    }
    REQUIRE(standing.GetBounds(&box) == Status::Ok);
    CHECK(box.max.x - box.min.x > 15.9f);   // 8 m scaled by 2
    CHECK(Abs(box.min.y + 12.0f) < 0.01f);  // 8 m scaled by 3 and turned to stand: 24 m tall, centred on y = 0
}

TEST_CASE("MeshSource: only the triangles that touch the bound are emitted", "[nav][geometry]")
{
    const renderer::MeshDataConstPtr plane = GroundPlane(8.0f, 4);  // cells of 2 m from -4 to 4
    MeshSource source(plane, Transform::Identity());
    TriangleSet set;
    const Aabb corner = Aabb::FromMinMax(Vec3(-3.9f, -1, -3.9f), Vec3(-3.1f, 1, -3.1f));  // inside the first cell
    REQUIRE(source.Emit(corner, 0, &set) == Status::Ok);
    CHECK(set.Count() == 2);
    TriangleSet none;
    REQUIRE(source.Emit(Aabb::FromMinMax(Vec3(50, 0, 50), Vec3(60, 1, 60)), 0, &none) == Status::Ok);
    CHECK(none.Count() == 0);
    TriangleSet below;
    REQUIRE(source.Emit(Aabb::FromMinMax(Vec3(-4, 5, -4), Vec3(4, 6, 4)), 0, &below) == Status::Ok);
    CHECK(below.Count() == 0);  // the plane is not within that height
}

TEST_CASE("MeshSource: a cube has outward faces", "[nav][geometry]")
{
    renderer::MeshDataPtr cube = MakeShared<renderer::MeshData>();
    REQUIRE(renderer::MakeCubeMesh(2.0f, cube.Get()) == nullptr);
    MeshSource source(cube, Transform::Identity());
    TriangleSet set;
    REQUIRE(source.Emit(Everything(), 0, &set) == Status::Ok);
    CHECK(set.Count() == 12);
    for (u32 i = 0; i < set.Count(); ++i)
    {
        CHECK(Normal(set.At(i)).Dot(set.At(i).a) > 0.0f);
    }
}

TEST_CASE("MeshSource: a placement that is not finite or a null mesh is refused", "[nav][geometry]")
{
    const renderer::MeshDataConstPtr plane = GroundPlane(2.0f, 1);
    Transform bad;
    bad.scale = Vec3(kBadNumber, 1, 1);
    TriangleSet set;
    Aabb box;
    CHECK(MeshSource(plane, bad).Emit(Everything(), 0, &set) == Status::InvalidParam);
    CHECK(MeshSource(plane, bad).GetBounds(&box) == Status::InvalidParam);
    CHECK(MeshSource(renderer::MeshDataConstPtr(), Transform::Identity()).Emit(Everything(), 0, &set) ==
          Status::InvalidParam);
    const renderer::MeshDataConstPtr empty = MakeShared<renderer::MeshData>();
    CHECK(MeshSource(empty, Transform::Identity()).Emit(Everything(), 0, &set) == Status::InvalidParam);
    // A placement that throws vertices beyond the world is refused, with nothing half-added past the first.
    Transform far;
    far.position = Vec3(5.0e6f, 0, 0);
    TriangleSet far_set;
    const Aabb whole = Aabb::FromMinMax(Vec3(-1.0e7f, -1.0e7f, -1.0e7f), Vec3(1.0e7f, 1.0e7f, 1.0e7f));
    CHECK(MeshSource(plane, far).Emit(whole, 0, &far_set) == Status::InvalidParam);
    CHECK(far_set.Count() == 0);
    // A strip is not read.
    renderer::MeshDataPtr strip = MakeShared<renderer::MeshData>();
    REQUIRE(renderer::MakePlaneStripMesh(2.0f, 2.0f, 2, 2, strip.Get()) == nullptr);
    CHECK(MeshSource(strip, Transform::Identity()).Emit(Everything(), 0, &set) == Status::Unsupported);
}

TEST_CASE("HeightMapSource: two triangles per cell, facing up, on the map's own surface", "[nav][geometry]")
{
    const asset::HeightMapView map = Terrain(5, 5, &Bump, 2.0f);
    HeightMapSource source(&map, Vec3(100, 10, -50));
    TriangleSet set;
    REQUIRE(source.Emit(Everything(), 0, &set) == Status::Ok);
    CHECK(set.Count() == 32);  // 4 by 4 cells
    for (u32 i = 0; i < set.Count(); ++i)
    {
        CHECK(Normal(set.At(i)).y > 0.0f);
        CHECK(set.At(i).index == i);
    }
    // Every triangle of the terrain lies on the surface the renderer and the collider use: at the centre of each
    // triangle the plane's height equals `HeightAt`.
    for (u32 i = 0; i < set.Count(); ++i)
    {
        const SourceTriangle& t = set.At(i);
        const Vec3 centre = (t.a + t.b + t.c) * (1.0f / 3.0f);
        const f32 expect = 10.0f + map.HeightAt(centre.x - 100.0f, centre.z + 50.0f);
        CHECK(Abs(centre.y - expect) < 1.0e-3f);
    }
    Aabb box;
    REQUIRE(source.GetBounds(&box) == Status::Ok);
    CHECK(box.min.x == 100.0f);
    CHECK(box.max.x == 108.0f);
    CHECK(box.min.z == -50.0f);
}

TEST_CASE("HeightMapSource: a bound picks only the cells it touches", "[nav][geometry]")
{
    const asset::HeightMapView map = Terrain(9, 9, &Ramp, 1.0f);
    HeightMapSource source(&map, Vec3(0, 0, 0));
    TriangleSet one;
    // Inside the cell (3, 4): its two triangles, numbered 2 * (4 * 8 + 3) and the next.
    REQUIRE(source.Emit(Aabb::FromMinMax(Vec3(3.2f, -1000, 4.2f), Vec3(3.4f, 1000, 4.4f)), 0, &one) == Status::Ok);
    REQUIRE(one.Count() == 2);
    CHECK(one.At(0).index == 2 * (4 * 8 + 3));
    CHECK(one.At(1).index == 2 * (4 * 8 + 3) + 1);
    TriangleSet outside;
    REQUIRE(source.Emit(Aabb::FromMinMax(Vec3(20, -1000, 20), Vec3(30, 1000, 30)), 0, &outside) == Status::Ok);
    CHECK(outside.Count() == 0);
    TriangleSet before;
    REQUIRE(source.Emit(Aabb::FromMinMax(Vec3(-30, -1000, -30), Vec3(-20, 1000, -20)), 0, &before) == Status::Ok);
    CHECK(before.Count() == 0);
    // A bound that is not finite touches nothing and does not hurt.
    TriangleSet odd;
    REQUIRE(source.Emit(Aabb::FromMinMax(Vec3(kBadNumber, 0, 0), Vec3(1, 1, 1)), 0, &odd) == Status::Ok);
    CHECK(odd.Count() == 0);
    // The cells are emitted in order of their index.
    TriangleSet all;
    REQUIRE(source.Emit(Everything(), 0, &all) == Status::Ok);
    for (u32 i = 1; i < all.Count(); ++i)
    {
        CHECK(all.At(i).index > all.At(i - 1).index);
    }
}

TEST_CASE("HeightMapSource: an empty view is refused", "[nav][geometry]")
{
    const asset::HeightMapView empty;
    HeightMapSource source(&empty, Vec3(0, 0, 0));
    TriangleSet set;
    Aabb box;
    CHECK(source.Emit(Everything(), 0, &set) == Status::InvalidParam);
    CHECK(source.GetBounds(&box) == Status::InvalidParam);
    CHECK(HeightMapSource(nullptr, Vec3(0, 0, 0)).Emit(Everything(), 0, &set) == Status::InvalidParam);
}

TEST_CASE("InstanceSetSource: each instance places a copy of the mesh, with its rotation and scale", "[nav][geometry]")
{
    renderer::MeshDataPtr cube = MakeShared<renderer::MeshData>();
    REQUIRE(renderer::MakeCubeMesh(1.0f, cube.Get()) == nullptr);
    renderer::InstanceSetDesc desc;
    const renderer::InstanceSetPtr set = renderer::InstanceSet::Create(desc);
    REQUIRE(set.Get() != nullptr);
    renderer::InstanceId id;
    renderer::InstanceTransform t;
    t.position = Vec3d(0, 0, 0);
    REQUIRE(set->Add(t, nullptr, &id) == renderer::InstanceStatus::Ok);
    t.position = Vec3d(10, 0, 0);
    t.scale = Vec3(2, 2, 2);
    REQUIRE(set->Add(t, nullptr, &id) == renderer::InstanceStatus::Ok);
    t.position = Vec3d(0, 0, 20);
    t.rotation = Quaternion::FromAxisAngle(Vec3(0, 1, 0), 0.7f);
    REQUIRE(set->Add(t, nullptr, &id) == renderer::InstanceStatus::Ok);
    InstanceSetSource source(set, cube);
    TriangleSet all;
    REQUIRE(source.Emit(Everything(), 0, &all) == Status::Ok);
    CHECK(all.Count() == 36);  // three cubes of twelve triangles
    for (u32 i = 0; i < all.Count(); ++i)
    {
        CHECK(all.At(i).index == i);
    }
    // The scaled cube is 2 m on a side where the first is 1 m.
    f32 lo = 1.0e9f;
    f32 hi = -1.0e9f;
    for (u32 i = 12; i < 24; ++i)
    {
        lo = Min(lo, all.At(i).a.x);
        hi = Max(hi, all.At(i).a.x);
    }
    CHECK(Abs((hi - lo) - 2.0f) < 1.0e-4f);
    // A bound around the second cube alone gives its twelve, numbered as they are in the whole.
    TriangleSet near;
    REQUIRE(source.Emit(Aabb::FromMinMax(Vec3(8, -5, -5), Vec3(12, 5, 5)), 0, &near) == Status::Ok);
    REQUIRE(near.Count() == 12);
    CHECK(near.At(0).index == 12);
    Aabb box;
    REQUIRE(source.GetBounds(&box) == Status::Ok);
    CHECK(box.max.z > 20.0f);
    // An empty set is refused for bounds.
    const renderer::InstanceSetPtr none = renderer::InstanceSet::Create(desc);
    CHECK(InstanceSetSource(none, cube).GetBounds(&box) == Status::NotFound);
}

TEST_CASE("GeometryList: sources keep their place, the bounds merge and failures stop the emission", "[nav][geometry]")
{
    const renderer::MeshDataConstPtr plane = GroundPlane(4.0f, 1);
    const asset::HeightMapView map = Terrain(3, 3, &Ramp, 1.0f);
    MeshSource a(plane, Transform::Identity());
    HeightMapSource b(&map, Vec3(10, 0, 10));
    GeometryList list;
    Aabb box;
    CHECK(list.GetBounds(&box) == Status::NotFound);
    CHECK(list.Add(nullptr) == Status::InvalidParam);
    REQUIRE(list.Add(&a) == Status::Ok);
    REQUIRE(list.Add(&b) == Status::Ok);
    CHECK(list.Count() == 2);
    REQUIRE(list.GetBounds(&box) == Status::Ok);
    CHECK(box.min.x == -2.0f);
    CHECK(box.max.x == 12.0f);
    TriangleSet set;
    REQUIRE(list.Emit(Everything(), &set) == Status::Ok);
    REQUIRE(set.Count() == 2 + 8);
    CHECK(set.At(0).source == 0);
    CHECK(set.At(2).source == 1);
    // A set that is too small stops at the first source that cannot add.
    TriangleSet small(3);
    CHECK(list.Emit(Everything(), &small) == Status::Budget);
    CHECK(small.Count() == 3);
}

TEST_CASE("MeshSource: a mirrored placement keeps the faces up", "[nav][geometry]")
{
    const renderer::MeshDataConstPtr plane = GroundPlane(4.0f, 1);
    Transform mirror;
    mirror.scale = Vec3(-1, 1, 1);
    TriangleSet set;
    REQUIRE(MeshSource(plane, mirror).Emit(Everything(), 0, &set) == Status::Ok);
    REQUIRE(set.Count() == 2);
    CHECK(Normal(set.At(0)).y > 0.0f);
    CHECK(Normal(set.At(1)).y > 0.0f);
}

TEST_CASE("InstanceSetSource: a far chunk keeps its offset exact and the list skips an empty source", "[nav][geometry]")
{
    renderer::MeshDataPtr cube = MakeShared<renderer::MeshData>();
    REQUIRE(renderer::MakeCubeMesh(1.0f, cube.Get()) == nullptr);
    const renderer::InstanceSetPtr set = renderer::InstanceSet::Create(renderer::InstanceSetDesc());
    renderer::InstanceId id;
    renderer::InstanceTransform t;
    t.position = Vec3d(800000.25, 0, 0);
    REQUIRE(set->Add(t, nullptr, &id) == renderer::InstanceStatus::Ok);
    InstanceSetSource source(set, cube);
    Aabb box;
    REQUIRE(source.GetBounds(&box) == Status::Ok);
    CHECK(box.min.x == 799999.75f);
    CHECK(box.max.x == 800000.75f);
    const renderer::InstanceSetPtr none = renderer::InstanceSet::Create(renderer::InstanceSetDesc());
    InstanceSetSource empty(none, cube);
    GeometryList list;
    REQUIRE(list.Add(&empty) == Status::Ok);
    CHECK(list.GetBounds(&box) == Status::NotFound);
    REQUIRE(list.Add(&source) == Status::Ok);
    CHECK(list.GetBounds(&box) == Status::Ok);
}
