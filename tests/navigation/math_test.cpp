// The ground-plane geometry of the navigation module (Phase 30 Day 542): hand-computed tables, degenerate input and a
// brute-force comparison for the closest point on a triangle.
#include <catch2/catch_test_macros.hpp>

#include "lang/limits.h"
#include "lang/scalar.h"
#include "navigation/nav_math.h"

using namespace vse;
using namespace vse::nav;

namespace
{

const f32 kNaN = Limits<f32>::QuietNaN();
const f32 kInf = Limits<f32>::Infinity();

}  // namespace

TEST_CASE("Math: the triangle area sign and the polygon area", "[nav][math]")
{
    const Vec3 a(0, 0, 0);
    const Vec3 b(1, 0, 0);
    const Vec3 c(0, 0, 1);
    CHECK(TriangleArea2XZ(a, b, c) == 1.0f);
    CHECK(TriangleArea2XZ(a, c, b) == -1.0f);
    CHECK(TriangleArea2XZ(a, b, Vec3(2, 5, 0)) == 0.0f);  // collinear on the plane, any height
    const Vec3 square[4] = {Vec3(0, 0, 0), Vec3(2, 0, 0), Vec3(2, 0, 2), Vec3(0, 0, 2)};
    CHECK(PolygonArea2XZ(square, 4) == 8.0f);  // twice the area, as for the triangle
    const Vec3 reversed[4] = {square[3], square[2], square[1], square[0]};
    CHECK(PolygonArea2XZ(reversed, 4) == -8.0f);
    CHECK(PolygonArea2XZ(square, 2) == 0.0f);
    CHECK(PolygonArea2XZ(square, 0) == 0.0f);
    const Vec3 bad[3] = {Vec3(0, 0, 0), Vec3(kNaN, 0, 0), Vec3(0, 0, 1)};
    CHECK(PolygonArea2XZ(bad, 3) == 0.0f);
    CHECK(DotXZ(Vec3(1, 9, 2), Vec3(3, 7, 4)) == 11.0f);
    CHECK(DistanceSquaredXZ(Vec3(0, 5, 0), Vec3(3, -5, 4)) == 25.0f);
}

TEST_CASE("Math: point in polygon, concave and convex, edges and bad input", "[nav][math]")
{
    // An L shape (concave): the notch at x in (1, 2), z in (1, 2).
    const Vec3 l[6] = {Vec3(0, 0, 0), Vec3(2, 0, 0), Vec3(2, 0, 1), Vec3(1, 0, 1), Vec3(1, 0, 2), Vec3(0, 0, 2)};
    CHECK(PointInPolygonXZ(Vec3(0.5f, 0, 0.5f), l, 6));
    CHECK(PointInPolygonXZ(Vec3(1.5f, 0, 0.5f), l, 6));
    CHECK(PointInPolygonXZ(Vec3(0.5f, 0, 1.5f), l, 6));
    CHECK(!PointInPolygonXZ(Vec3(1.5f, 0, 1.5f), l, 6));  // in the notch
    CHECK(!PointInPolygonXZ(Vec3(-0.1f, 0, 0.5f), l, 6));
    CHECK(!PointInPolygonXZ(Vec3(3, 0, 3), l, 6));
    CHECK(PointInPolygonXZ(Vec3(0.5f, 100.0f, 0.5f), l, 6));  // Y is ignored
    CHECK(!PointInPolygonXZ(Vec3(0.5f, 0, 0.5f), l, 2));
    CHECK(!PointInPolygonXZ(Vec3(kNaN, 0, 0.5f), l, 6));
    const Vec3 hole[6] = {l[0], l[1], Vec3(kInf, 0, 1), l[3], l[4], l[5]};
    CHECK(!PointInPolygonXZ(Vec3(0.5f, 0, 0.5f), hole, 6));
    // A convex polygon, both windings, the boundary included.
    const Vec3 tri[3] = {Vec3(0, 0, 0), Vec3(4, 0, 0), Vec3(0, 0, 4)};
    const Vec3 tri_reversed[3] = {tri[2], tri[1], tri[0]};
    for (const Vec3* t : {tri, tri_reversed})
    {
        CHECK(PointInConvexPolygonXZ(Vec3(1, 0, 1), t, 3));
        CHECK(PointInConvexPolygonXZ(Vec3(2, 0, 2), t, 3));  // on the long edge
        CHECK(PointInConvexPolygonXZ(Vec3(0, 0, 0), t, 3));  // on a corner
        CHECK(PointInConvexPolygonXZ(Vec3(2, 0, 0), t, 3));  // on an edge
        CHECK(!PointInConvexPolygonXZ(Vec3(3, 0, 3), t, 3));
        CHECK(!PointInConvexPolygonXZ(Vec3(-1, 0, 1), t, 3));
        CHECK(!PointInConvexPolygonXZ(Vec3(1, 0, kNaN), t, 3));
    }
    CHECK(!PointInConvexPolygonXZ(Vec3(1, 0, 1), tri, 2));
    // A polygon without area contains nothing, wherever the point is.
    const Vec3 same[3] = {Vec3(5, 0, 5), Vec3(5, 0, 5), Vec3(5, 0, 5)};
    CHECK(!PointInConvexPolygonXZ(Vec3(100, 0, 100), same, 3));
    CHECK(!PointInConvexPolygonXZ(Vec3(5, 0, 5), same, 3));
    const Vec3 line[3] = {Vec3(0, 0, 0), Vec3(1, 0, 0), Vec3(2, 0, 0)};
    CHECK(!PointInConvexPolygonXZ(Vec3(1, 0, 0), line, 3));
}

TEST_CASE("Math: the closest point on a segment, including a degenerate one", "[nav][math]")
{
    const Vec3 a(0, 0, 0);
    const Vec3 b(10, 0, 0);
    Vec3 p;
    f32 t = -1.0f;
    REQUIRE(ClosestPointOnSegment(Vec3(4, 3, 0), a, b, &p, &t) == Status::Ok);
    CHECK(p.x == 4.0f);
    CHECK(p.y == 0.0f);
    CHECK(t == 0.4f);
    REQUIRE(ClosestPointOnSegment(Vec3(-5, 3, 0), a, b, &p, &t) == Status::Ok);
    CHECK(p.x == 0.0f);
    CHECK(t == 0.0f);
    REQUIRE(ClosestPointOnSegment(Vec3(50, 0, 7), a, b, &p, nullptr) == Status::Ok);
    CHECK(p.x == 10.0f);
    REQUIRE(ClosestPointOnSegment(Vec3(5, 5, 5), a, a, &p, &t) == Status::Ok);  // zero length
    CHECK(p.x == 0.0f);
    CHECK(t == 0.0f);
    const Vec3 untouched(7, 7, 7);
    p = untouched;
    CHECK(ClosestPointOnSegment(Vec3(kNaN, 0, 0), a, b, &p, &t) == Status::InvalidParam);
    CHECK(ClosestPointOnSegment(Vec3(0, 0, 0), a, Vec3(kInf, 0, 0), &p, &t) == Status::InvalidParam);
    CHECK(p.x == 7.0f);  // a failure leaves the output alone
}

TEST_CASE("Math: the closest point on a triangle in every region", "[nav][math]")
{
    const Vec3 a(0, 0, 0);
    const Vec3 b(4, 0, 0);
    const Vec3 c(0, 0, 4);
    struct Case
    {
        Vec3 point;
        Vec3 expect;
    };
    const Case cases[] = {
        {Vec3(1, 3, 1), Vec3(1, 0, 1)},   // above the face
        {Vec3(1, -2, 1), Vec3(1, 0, 1)},  // below the face
        {Vec3(-1, 0, -1), a},             // the corner a's region
        {Vec3(6, 0, -1), b},              // the corner b's region
        {Vec3(-1, 0, 6), c},              // the corner c's region
        {Vec3(2, 0, -2), Vec3(2, 0, 0)},  // the edge ab
        {Vec3(-2, 0, 2), Vec3(0, 0, 2)},  // the edge ac
        {Vec3(4, 0, 4), Vec3(2, 0, 2)},   // the edge bc
        {Vec3(2, 0, 2), Vec3(2, 0, 2)},   // on the edge bc
        {Vec3(0, 0, 0), a},               // on a corner
    };
    for (const Case& k : cases)
    {
        Vec3 p;
        REQUIRE(ClosestPointOnTriangle(k.point, a, b, c, &p) == Status::Ok);
        CHECK(p.x == k.expect.x);
        CHECK(p.y == k.expect.y);
        CHECK(p.z == k.expect.z);
    }
    // A tilted triangle: the closest point has the triangle's height.
    Vec3 p;
    REQUIRE(ClosestPointOnTriangle(Vec3(1, 9, 1), Vec3(0, 0, 0), Vec3(4, 4, 0), Vec3(0, 0, 4), &p) == Status::Ok);
    CHECK(p.y > 0.0f);
}

TEST_CASE("Math: a triangle of collinear or equal corners gives the closest point of what it is", "[nav][math]")
{
    Vec3 p;
    REQUIRE(ClosestPointOnTriangle(Vec3(5, 3, 1), Vec3(0, 0, 0), Vec3(4, 0, 0), Vec3(8, 0, 0), &p) == Status::Ok);
    CHECK(p.x == 5.0f);
    CHECK(p.y == 0.0f);
    CHECK(p.z == 0.0f);
    REQUIRE(ClosestPointOnTriangle(Vec3(9, 0, 0), Vec3(0, 0, 0), Vec3(4, 0, 0), Vec3(8, 0, 0), &p) == Status::Ok);
    CHECK(p.x == 8.0f);
    REQUIRE(ClosestPointOnTriangle(Vec3(2, 2, 2), Vec3(1, 1, 1), Vec3(1, 1, 1), Vec3(1, 1, 1), &p) == Status::Ok);
    CHECK(p.x == 1.0f);
    CHECK(p.y == 1.0f);
    CHECK(p.z == 1.0f);
    p = Vec3(7, 7, 7);
    CHECK(ClosestPointOnTriangle(Vec3(0, 0, 0), Vec3(0, 0, 0), Vec3(kNaN, 0, 0), Vec3(0, 0, 1), &p) ==
          Status::InvalidParam);
    CHECK(p.x == 7.0f);
}

TEST_CASE("Math: the closest point on a triangle agrees with sampling the triangle", "[nav][math]")
{
    // A fixed pseudo-random sequence (the test's own generator: the result must not depend on a library's).
    u32 state = 12345;
    auto next = [&state]() -> f32
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<f32>((state >> 8) & 0xFFFF) / 65535.0f * 20.0f - 10.0f;
    };
    for (u32 i = 0; i < 400; ++i)
    {
        const Vec3 a(next(), next(), next());
        const Vec3 b(next(), next(), next());
        const Vec3 c(next(), next(), next());
        const Vec3 q(next(), next(), next());
        Vec3 closest;
        REQUIRE(ClosestPointOnTriangle(q, a, b, c, &closest) == Status::Ok);
        const f32 found = (q - closest).LengthSquared();
        // No point of a 24 by 24 sampling of the triangle is closer than the answer (beyond rounding).
        f32 best = Limits<f32>::Max();
        for (u32 u = 0; u <= 24; ++u)
        {
            for (u32 v = 0; u + v <= 24; ++v)
            {
                const f32 fu = static_cast<f32>(u) / 24.0f;
                const f32 fv = static_cast<f32>(v) / 24.0f;
                const Vec3 s = a + (b - a) * fu + (c - a) * fv;
                const f32 d = (q - s).LengthSquared();
                if (d < best)
                {
                    best = d;
                }
            }
        }
        CHECK(found <= best + 1.0e-3f);
    }
}

TEST_CASE("Math: segment intersection on the ground plane", "[nav][math]")
{
    f32 s = -1.0f;
    f32 t = -1.0f;
    CHECK(IntersectSegmentsXZ(Vec3(0, 0, 0), Vec3(4, 0, 4), Vec3(0, 0, 4), Vec3(4, 0, 0), &s, &t));
    CHECK(s == 0.5f);
    CHECK(t == 0.5f);
    CHECK(IntersectSegmentsXZ(Vec3(0, 0, 0), Vec3(4, 9, 0), Vec3(1, 0, -1), Vec3(1, 0, 1), &s, &t));  // Y ignored
    CHECK(s == 0.25f);
    CHECK(t == 0.5f);
    CHECK(IntersectSegmentsXZ(Vec3(0, 0, 0), Vec3(4, 0, 0), Vec3(4, 0, 0), Vec3(4, 0, 3), nullptr,
                              nullptr));                                                               // they touch
    CHECK(!IntersectSegmentsXZ(Vec3(0, 0, 0), Vec3(1, 0, 0), Vec3(2, 0, -1), Vec3(2, 0, 1), &s, &t));  // short of it
    CHECK(!IntersectSegmentsXZ(Vec3(0, 0, 0), Vec3(4, 0, 0), Vec3(0, 0, 1), Vec3(4, 0, 1), &s, &t));   // parallel
    CHECK(!IntersectSegmentsXZ(Vec3(0, 0, 0), Vec3(4, 0, 0), Vec3(1, 0, 0), Vec3(3, 0, 0), &s, &t));   // collinear
    CHECK(!IntersectSegmentsXZ(Vec3(1, 0, 1), Vec3(1, 0, 1), Vec3(0, 0, 0), Vec3(2, 0, 2), &s, &t));   // a point
    CHECK(!IntersectSegmentsXZ(Vec3(0, 0, 0), Vec3(kNaN, 0, 4), Vec3(0, 0, 4), Vec3(4, 0, 0), &s, &t));
}
