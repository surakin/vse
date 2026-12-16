#pragma once

//! Small geometry on the ground plane, shared by the builder and the queries. The navigation surface is queried in the
//! XZ plane (Y is up), so the 2D functions read `x` and `z` and ignore `y`. Everything uses `+ - * / Sqrt`, comparisons
//! and min, max, abs only (the determinism rule of the design), so a result is the same on every machine.

#include "math/vector.h"
#include "navigation/status.h"
#include "types.h"

namespace vse::nav
{

/// Returns whether all three coordinates are finite.
///
/// - Fails: never.
bool IsFinitePoint(const Vec3& p);

/// The signed twice-area of the triangle a, b, c on the XZ plane: positive for a = (0, 0), b = (1, 0), c = (0, 1) in
/// (x, z), that is when c is on the side of the ray from a to b where +Z is. Its sign is the winding the polygon
/// functions below call positive.
///
/// - Fails: never; a non-finite input gives a non-finite result.
f32 TriangleArea2XZ(const Vec3& a, const Vec3& b, const Vec3& c);

/// The dot product of two vectors on the XZ plane.
///
/// - Fails: never.
f32 DotXZ(const Vec3& a, const Vec3& b);

/// The squared distance between two points on the XZ plane.
///
/// - Fails: never.
f32 DistanceSquaredXZ(const Vec3& a, const Vec3& b);

/// Returns twice the signed area of a polygon on the XZ plane (positive when its vertices run in the direction
/// `TriangleArea2XZ` calls positive; the shoelace sum, like the triangle's).
///
/// - Param vertices: the polygon's vertices in order; not null when `count` is above 0.
/// - Param count: the number of vertices; fewer than 3 gives 0.
/// - Returns: twice the area, 0 for a degenerate polygon or a non-finite vertex.
/// - Fails: never.
f32 PolygonArea2XZ(const Vec3* vertices, u32 count);

/// Returns whether a point is inside a polygon on the XZ plane (even-odd rule; the polygon may be concave). A point
/// exactly on an edge may be answered either way: use `PointInConvexPolygonXZ` when the boundary counts.
///
/// - Param point: the point; its Y is ignored.
/// - Param vertices: the vertices in order; not null.
/// - Param count: at least 3, else the answer is false.
/// - Returns: whether the point is inside; false for a non-finite point or vertex.
/// - Fails: never.
bool PointInPolygonXZ(const Vec3& point, const Vec3* vertices, u32 count);

/// Returns whether a point is inside or on the boundary of a convex polygon on the XZ plane, whichever way the
/// polygon winds.
///
/// - Param point: the point; its Y is ignored.
/// - Param vertices: the vertices of a convex polygon in order; not null.
/// - Param count: at least 3, else the answer is false.
/// - Returns: whether the point is inside or on an edge; false for a non-finite point or vertex.
/// - Fails: never.
bool PointInConvexPolygonXZ(const Vec3& point, const Vec3* vertices, u32 count);

/// Finds the closest point on a segment (in 3D).
///
/// - Param point: the point to measure from.
/// - Param a: the segment's start.
/// - Param b: the segment's end; may equal `a`.
/// - Param closest: receives the closest point; not null; untouched on a failure.
/// - Param t: when not null, receives the position along the segment, 0 at `a` and 1 at `b`.
/// - Ownership: the outputs are written during the call; nothing is kept.
/// - Returns: `Ok`, or `InvalidParam` when an input is not finite.
/// - Fails: `InvalidParam` as above.
Status ClosestPointOnSegment(const Vec3& point, const Vec3& a, const Vec3& b, Vec3* closest, f32* t);

/// Finds the closest point on a triangle (in 3D, on its surface including edges and corners).
///
/// - Param point: the point to measure from.
/// - Param a: the first corner.
/// - Param b: the second corner.
/// - Param c: the third corner; the three may be collinear or equal (the closest point on the segment or point they
///   make is returned).
/// - Param closest: receives the closest point; not null; untouched on a failure.
/// - Ownership: the output is written during the call; nothing is kept.
/// - Returns: `Ok`, or `InvalidParam` when an input is not finite.
/// - Fails: `InvalidParam` as above.
Status ClosestPointOnTriangle(const Vec3& point, const Vec3& a, const Vec3& b, const Vec3& c, Vec3* closest);

/// Intersects two segments on the XZ plane.
///
/// - Param a: the first segment's start.
/// - Param b: the first segment's end.
/// - Param c: the second segment's start.
/// - Param d: the second segment's end.
/// - Param s: receives the position along the first segment (0 to 1); may be null.
/// - Param t: receives the position along the second segment (0 to 1); may be null.
/// - Ownership: the outputs are written during the call; nothing is kept.
/// - Returns: whether the segments cross or touch at a single point; parallel, collinear, degenerate and non-finite
///   segments give false.
/// - Fails: never.
bool IntersectSegmentsXZ(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, f32* s, f32* t);

}  // namespace vse::nav
