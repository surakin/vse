#include "navigation/nav_math.h"

#include "lang/scalar.h"

namespace vse::nav
{

bool IsFinitePoint(const Vec3& p)
{
    return IsFinite(p.x) && IsFinite(p.y) && IsFinite(p.z);
}

f32 TriangleArea2XZ(const Vec3& a, const Vec3& b, const Vec3& c)
{
    return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
}

f32 DotXZ(const Vec3& a, const Vec3& b)
{
    return a.x * b.x + a.z * b.z;
}

f32 DistanceSquaredXZ(const Vec3& a, const Vec3& b)
{
    const f32 dx = a.x - b.x;
    const f32 dz = a.z - b.z;
    return dx * dx + dz * dz;
}

f32 PolygonArea2XZ(const Vec3* vertices, u32 count)
{
    if (count < 3)
    {
        return 0.0f;
    }
    f32 sum = 0.0f;
    for (u32 i = 0, j = count - 1; i < count; j = i++)
    {
        if (!IsFinitePoint(vertices[i]))
        {
            return 0.0f;
        }
        sum += vertices[j].x * vertices[i].z - vertices[i].x * vertices[j].z;
    }
    return sum;
}

bool PointInPolygonXZ(const Vec3& point, const Vec3* vertices, u32 count)
{
    if (count < 3 || !IsFinitePoint(point))
    {
        return false;
    }
    bool inside = false;
    for (u32 i = 0, j = count - 1; i < count; j = i++)
    {
        const Vec3& vi = vertices[i];
        const Vec3& vj = vertices[j];
        if (!IsFinitePoint(vi))
        {
            return false;
        }
        if (((vi.z > point.z) != (vj.z > point.z)) &&
            (point.x < (vj.x - vi.x) * (point.z - vi.z) / (vj.z - vi.z) + vi.x))
        {
            inside = !inside;
        }
    }
    return inside;
}

bool PointInConvexPolygonXZ(const Vec3& point, const Vec3* vertices, u32 count)
{
    if (count < 3 || !IsFinitePoint(point))
    {
        return false;
    }
    bool has_positive = false;
    bool has_negative = false;
    bool any_area = false;
    for (u32 i = 0, j = count - 1; i < count; j = i++)
    {
        if (!IsFinitePoint(vertices[i]))
        {
            return false;
        }
        if (TriangleArea2XZ(vertices[0], vertices[j], vertices[i]) != 0.0f)
        {
            any_area = true;
        }
        const f32 side = TriangleArea2XZ(vertices[j], vertices[i], point);
        if (side > 0.0f)
        {
            has_positive = true;
        }
        else if (side < 0.0f)
        {
            has_negative = true;
        }
    }
    return any_area && !(has_positive && has_negative);  // a polygon without area contains nothing
}

Status ClosestPointOnSegment(const Vec3& point, const Vec3& a, const Vec3& b, Vec3* closest, f32* t)
{
    if (!IsFinitePoint(point) || !IsFinitePoint(a) || !IsFinitePoint(b))
    {
        return Status::InvalidParam;
    }
    const Vec3 ab = b - a;
    const f32 length_squared = ab.Dot(ab);
    f32 along = 0.0f;
    if (length_squared > 0.0f)
    {
        along = (point - a).Dot(ab) / length_squared;
        along = along < 0.0f ? 0.0f : (along > 1.0f ? 1.0f : along);
    }
    *closest = a + ab * along;
    if (t != nullptr)
    {
        *t = along;
    }
    return Status::Ok;
}

Status ClosestPointOnTriangle(const Vec3& point, const Vec3& a, const Vec3& b, const Vec3& c, Vec3* closest)
{
    if (!IsFinitePoint(point) || !IsFinitePoint(a) || !IsFinitePoint(b) || !IsFinitePoint(c))
    {
        return Status::InvalidParam;
    }
    // Ericson, Real-Time Collision Detection, 5.1.5: the Voronoi regions of the corners and edges, then the face.
    const Vec3 ab = b - a;
    const Vec3 ac = c - a;
    const Vec3 ap = point - a;
    const f32 d1 = ab.Dot(ap);
    const f32 d2 = ac.Dot(ap);
    if (d1 <= 0.0f && d2 <= 0.0f)
    {
        *closest = a;
        return Status::Ok;
    }
    const Vec3 bp = point - b;
    const f32 d3 = ab.Dot(bp);
    const f32 d4 = ac.Dot(bp);
    if (d3 >= 0.0f && d4 <= d3)
    {
        *closest = b;
        return Status::Ok;
    }
    const f32 vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f)
    {
        const f32 denominator = d1 - d3;
        *closest = a + ab * (denominator != 0.0f ? d1 / denominator : 0.0f);
        return Status::Ok;
    }
    const Vec3 cp = point - c;
    const f32 d5 = ab.Dot(cp);
    const f32 d6 = ac.Dot(cp);
    if (d6 >= 0.0f && d5 <= d6)
    {
        *closest = c;
        return Status::Ok;
    }
    const f32 vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f)
    {
        const f32 denominator = d2 - d6;
        *closest = a + ac * (denominator != 0.0f ? d2 / denominator : 0.0f);
        return Status::Ok;
    }
    const f32 va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f)
    {
        const f32 denominator = (d4 - d3) + (d5 - d6);
        *closest = b + (c - b) * (denominator != 0.0f ? (d4 - d3) / denominator : 0.0f);
        return Status::Ok;
    }
    const f32 sum = va + vb + vc;
    if (sum == 0.0f)
    {
        // A degenerate triangle (collinear corners): the closest point of its three edges.
        Vec3 best = a;
        f32 best_distance = (point - a).LengthSquared();
        const Vec3 edges[3][2] = {{a, b}, {b, c}, {c, a}};
        for (u32 i = 0; i < 3; ++i)
        {
            Vec3 on_edge;
            ClosestPointOnSegment(point, edges[i][0], edges[i][1], &on_edge, nullptr);
            const f32 distance = (point - on_edge).LengthSquared();
            if (distance < best_distance)
            {
                best_distance = distance;
                best = on_edge;
            }
        }
        *closest = best;
        return Status::Ok;
    }
    const f32 denominator = 1.0f / sum;
    *closest = a + ab * (vb * denominator) + ac * (vc * denominator);
    return Status::Ok;
}

bool IntersectSegmentsXZ(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, f32* s, f32* t)
{
    if (!IsFinitePoint(a) || !IsFinitePoint(b) || !IsFinitePoint(c) || !IsFinitePoint(d))
    {
        return false;
    }
    const f32 rx = b.x - a.x;
    const f32 rz = b.z - a.z;
    const f32 sx = d.x - c.x;
    const f32 sz = d.z - c.z;
    const f32 denominator = rx * sz - rz * sx;
    if (denominator == 0.0f)
    {
        return false;  // parallel, collinear or degenerate
    }
    const f32 qx = c.x - a.x;
    const f32 qz = c.z - a.z;
    const f32 along_first = (qx * sz - qz * sx) / denominator;
    const f32 along_second = (qx * rz - qz * rx) / denominator;
    if (!(along_first >= 0.0f && along_first <= 1.0f && along_second >= 0.0f && along_second <= 1.0f))
    {
        return false;
    }
    if (s != nullptr)
    {
        *s = along_first;
    }
    if (t != nullptr)
    {
        *t = along_second;
    }
    return true;
}

}  // namespace vse::nav
