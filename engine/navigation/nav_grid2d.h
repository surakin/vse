#pragma once

// Exact integer tests on points of the ground plane, shared by the stages that cut outlines into polygons. Any type
// with integer members `x` and `z` is a point. Orientation: `Left` is true for a turn that makes `Area2` negative, the
// way the contours of the navigation builder wind.

#include "types.h"

namespace vse::nav::grid2d
{

/// Returns twice the signed area of the triangle a, b, c on the ground plane.
///
/// - Param a: the first corner.
/// - Param b: the second corner.
/// - Param c: the third corner.
/// - Returns: the area, exact for coordinates within 2^20.
/// - Fails: never.
template <typename P> i64 Area2(const P& a, const P& b, const P& c)
{
    return static_cast<i64>(b.x - a.x) * (c.z - a.z) - static_cast<i64>(c.x - a.x) * (b.z - a.z);
}

/// Returns whether c is strictly left of the line from a to b.
///
/// - Param a: the line's start.
/// - Param b: the line's end.
/// - Param c: the point.
/// - Returns: true for a strictly negative `Area2`.
/// - Fails: never.
template <typename P> bool Left(const P& a, const P& b, const P& c)
{
    return Area2(a, b, c) < 0;
}

/// Returns whether c is left of or on the line from a to b.
///
/// - Param a: the line's start.
/// - Param b: the line's end.
/// - Param c: the point.
/// - Returns: true for a non-positive `Area2`.
/// - Fails: never.
template <typename P> bool LeftOn(const P& a, const P& b, const P& c)
{
    return Area2(a, b, c) <= 0;
}

/// Returns whether three points lie on one line.
///
/// - Param a: the first point.
/// - Param b: the second point.
/// - Param c: the third point.
/// - Returns: true for a zero `Area2`.
/// - Fails: never.
template <typename P> bool Collinear(const P& a, const P& b, const P& c)
{
    return Area2(a, b, c) == 0;
}

/// Returns whether c lies on the segment from a to b (ends included).
///
/// - Param a: the segment's start.
/// - Param b: the segment's end.
/// - Param c: the point.
/// - Returns: true when collinear and within the segment's extent.
/// - Fails: never.
template <typename P> bool Between(const P& a, const P& b, const P& c)
{
    if (!Collinear(a, b, c))
    {
        return false;
    }
    if (a.x != b.x)
    {
        return (a.x <= c.x && c.x <= b.x) || (a.x >= c.x && c.x >= b.x);
    }
    return (a.z <= c.z && c.z <= b.z) || (a.z >= c.z && c.z >= b.z);
}

/// Returns whether segments ab and cd cross at a point inside both (not at an end, not collinear).
///
/// - Param a: the first segment's start.
/// - Param b: the first segment's end.
/// - Param c: the second segment's start.
/// - Param d: the second segment's end.
/// - Returns: true for a proper crossing.
/// - Fails: never.
template <typename P> bool IntersectProp(const P& a, const P& b, const P& c, const P& d)
{
    if (Collinear(a, b, c) || Collinear(a, b, d) || Collinear(c, d, a) || Collinear(c, d, b))
    {
        return false;
    }
    return (Left(a, b, c) != Left(a, b, d)) && (Left(c, d, a) != Left(c, d, b));
}

/// Returns whether segments ab and cd share any point.
///
/// - Param a: the first segment's start.
/// - Param b: the first segment's end.
/// - Param c: the second segment's start.
/// - Param d: the second segment's end.
/// - Returns: true for a crossing or a touch.
/// - Fails: never.
template <typename P> bool Intersect(const P& a, const P& b, const P& c, const P& d)
{
    return IntersectProp(a, b, c, d) || Between(a, b, c) || Between(a, b, d) || Between(c, d, a) || Between(c, d, b);
}

/// Returns whether two points are at the same place on the ground plane.
///
/// - Param a: the first point.
/// - Param b: the second point.
/// - Returns: true when `x` and `z` are equal.
/// - Fails: never.
template <typename P> bool SamePoint(const P& a, const P& b)
{
    return a.x == b.x && a.z == b.z;
}

}  // namespace vse::nav::grid2d
