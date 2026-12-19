#pragma once

//! Where a new particle appears and which way it goes: the emitter's shapes, sampled from the random streams with
//! `+ - * /` and `Sqrt` only.
//!
//! There is no trigonometry in the sampling: an angle goes through a table of the sine over a quarter turn with linear
//! interpolation, so the same bits come out on every machine and in the shader.

#include "containers/vector.h"
#include "math/vector.h"
#include "particles/emitter_desc.h"
#include "types.h"

namespace vse::particles
{

/// The sine and cosine of a fraction of a full turn, from a table of 128 steps per quarter turn with linear
/// interpolation (an error below 2e-5).
///
/// - Param turn: the angle as a fraction of a turn; any value; whole turns are dropped (a negative angle
///   goes round the other way), and a NaN or a value beyond a million turns counts as 0.
/// - Param sine: receives the sine; not null.
/// - Param cosine: receives the cosine; not null.
/// - Ownership: borrowed for the call.
/// - Aborts: a pointer is null.
/// - Fails: never.
void SinCosTurn(f32 turn, f32* sine, f32* cosine);

/// The triangles of a mesh's surface as a table the emitter samples by area: a triangle is picked by a random number
/// through the cumulative area (a binary search) and a point is picked in it.
///
/// - Thread-safety: thread-compatible; `Sample` is const and may run on many threads at once.
/// - Ownership: owns copies of the positions and the indices; movable, not copyable.
class SurfaceSampler
{
public:
    /// The most triangles one surface may have.
    static constexpr u32 kMaxTriangles = 1u << 20;

    /// Builds the table.
    ///
    /// - Param positions: `x, y, z` of every vertex, consecutive; the count a multiple of 3.
    /// - Param indices: three vertex numbers per triangle.
    /// - Param out: the sampler to fill; not null; replaced.
    /// - Returns: `Ok`; `InvalidParam` for a position that is not finite, an index out of range, a count that is not a
    ///   multiple of three, no triangle or no area; `Budget` above `kMaxTriangles` triangles or when the memory is not
    ///   there. `out` is empty on a failure.
    /// - Ownership: the data is copied; nothing is borrowed after the call.
    /// - Aborts: `out` is null.
    /// - Fails: as returned.
    static Status Build(const f32* positions, u32 position_count, const u32* indices, u32 index_count,
                        SurfaceSampler* out);

    /// Returns whether the table has no triangle.
    ///
    /// - Fails: never.
    bool Empty() const { return cumulative_.Size() == 0; }

    /// Returns the number of triangles.
    ///
    /// - Fails: never.
    u32 TriangleCount() const { return static_cast<u32>(cumulative_.Size()); }

    /// Picks a point on the surface.
    ///
    /// - Param pick: in `[0, 1)`; chooses the triangle, in proportion to its area.
    /// - Param u: in `[0, 1)`; the first coordinate in the triangle.
    /// - Param v: in `[0, 1)`; the second.
    /// - Param position: receives the point; not null.
    /// - Param normal: receives the unit normal of the triangle (the +y axis for a triangle with no area); not null.
    /// - Ownership: the outputs are borrowed for the call.
    /// - Aborts: a pointer is null, or the table is empty.
    /// - Fails: never.
    void Sample(f32 pick, f32 u, f32 v, Vec3* position, Vec3* normal) const;

private:
    Vector<f32> positions_;   ///< The vertices, three numbers each.
    Vector<u32> indices_;     ///< The triangles, three vertex numbers each.
    Vector<f32> cumulative_;  ///< The share of the surface up to and including each triangle; the last is 1.
};

/// A sampled birth: where, and the direction the speed is along.
///
/// - Thread-safety: thread-compatible plain data.
struct ShapeSample
{
    Vec3 position = Vec3(0.0f, 0.0f, 0.0f);   ///< Relative to the emitter.
    Vec3 direction = Vec3(0.0f, 1.0f, 0.0f);  ///< A unit vector.
};

/// Samples the emitter's shape and the spread for one particle.
///
/// The numbers come from `Random` keyed by the seed and the index, so the sample is a pure function of them.
///
/// - Param desc: the description, valid.
/// - Param index: the particle's spawn index.
/// - Param surface: the mesh surface for `ShapeKind::Surface`, or null (a surface emitter without one emits from the
///   origin along +y).
/// - Returns: the position and the direction.
/// - Fails: never.
ShapeSample SampleShape(const EmitterDesc& desc, u32 index, const SurfaceSampler* surface);

}  // namespace vse::particles
