#include "particles/particle_curve.h"

#include "lang/scalar.h"

namespace vse::particles
{

namespace
{

bool FiniteWithin(f32 v, f32 limit)
{
    return IsFinite(v) && v >= -limit && v <= limit;
}

bool ColourWithin(const ParticleColour& c)
{
    return FiniteWithin(c.r, kMaxMetres) && c.r >= 0.0f && FiniteWithin(c.g, kMaxMetres) && c.g >= 0.0f &&
           FiniteWithin(c.b, kMaxMetres) && c.b >= 0.0f && FiniteWithin(c.a, kMaxMetres) && c.a >= 0.0f;
}

f32 Clamp01(f32 t)
{
    if (IsNaN(t) || t < 0.0f)
    {
        return 0.0f;
    }
    return t > 1.0f ? 1.0f : t;
}

}  // namespace

Curve Curve::Constant(f32 value)
{
    Curve c;
    c.points[0] = CurvePoint{0.0f, value};
    c.count = 1;
    return c;
}

Curve Curve::Linear(f32 from, f32 to)
{
    Curve c;
    c.points[0] = CurvePoint{0.0f, from};
    c.points[1] = CurvePoint{1.0f, to};
    c.count = 2;
    return c;
}

Status Curve::Add(f32 t, f32 value)
{
    if (count > kMaxCurvePoints)
    {
        return Status::InvalidParam;  // a damaged count: never read the table through it
    }
    if (count == kMaxCurvePoints)
    {
        return Status::Budget;
    }
    if (!IsFinite(t) || t < 0.0f || t > 1.0f || !FiniteWithin(value, kMaxMetres) ||
        (count > 0 && !(t > points[count - 1].t)))
    {
        return Status::InvalidParam;
    }
    points[count] = CurvePoint{t, value};
    ++count;
    return Status::Ok;
}

Status Curve::Validate() const
{
    if (count > kMaxCurvePoints)
    {
        return Status::InvalidParam;
    }
    for (u32 i = 0; i < count; ++i)
    {
        const CurvePoint& p = points[i];
        if (!IsFinite(p.t) || p.t < 0.0f || p.t > 1.0f || !FiniteWithin(p.value, kMaxMetres) ||
            (i > 0 && !(p.t > points[i - 1].t)))
        {
            return Status::InvalidParam;
        }
    }
    return Status::Ok;
}

f32 Curve::Evaluate(f32 t) const
{
    if (count == 0)
    {
        return 1.0f;
    }
    const u32 n = count > kMaxCurvePoints ? kMaxCurvePoints : count;
    t = Clamp01(t);
    if (t <= points[0].t)
    {
        return points[0].value;
    }
    for (u32 i = 1; i < n; ++i)
    {
        if (t <= points[i].t)
        {
            const CurvePoint& a = points[i - 1];
            const CurvePoint& b = points[i];
            const f32 u = (t - a.t) / (b.t - a.t);
            return a.value + (b.value - a.value) * u;
        }
    }
    return points[n - 1].value;
}

Status Gradient::Add(f32 t, ParticleColour colour)
{
    if (count > kMaxGradientStops)
    {
        return Status::InvalidParam;  // a damaged count: never read the table through it
    }
    if (count == kMaxGradientStops)
    {
        return Status::Budget;
    }
    if (!IsFinite(t) || t < 0.0f || t > 1.0f || !ColourWithin(colour) || (count > 0 && !(t > stops[count - 1].t)))
    {
        return Status::InvalidParam;
    }
    stops[count] = GradientStop{t, colour};
    ++count;
    return Status::Ok;
}

Status Gradient::Validate() const
{
    if (count > kMaxGradientStops)
    {
        return Status::InvalidParam;
    }
    for (u32 i = 0; i < count; ++i)
    {
        const GradientStop& s = stops[i];
        if (!IsFinite(s.t) || s.t < 0.0f || s.t > 1.0f || !ColourWithin(s.colour) || (i > 0 && !(s.t > stops[i - 1].t)))
        {
            return Status::InvalidParam;
        }
    }
    return Status::Ok;
}

ParticleColour Gradient::Evaluate(f32 t) const
{
    if (count == 0)
    {
        return ParticleColour();
    }
    const u32 n = count > kMaxGradientStops ? kMaxGradientStops : count;
    t = Clamp01(t);
    if (t <= stops[0].t)
    {
        return stops[0].colour;
    }
    for (u32 i = 1; i < n; ++i)
    {
        if (t <= stops[i].t)
        {
            const GradientStop& a = stops[i - 1];
            const GradientStop& b = stops[i];
            const f32 u = (t - a.t) / (b.t - a.t);
            ParticleColour c;
            c.r = a.colour.r + (b.colour.r - a.colour.r) * u;
            c.g = a.colour.g + (b.colour.g - a.colour.g) * u;
            c.b = a.colour.b + (b.colour.b - a.colour.b) * u;
            c.a = a.colour.a + (b.colour.a - a.colour.a) * u;
            return c;
        }
    }
    return stops[n - 1].colour;
}

}  // namespace vse::particles
