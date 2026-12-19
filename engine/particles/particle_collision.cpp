#include "particles/particle_collision.h"

#include "lang/scalar.h"
#include "log/assert.h"

namespace vse::particles
{

namespace
{

bool CollisionFinite(const Vec3& v)
{
    return IsFinite(v.x) && IsFinite(v.y) && IsFinite(v.z);
}

f32 CollisionDot(const Vec3& a, const Vec3& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

// Keeps the nearer of two answers.
void CollisionKeep(CollisionHit* best, const CollisionHit& other)
{
    if (other.hit && (!best->hit || other.fraction < best->fraction))
    {
        *best = other;
    }
}

CollisionHit CollisionInside(const Vec3& at, const Vec3& normal)
{
    CollisionHit h;
    h.hit = true;
    h.inside = true;
    h.fraction = 0.0f;
    h.point = at;
    h.normal = normal;
    return h;
}

}  // namespace

Status AnalyticCollision::AddPlane(const Vec3& normal, f32 offset)
{
    const f32 length = Sqrt(CollisionDot(normal, normal));
    if (!CollisionFinite(normal) || !IsFinite(offset) || !(length > 1.0e-6f))
    {
        return Status::InvalidParam;
    }
    if (planes_.Size() >= kMaxSolids)
    {
        return Status::Budget;
    }
    // The offset scales with the normal, so the plane stays where it was written.
    planes_.Push(Plane{Vec3(normal.x / length, normal.y / length, normal.z / length), offset / length});
    return Status::Ok;
}

Status AnalyticCollision::AddSphere(const Vec3& centre, f32 radius)
{
    if (!CollisionFinite(centre) || !IsFinite(radius) || !(radius > 0.0f))
    {
        return Status::InvalidParam;
    }
    if (spheres_.Size() >= kMaxSolids)
    {
        return Status::Budget;
    }
    spheres_.Push(Sphere{centre, radius});
    return Status::Ok;
}

Status AnalyticCollision::AddBox(const Vec3& centre, const Vec3& half_extent)
{
    if (!CollisionFinite(centre) || !CollisionFinite(half_extent) || !(half_extent.x > 0.0f) ||
        !(half_extent.y > 0.0f) || !(half_extent.z > 0.0f))
    {
        return Status::InvalidParam;
    }
    if (boxes_.Size() >= kMaxSolids)
    {
        return Status::Budget;
    }
    boxes_.Push(Box{centre, half_extent});
    return Status::Ok;
}

void AnalyticCollision::GetPlane(u32 i, Vec3* normal, f32* offset) const
{
    ENGINE_ASSERT(i < planes_.Size() && normal != nullptr && offset != nullptr, "GetPlane: bad argument");
    *normal = planes_[i].normal;
    *offset = planes_[i].offset;
}

void AnalyticCollision::GetSphere(u32 i, Vec3* centre, f32* radius) const
{
    ENGINE_ASSERT(i < spheres_.Size() && centre != nullptr && radius != nullptr, "GetSphere: bad argument");
    *centre = spheres_[i].centre;
    *radius = spheres_[i].radius;
}

void AnalyticCollision::GetBox(u32 i, Vec3* centre, Vec3* half_extent) const
{
    ENGINE_ASSERT(i < boxes_.Size() && centre != nullptr && half_extent != nullptr, "GetBox: bad argument");
    *centre = boxes_[i].centre;
    *half_extent = boxes_[i].half;
}

void AnalyticCollision::Raycast(const CollisionSegment& segment, CollisionHit* hit) const
{
    ENGINE_ASSERT(hit != nullptr, "Raycast: null hit");
    *hit = CollisionHit();
    if (!CollisionFinite(segment.from) || !CollisionFinite(segment.to))
    {
        return;
    }
    const Vec3 a = segment.from;
    const Vec3 d(segment.to.x - a.x, segment.to.y - a.y, segment.to.z - a.z);
    for (u32 i = 0; i < planes_.Size(); ++i)
    {
        const Plane& p = planes_[i];
        const f32 da = CollisionDot(p.normal, a) - p.offset;
        const f32 db = da + CollisionDot(p.normal, d);
        CollisionHit h;
        if (da < 0.0f)
        {
            h = CollisionInside(a, p.normal);
        }
        else if (db < 0.0f)
        {
            const f32 f = da / (da - db);
            h.hit = true;
            h.fraction = f;
            h.point = Vec3(a.x + d.x * f, a.y + d.y * f, a.z + d.z * f);
            h.normal = p.normal;
        }
        CollisionKeep(hit, h);
    }
    for (u32 i = 0; i < spheres_.Size(); ++i)
    {
        const Sphere& s = spheres_[i];
        const Vec3 m(a.x - s.centre.x, a.y - s.centre.y, a.z - s.centre.z);
        const f32 c = CollisionDot(m, m) - s.radius * s.radius;
        CollisionHit h;
        if (c < 0.0f)
        {
            const f32 l = Sqrt(CollisionDot(m, m));
            h = CollisionInside(a, l > 1.0e-9f ? Vec3(m.x / l, m.y / l, m.z / l) : Vec3(0.0f, 1.0f, 0.0f));
        }
        else
        {
            const f32 qa = CollisionDot(d, d);
            const f32 b = CollisionDot(m, d);
            if (qa > 0.0f && b < 0.0f)
            {
                const f32 disc = b * b - qa * c;
                if (disc >= 0.0f)
                {
                    const f32 f = (-b - Sqrt(disc)) / qa;
                    if (f >= 0.0f && f <= 1.0f)
                    {
                        h.hit = true;
                        h.fraction = f;
                        h.point = Vec3(a.x + d.x * f, a.y + d.y * f, a.z + d.z * f);
                        h.normal = Vec3((h.point.x - s.centre.x) / s.radius, (h.point.y - s.centre.y) / s.radius,
                                        (h.point.z - s.centre.z) / s.radius);
                    }
                }
            }
        }
        CollisionKeep(hit, h);
    }
    for (u32 i = 0; i < boxes_.Size(); ++i)
    {
        const Box& bx = boxes_[i];
        const f32 lo[3] = {bx.centre.x - bx.half.x, bx.centre.y - bx.half.y, bx.centre.z - bx.half.z};
        const f32 hi[3] = {bx.centre.x + bx.half.x, bx.centre.y + bx.half.y, bx.centre.z + bx.half.z};
        const f32 o[3] = {a.x, a.y, a.z};
        const f32 dir[3] = {d.x, d.y, d.z};
        bool inside = true;
        for (u32 k = 0; k < 3; ++k)
        {
            inside = inside && o[k] > lo[k] && o[k] < hi[k];
        }
        CollisionHit h;
        if (inside)
        {
            // The face the start is nearest to gives the normal.
            f32 best = 3.4e38f;
            Vec3 n(0.0f, 1.0f, 0.0f);
            for (u32 k = 0; k < 3; ++k)
            {
                const f32 dl = o[k] - lo[k];
                const f32 dh = hi[k] - o[k];
                f32 axis[3] = {0.0f, 0.0f, 0.0f};
                if (dl < best)
                {
                    best = dl;
                    axis[k] = -1.0f;
                    n = Vec3(axis[0], axis[1], axis[2]);
                }
                if (dh < best)
                {
                    best = dh;
                    axis[k] = 1.0f;
                    n = Vec3(axis[0], axis[1], axis[2]);
                }
            }
            h = CollisionInside(a, n);
        }
        else
        {
            f32 t_enter = 0.0f;
            f32 t_exit = 1.0f;
            u32 enter_axis = 3;
            f32 enter_sign = 0.0f;
            bool miss = false;
            for (u32 k = 0; k < 3 && !miss; ++k)
            {
                if (dir[k] == 0.0f)
                {
                    miss = o[k] <= lo[k] || o[k] >= hi[k];
                    continue;
                }
                const f32 inv = 1.0f / dir[k];
                f32 t0 = (lo[k] - o[k]) * inv;
                f32 t1 = (hi[k] - o[k]) * inv;
                f32 sign = -1.0f;  // entering through the low face (the normal faces -axis)
                if (t0 > t1)
                {
                    const f32 swap = t0;
                    t0 = t1;
                    t1 = swap;
                    sign = 1.0f;
                }
                if (t0 > t_enter || (enter_axis == 3 && t0 >= t_enter))
                {
                    t_enter = t0;
                    enter_axis = k;
                    enter_sign = sign;
                }
                if (t1 < t_exit)
                {
                    t_exit = t1;
                }
                miss = t_enter > t_exit;
            }
            if (!miss && enter_axis < 3)
            {
                f32 axis[3] = {0.0f, 0.0f, 0.0f};
                axis[enter_axis] = enter_sign;
                h.hit = true;
                h.fraction = t_enter;
                h.point = Vec3(a.x + d.x * t_enter, a.y + d.y * t_enter, a.z + d.z * t_enter);
                h.normal = Vec3(axis[0], axis[1], axis[2]);
            }
        }
        CollisionKeep(hit, h);
    }
}

}  // namespace vse::particles
