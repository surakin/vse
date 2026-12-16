// Physics colliders as navigation geometry (Phase 30 Day 543): each shape's triangles, their winding, and refusal of
// what cannot be read.
#include <catch2/catch_test_macros.hpp>

#include "lang/limits.h"
#include "lang/scalar.h"
#include "navigation_physics/collider_source.h"

using namespace vse;
using namespace vse::nav_physics;

namespace
{

Aabb Everything()
{
    return Aabb::FromMinMax(Vec3(-1.0e5f, -1.0e5f, -1.0e5f), Vec3(1.0e5f, 1.0e5f, 1.0e5f));
}

PlacedCollider Placed(const physics::Shape& shape, const Vec3& at)
{
    PlacedCollider c;
    c.shape = shape;
    c.placement.position = at;
    return c;
}

// The volume a closed triangle surface holds, by the divergence theorem; positive when the faces point out.
f32 Volume(const nav::TriangleSet& set, const Vec3& centre)
{
    f32 sum = 0.0f;
    for (u32 i = 0; i < set.Count(); ++i)
    {
        const nav::SourceTriangle& t = set.At(i);
        sum += (t.a - centre).Dot((t.b - centre).Cross(t.c - centre)) / 6.0f;
    }
    return sum;
}

}  // namespace

TEST_CASE("ColliderListSource: a box is twelve outward triangles that hold its volume", "[nav][colliders]")
{
    ColliderListSource source(nullptr, nullptr);
    REQUIRE(source.Add(Placed(physics::Shape::MakeBox(Vec3(1, 2, 3)), Vec3(10, 0, 0))) == nav::Status::Ok);
    nav::TriangleSet set;
    REQUIRE(source.Emit(Everything(), 4, &set) == nav::Status::Ok);
    CHECK(set.Count() == 12);
    CHECK(set.At(0).source == 4);
    CHECK(Abs(Volume(set, Vec3(10, 0, 0)) - 2.0f * 4.0f * 6.0f) < 1.0e-3f);
    Aabb box;
    REQUIRE(source.GetBounds(&box) == nav::Status::Ok);
    CHECK(box.min.x == 9.0f);
    CHECK(box.max.y == 2.0f);
}

TEST_CASE("ColliderListSource: a sphere and a capsule are closed outward surfaces of fixed triangles",
          "[nav][colliders]")
{
    ColliderListSource source(nullptr, nullptr);
    REQUIRE(source.Add(Placed(physics::Shape::MakeSphere(2.0f), Vec3(0, 0, 0))) == nav::Status::Ok);
    nav::TriangleSet sphere;
    REQUIRE(source.Emit(Everything(), 0, &sphere) == nav::Status::Ok);
    CHECK(sphere.Count() == 12 * 2 * 4 + 12 * 2);  // four middle bands of quads and two caps of fans: 96 + 24 triangles
    const f32 ball = 4.0f / 3.0f * 3.14159265f * 8.0f;
    CHECK(Volume(sphere, Vec3(0, 0, 0)) > 0.8f * ball);  // a 12-gon sphere holds most of the ball
    CHECK(Volume(sphere, Vec3(0, 0, 0)) < ball);
    ColliderListSource capsule_source(nullptr, nullptr);
    REQUIRE(capsule_source.Add(Placed(physics::Shape::MakeCapsule(1.5f, 0.5f), Vec3(0, 0, 0))) == nav::Status::Ok);
    nav::TriangleSet capsule;
    REQUIRE(capsule_source.Emit(Everything(), 0, &capsule) == nav::Status::Ok);
    CHECK(capsule.Count() > 0);
    CHECK(Volume(capsule, Vec3(0, 0, 0)) > 0.0f);
    Aabb box;
    REQUIRE(capsule_source.GetBounds(&box) == nav::Status::Ok);
    CHECK(Abs(box.max.y - 2.0f) < 1.0e-5f);  // half height plus the radius
    // The same shape twice gives the same triangles bit for bit (constants, no libm).
    nav::TriangleSet again;
    REQUIRE(capsule_source.Emit(Everything(), 0, &again) == nav::Status::Ok);
    REQUIRE(again.Count() == capsule.Count());
    for (u32 i = 0; i < capsule.Count(); ++i)
    {
        CHECK(again.At(i).a.x == capsule.At(i).a.x);
        CHECK(again.At(i).c.z == capsule.At(i).c.z);
    }
}

TEST_CASE("ColliderListSource: a placement rotates and moves the shape, and a bound picks triangles",
          "[nav][colliders]")
{
    ColliderListSource source(nullptr, nullptr);
    PlacedCollider c = Placed(physics::Shape::MakeBox(Vec3(1, 1, 1)), Vec3(0, 0, 0));
    c.placement.rotation = Quaternion::FromAxisAngle(Vec3(0, 1, 0), 0.7853981634f);
    c.area = nav::kAreaWater;
    REQUIRE(source.Add(c) == nav::Status::Ok);
    REQUIRE(source.Add(Placed(physics::Shape::MakeBox(Vec3(1, 1, 1)), Vec3(50, 0, 0))) == nav::Status::Ok);
    nav::TriangleSet set;
    REQUIRE(source.Emit(Everything(), 0, &set) == nav::Status::Ok);
    REQUIRE(set.Count() == 24);
    CHECK(set.At(0).area == nav::kAreaWater);
    CHECK(set.At(12).area == nav::kAreaGround);
    CHECK(set.At(12).index == 12);
    Aabb box;
    REQUIRE(source.GetBounds(&box) == nav::Status::Ok);
    CHECK(box.max.x > 50.9f);
    CHECK(box.min.x < -1.3f);  // the turned box reaches out to 1.414
    nav::TriangleSet near;
    REQUIRE(source.Emit(Aabb::FromMinMax(Vec3(48, -2, -2), Vec3(52, 2, 2)), 0, &near) == nav::Status::Ok);
    CHECK(near.Count() == 12);
}

TEST_CASE("ColliderListSource: a hull and a mesh come from their libraries", "[nav][colliders]")
{
    // A unit tetrahedron-free choice: the cube as a hull and two triangles as a mesh.
    const Vec3 corners[8] = {Vec3(-1, -1, -1), Vec3(1, -1, -1), Vec3(1, 1, -1), Vec3(-1, 1, -1),
                             Vec3(-1, -1, 1),  Vec3(1, -1, 1),  Vec3(1, 1, 1),  Vec3(-1, 1, 1)};
    const u16 face_indices[24] = {0, 3, 2, 1, 4, 5, 6, 7, 0, 1, 5, 4, 3, 7, 6, 2, 0, 4, 7, 3, 1, 2, 6, 5};
    const Vec3 normals[6] = {Vec3(0, 0, -1), Vec3(0, 0, 1),  Vec3(0, -1, 0),
                             Vec3(0, 1, 0),  Vec3(-1, 0, 0), Vec3(1, 0, 0)};
    const f32 offsets[6] = {1, 1, 1, 1, 1, 1};
    const u32 face_first[6] = {0, 4, 8, 12, 16, 20};
    const u32 face_count[6] = {4, 4, 4, 4, 4, 4};
    physics::ConvexHullSpec spec;
    spec.vertices = Span<const Vec3>(corners, 8);
    spec.normals = Span<const Vec3>(normals, 6);
    spec.offsets = Span<const f32>(offsets, 6);
    spec.face_first = Span<const u32>(face_first, 6);
    spec.face_count = Span<const u32>(face_count, 6);
    spec.indices = Span<const u16>(face_indices, 24);
    spec.volume = 8.0f;
    physics::Validation result = physics::Validation::Ok;
    const physics::ConvexHullConstPtr hull = physics::ConvexHull::Create(spec, &result);
    REQUIRE(result == physics::Validation::Ok);
    physics::HullLibrary hulls;
    const u32 hull_id = hulls.Add(hull);
    const Vec3 quad[4] = {Vec3(0, 0, 0), Vec3(0, 0, 4), Vec3(4, 0, 4), Vec3(4, 0, 0)};
    const u32 tris[6] = {0, 1, 2, 0, 2, 3};
    physics::TriangleMeshSpec mspec;
    mspec.positions = Span<const Vec3>(quad, 4);
    mspec.indices = Span<const u32>(tris, 6);
    const physics::TriangleMeshConstPtr mesh = physics::TriangleMesh::Create(mspec, &result);
    REQUIRE(result == physics::Validation::Ok);
    physics::MeshLibrary meshes;
    const u32 mesh_id = meshes.Add(mesh);
    ColliderListSource source(&hulls, &meshes);
    REQUIRE(source.Add(Placed(physics::Shape::MakeHull(hull_id, Vec3(1, 1, 1)), Vec3(0, 0, 0))) == nav::Status::Ok);
    REQUIRE(source.Add(Placed(physics::Shape::MakeMesh(mesh_id, Vec3(2, 0.5f, 2)), Vec3(20, 0, 0))) == nav::Status::Ok);
    nav::TriangleSet set;
    REQUIRE(source.Emit(Everything(), 0, &set) == nav::Status::Ok);
    CHECK(set.Count() == 12 + 2);
    nav::TriangleSet hull_only;
    REQUIRE(source.Emit(Aabb::FromMinMax(Vec3(-3, -3, -3), Vec3(3, 3, 3)), 0, &hull_only) == nav::Status::Ok);
    CHECK(Abs(Volume(hull_only, Vec3(0, 0, 0)) - 8.0f) < 1.0e-3f);
    // The mesh keeps its triangles' own winding: they face up.
    CHECK((set.At(12).b - set.At(12).a).Cross(set.At(12).c - set.At(12).a).y > 0.0f);
}

TEST_CASE("ColliderListSource: what cannot be read is refused", "[nav][colliders]")
{
    physics::HullLibrary hulls;
    physics::MeshLibrary meshes;
    ColliderListSource source(&hulls, &meshes);
    CHECK(source.Add(Placed(physics::Shape::MakeCompound(1, Vec3(1, 1, 1)), Vec3(0, 0, 0))) ==
          nav::Status::Unsupported);
    CHECK(source.Add(Placed(physics::Shape::MakeHeightField(1, Vec3(1, 1, 1)), Vec3(0, 0, 0))) ==
          nav::Status::Unsupported);
    CHECK(source.Add(Placed(physics::Shape::MakeHull(1, Vec3(1, 1, 1)), Vec3(0, 0, 0))) ==
          nav::Status::InvalidParam);  // none in the library
    CHECK(source.Add(Placed(physics::Shape::MakeMesh(9, Vec3(1, 1, 1)), Vec3(0, 0, 0))) == nav::Status::InvalidParam);
    CHECK(source.Add(Placed(physics::Shape::MakeSphere(-1.0f), Vec3(0, 0, 0))) == nav::Status::InvalidParam);
    CHECK(source.Add(Placed(physics::Shape::MakeBox(Vec3(1, 1, 1)), Vec3(Limits<f32>::QuietNaN(), 0, 0))) ==
          nav::Status::InvalidParam);
    PlacedCollider bad_area = Placed(physics::Shape::MakeSphere(1.0f), Vec3(0, 0, 0));
    bad_area.area = 64;
    CHECK(source.Add(bad_area) == nav::Status::InvalidParam);
    ColliderListSource without(nullptr, nullptr);
    CHECK(without.Add(Placed(physics::Shape::MakeHull(1, Vec3(1, 1, 1)), Vec3(0, 0, 0))) == nav::Status::InvalidParam);
    CHECK(source.Count() == 0);
    Aabb box;
    CHECK(source.GetBounds(&box) == nav::Status::NotFound);
}

TEST_CASE("ColliderListSource: a mirrored placement keeps the faces outward", "[nav][colliders]")
{
    ColliderListSource source(nullptr, nullptr);
    PlacedCollider c = Placed(physics::Shape::MakeBox(Vec3(1, 1, 1)), Vec3(0, 0, 0));
    c.placement.scale = Vec3(-1, 1, 1);
    REQUIRE(source.Add(c) == nav::Status::Ok);
    nav::TriangleSet set;
    REQUIRE(source.Emit(Everything(), 0, &set) == nav::Status::Ok);
    CHECK(Volume(set, Vec3(0, 0, 0)) > 7.9f);
}
