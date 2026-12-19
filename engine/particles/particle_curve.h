#pragma once

//! Curves and gradients over a particle's normalised age.
//!
//! The age is 0 at birth and 1 at death; a curve gives a size, a speed multiplier or an alpha, a gradient a colour.
//! Piecewise linear, a few points, evaluated with `+ - * /` only.

#include "particles/particle_types.h"
#include "types.h"

namespace vse::particles
{

/// A linear colour with an alpha; the components may exceed 1 (HDR).
///
/// - Thread-safety: thread-compatible plain value.
struct ParticleColour
{
    f32 r = 1.0f;  ///< Red.
    f32 g = 1.0f;  ///< Green.
    f32 b = 1.0f;  ///< Blue.
    f32 a = 1.0f;  ///< Alpha (coverage).
};

/// One point of a curve: a normalised age and the value there.
///
/// - Thread-safety: thread-compatible plain value.
struct CurvePoint
{
    f32 t = 0.0f;      ///< The normalised age, 0 to 1; points are in increasing order of it.
    f32 value = 1.0f;  ///< The value at `t`.
};

/// A piecewise-linear function of the normalised age.
///
/// Before the first point and after the last it holds their values. A curve with no point is the constant 1, so a
/// description that sets none leaves the particle unchanged.
///
/// - Thread-safety: thread-compatible; `Evaluate` and `Validate` are const and may run on many threads at once.
struct Curve
{
    CurvePoint points[kMaxCurvePoints];  ///< The points, the first `count` of them.
    u32 count = 0;                       ///< How many points are set.

    /// A curve that is `value` everywhere.
    ///
    /// - Fails: never.
    static Curve Constant(f32 value);
    /// A curve that runs in a straight line from `from` at age 0 to `to` at age 1.
    ///
    /// - Fails: never.
    static Curve Linear(f32 from, f32 to);

    /// Appends a point.
    ///
    /// - Param t: the normalised age; must be greater than the last point's.
    /// - Param value: the value there.
    /// - Returns: `Ok`, `InvalidParam` for a value that is not finite, an age out of order or range or a damaged
    ///   `count`, or `Budget` when the curve has `kMaxCurvePoints` points. Nothing is changed on a failure.
    /// - Fails: as returned.
    Status Add(f32 t, f32 value);

    /// Checks the curve: at most `kMaxCurvePoints` points, finite values within `kMaxMetres`, ages in `[0, 1]` and
    /// strictly increasing.
    ///
    /// - Returns: `Ok` or `InvalidParam`.
    /// - Fails: as returned; never aborts.
    Status Validate() const;

    /// The value at a normalised age.
    ///
    /// - Param t: the age; clamped to `[0, 1]`, and a NaN counts as 0.
    /// - Returns: the interpolated value; 1 for a curve with no points.
    /// - Fails: never.
    f32 Evaluate(f32 t) const;
};

/// One stop of a gradient: a normalised age and the colour there.
///
/// - Thread-safety: thread-compatible plain value.
struct GradientStop
{
    f32 t = 0.0f;           ///< The normalised age, 0 to 1.
    ParticleColour colour;  ///< The colour at `t`.
};

/// A piecewise-linear colour over the normalised age. A gradient with no stop is white.
///
/// - Thread-safety: thread-compatible; `Evaluate` and `Validate` are const.
struct Gradient
{
    GradientStop stops[kMaxGradientStops];  ///< The stops, the first `count` of them.
    u32 count = 0;                          ///< How many stops are set.

    /// Appends a stop.
    ///
    /// - Param t: the normalised age; must be greater than the last stop's.
    /// - Param colour: the colour there.
    /// - Returns: `Ok`, `InvalidParam` (not finite, negative, out of order or range, or a damaged `count`) or `Budget`
    ///   at `kMaxGradientStops`.
    /// - Fails: as returned.
    Status Add(f32 t, ParticleColour colour);

    /// Checks the gradient as `Curve::Validate` does a curve; every colour component is finite and not negative (a
    /// factor on the start colour, which is not negative either).
    ///
    /// - Returns: `Ok` or `InvalidParam`.
    /// - Fails: as returned; never aborts.
    Status Validate() const;

    /// The colour at a normalised age.
    ///
    /// - Param t: clamped to `[0, 1]`; a NaN counts as 0.
    /// - Returns: the interpolated colour; white for a gradient with no stops.
    /// - Fails: never.
    ParticleColour Evaluate(f32 t) const;
};

}  // namespace vse::particles
