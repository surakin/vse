#include "navigation_physics/collider_source.h"

#include "algorithm.h"
#include "lang/scalar.h"

namespace vse::nav_physics
{

namespace
{

// The unit circle at 30-degree steps, as literals: no libm, the same on every machine.
constexpr f32 kRound = 0.8660254f;
constexpr f32 kCos[12] = {1.0f, kRound, 0.5f, 0.0f, -0.5f, -kRound, -1.0f, -kRound, -0.5f, 0.0f, 0.5f, kRound};
constexpr f32 kSin[12] = {0.0f, 0.5f, kRound, 1.0f, kRound, 0.5f, 0.0f, -0.5f, -kRound, -1.0f, -kRound, -0.5f};
constexpr u32 kSegments = 12;

// Adds a triangle of a convex shape centred on the origin, turned so that its normal points away from the origin.
void AddOutward(Vector<Vec3>* out, const Vec3& a, const Vec3& b, const Vec3& c)
{
    const Vec3 n = (b - a).Cross(c - a);
    if (n.Dot(a) < 0.0f)
    {
        out->Push(a);
        out->Push(c);
        out->Push(b);
    }
    else
    {
        out->Push(a);
        out->Push(b);
        out->Push(c);
    }
}

// A surface of revolution about Y from a profile of (radius, y) pairs, pole to pole.
void Revolve(const f32 (*profile)[2], u32 rings, Vector<Vec3>* out)
{
    for (u32 i = 0; i + 1 < rings; ++i)
    {
        const f32 r0 = profile[i][0];
        const f32 y0 = profile[i][1];
        const f32 r1 = profile[i + 1][0];
        const f32 y1 = profile[i + 1][1];
        if (r0 == r1 && y0 == y1)
        {
            continue;
        }
        for (u32 k = 0; k < kSegments; ++k)
        {
            const u32 n = (k + 1) % kSegments;
            const Vec3 p00(r0 * kCos[k], y0, r0 * kSin[k]);
            const Vec3 p01(r0 * kCos[n], y0, r0 * kSin[n]);
            const Vec3 p10(r1 * kCos[k], y1, r1 * kSin[k]);
            const Vec3 p11(r1 * kCos[n], y1, r1 * kSin[n]);
            if (r0 != 0.0f)
            {
                AddOutward(out, p00, p10, p01);
            }
            if (r1 != 0.0f)
            {
                AddOutward(out, p01, p10, p11);
            }
        }
    }
}

void SphereTriangles(f32 radius, Vector<Vec3>* out)
{
    const f32 profile[7][2] = {{0.0f, -radius}, {0.5f * radius, -kRound * radius}, {kRound * radius, -0.5f * radius},
                               {radius, 0.0f},  {kRound * radius, 0.5f * radius},  {0.5f * radius, kRound * radius},
                               {0.0f, radius}};
    Revolve(profile, 7, out);
}

void CapsuleTriangles(f32 half_height, f32 radius, Vector<Vec3>* out)
{
    const f32 h = half_height;
    const f32 r = radius;
    const f32 profile[8][2] = {{0.0f, -h - r}, {0.5f * r, -h - kRound * r}, {kRound * r, -h - 0.5f * r}, {r, -h},
                               {r, h},         {kRound * r, h + 0.5f * r},  {0.5f * r, h + kRound * r},  {0.0f, h + r}};
    Revolve(profile, 8, out);
}

void BoxTriangles(const Vec3& e, Vector<Vec3>* out)
{
    Vec3 c[8];
    for (u32 i = 0; i < 8; ++i)
    {
        c[i] = Vec3((i & 1) ? e.x : -e.x, (i & 2) ? e.y : -e.y, (i & 4) ? e.z : -e.z);
    }
    static const u8 faces[6][4] = {{1, 3, 7, 5}, {0, 4, 6, 2}, {2, 6, 7, 3}, {0, 1, 5, 4}, {4, 5, 7, 6}, {0, 2, 3, 1}};
    for (const auto& f : faces)
    {
        AddOutward(out, c[f[0]], c[f[1]], c[f[2]]);
        AddOutward(out, c[f[0]], c[f[2]], c[f[3]]);
    }
}

void HullTriangles(const physics::ConvexHull& hull, Vector<Vec3>* out)
{
    for (u32 f = 0; f < hull.FaceCount(); ++f)
    {
        const physics::HullFace& face = hull.Face(f);
        const Vec3& a = hull.Vertex(hull.FaceVertex(face.first));
        for (u32 i = 1; i + 1 < face.count; ++i)
        {
            const Vec3& b = hull.Vertex(hull.FaceVertex(face.first + i));
            const Vec3& c = hull.Vertex(hull.FaceVertex(face.first + i + 1));
            if ((b - a).Cross(c - a).Dot(face.normal) < 0.0f)
            {
                out->Push(a);
                out->Push(c);
                out->Push(b);
            }
            else
            {
                out->Push(a);
                out->Push(b);
                out->Push(c);
            }
        }
    }
}

void MeshTriangles(const physics::TriangleMesh& mesh, Vector<Vec3>* out)
{
    for (u32 t = 0; t < mesh.TriangleCount(); ++t)
    {
        out->Push(mesh.Vertex(mesh.Index(t, 0)));
        out->Push(mesh.Vertex(mesh.Index(t, 1)));
        out->Push(mesh.Vertex(mesh.Index(t, 2)));
    }
}

Vec3 Place(const Transform& t, const Vec3& v)
{
    return t.position + t.rotation.RotateVector(Vec3(v.x * t.scale.x, v.y * t.scale.y, v.z * t.scale.z));
}

}  // namespace

ColliderListSource::ColliderListSource(const physics::HullLibrary* hulls, const physics::MeshLibrary* meshes)
    : hulls_(hulls), meshes_(meshes)
{
}

nav::Status ColliderListSource::Add(const PlacedCollider& collider)
{
    const physics::Shape& shape = collider.shape;
    if (shape.kind == physics::ShapeKind::Compound || shape.kind == physics::ShapeKind::HeightField)
    {
        return nav::Status::Unsupported;
    }
    const Transform& t = collider.placement;
    if (shape.Validate() != physics::Validation::Ok || collider.area >= nav::kMaxAreas ||
        !nav::IsFinitePoint(t.position) || !nav::IsFinitePoint(t.scale) || !IsFinite(t.rotation.x) ||
        !IsFinite(t.rotation.y) || !IsFinite(t.rotation.z) || !IsFinite(t.rotation.w))
    {
        return nav::Status::InvalidParam;
    }
    if (shape.kind == physics::ShapeKind::Hull && (hulls_ == nullptr || hulls_->Find(shape.hull) == nullptr))
    {
        return nav::Status::InvalidParam;
    }
    if (shape.kind == physics::ShapeKind::Mesh && (meshes_ == nullptr || meshes_->Find(shape.mesh) == nullptr))
    {
        return nav::Status::InvalidParam;
    }
    colliders_.Push(collider);
    return nav::Status::Ok;
}

nav::Status ColliderListSource::GetBounds(Aabb* out) const
{
    if (colliders_.Size() == 0)
    {
        return nav::Status::NotFound;
    }
    nav::TriangleSet all(nav::kMaxTriangleLimit);
    const Aabb everything = Aabb::FromMinMax(
        Vec3(-nav::kMaxWorldCoordinate, -nav::kMaxWorldCoordinate, -nav::kMaxWorldCoordinate),
        Vec3(nav::kMaxWorldCoordinate, nav::kMaxWorldCoordinate, nav::kMaxWorldCoordinate));
    const nav::Status s = Emit(everything, 0, &all);
    if (s != nav::Status::Ok)
    {
        return s;
    }
    if (all.Count() == 0)
    {
        return nav::Status::NotFound;
    }
    Aabb box = Aabb::Empty();
    for (u32 i = 0; i < all.Count(); ++i)
    {
        const nav::SourceTriangle& t = all.At(i);
        for (const Vec3* p : {&t.a, &t.b, &t.c})
        {
            box.min = Vec3(Min(box.min.x, p->x), Min(box.min.y, p->y), Min(box.min.z, p->z));
            box.max = Vec3(Max(box.max.x, p->x), Max(box.max.y, p->y), Max(box.max.z, p->z));
        }
    }
    *out = box;
    return nav::Status::Ok;
}

nav::Status ColliderListSource::Emit(const Aabb& bound, u32 source, nav::TriangleSet* out) const
{
    u32 index = 0;
    Vector<Vec3> local;
    for (const PlacedCollider& collider : colliders_)
    {
        local.Clear();
        const physics::Shape& shape = collider.shape;
        switch (shape.kind)
        {
        case physics::ShapeKind::Sphere: SphereTriangles(shape.radius, &local); break;
        case physics::ShapeKind::Box: BoxTriangles(shape.half_extents, &local); break;
        case physics::ShapeKind::Capsule: CapsuleTriangles(shape.half_height, shape.radius, &local); break;
        case physics::ShapeKind::Hull:
        {
            const physics::ConvexHull* hull = hulls_ != nullptr ? hulls_->Find(shape.hull) : nullptr;
            if (hull == nullptr)
            {
                return nav::Status::InvalidParam;
            }
            HullTriangles(*hull, &local);
            break;
        }
        case physics::ShapeKind::Mesh:
        {
            const physics::TriangleMesh* mesh = meshes_ != nullptr ? meshes_->Find(shape.mesh) : nullptr;
            if (mesh == nullptr)
            {
                return nav::Status::InvalidParam;
            }
            MeshTriangles(*mesh, &local);
            break;
        }
        default: return nav::Status::Unsupported;
        }
        const Vec3& sc = collider.placement.scale;
        const bool mirrored = sc.x * sc.y * sc.z < 0.0f;
        for (usize k = 0; k + 2 < local.Size(); k += 3, ++index)
        {
            const Vec3 a = Place(collider.placement, local[k]);
            Vec3 b = Place(collider.placement, local[k + 1]);
            Vec3 c = Place(collider.placement, local[k + 2]);
            if (mirrored)
            {
                const Vec3 swap = b;  // a mirrored placement turns the faces inside out: turn the winding back
                b = c;
                c = swap;
            }
            const bool finite = nav::IsFinitePoint(a) && nav::IsFinitePoint(b) && nav::IsFinitePoint(c);
            if (finite)
            {
                const f32 lo_x = Min(a.x, Min(b.x, c.x));
                const f32 hi_x = Max(a.x, Max(b.x, c.x));
                const f32 lo_y = Min(a.y, Min(b.y, c.y));
                const f32 hi_y = Max(a.y, Max(b.y, c.y));
                const f32 lo_z = Min(a.z, Min(b.z, c.z));
                const f32 hi_z = Max(a.z, Max(b.z, c.z));
                if (hi_x < bound.min.x || lo_x > bound.max.x || hi_y < bound.min.y || lo_y > bound.max.y ||
                    hi_z < bound.min.z || lo_z > bound.max.z)
                {
                    continue;
                }
            }
            const nav::Status s = out->Add(a, b, c, collider.area, source, index);
            if (s != nav::Status::Ok)
            {
                return s;
            }
        }
    }
    return nav::Status::Ok;
}

}  // namespace vse::nav_physics
