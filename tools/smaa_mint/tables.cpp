#include "tables.h"

#include "cstr/format.h"
#include "cstr/mem_ops.h"
#include "cstr/mem_ops.h"
#include "lang/scalar.h"

namespace vse::smaa_mint
{

namespace
{

// An exact fraction: the areas of the patterns are rational, so no compiler or processor rounds them differently.
struct Fraction
{
    i64 n = 0;
    i64 d = 1;  // positive
};

Fraction Make(i64 n, i64 d)
{
    if (d < 0)
    {
        n = -n;
        d = -d;
    }
    i64 a = n < 0 ? -n : n;
    i64 b = d;
    while (b != 0)
    {
        const i64 t = a % b;
        a = b;
        b = t;
    }
    return a > 1 ? Fraction{n / a, d / a} : Fraction{n, d};
}

Fraction operator+(Fraction a, Fraction b)
{
    return Make(a.n * b.d + b.n * a.d, a.d * b.d);
}
Fraction operator-(Fraction a, Fraction b)
{
    return Make(a.n * b.d - b.n * a.d, a.d * b.d);
}
Fraction operator*(Fraction a, Fraction b)
{
    return Make(a.n * b.n, a.d * b.d);
}
Fraction operator/(Fraction a, Fraction b)
{
    return Make(a.n * b.d, a.d * b.n);
}
bool Less(Fraction a, Fraction b)
{
    return a.n * b.d < b.n * a.d;
}
Fraction Absolute(Fraction a)
{
    return Fraction{a.n < 0 ? -a.n : a.n, a.d};
}
Fraction Whole(i64 n)
{
    return Fraction{n, 1};
}

// The covered area of one pixel column, below and above the edge.
struct Areas
{
    Fraction below;
    Fraction above;
};

Areas operator+(const Areas& a, const Areas& b)
{
    return Areas{a.below + b.below, a.above + b.above};
}
Areas Half(const Areas& a)
{
    return Areas{a.below * Make(1, 2), a.above * Make(1, 2)};
}

struct Point
{
    Fraction x;
    Fraction y;
};

// The area the segment p1-p2 cuts in the column [column, column + 1].
Areas Area(Point p1, Point p2, i64 column)
{
    const Fraction x1 = Whole(column);
    const Fraction x2 = Whole(column + 1);
    const bool inside = (!Less(x1, p1.x) && Less(x1, p2.x)) || (Less(p1.x, x2) && !Less(p2.x, x2));
    if (!inside)
    {
        return Areas{};
    }
    const Fraction dx = p2.x - p1.x;
    const Fraction dy = p2.y - p1.y;
    const Fraction y1 = p1.y + dy * (x1 - p1.x) / dx;
    const Fraction y2 = p1.y + dy * (x2 - p1.x) / dx;
    if (y1.n == 0 || y2.n == 0 || (y1.n < 0) == (y2.n < 0))  // a trapezoid
    {
        const Fraction a = (y1 + y2) * Make(1, 2);
        return a.n < 0 ? Areas{Absolute(a), Fraction{}} : Areas{Fraction{}, Absolute(a)};
    }
    // Two triangles: the segment crosses the edge inside the column.
    const Fraction cross = p1.x - p1.y * dx / dy;
    const Fraction part = cross - Whole(cross.n / cross.d);  // the crossing is not left of zero
    const Fraction a1 = Less(p1.x, cross) ? y1 * part * Make(1, 2) : Fraction{};
    const Fraction a2 = Less(cross, p2.x) ? y2 * (Whole(1) - part) * Make(1, 2) : Fraction{};
    const Fraction a = Less(Absolute(a2), Absolute(a1)) ? a1 : Fraction{-a2.n, a2.d};
    return a.n < 0 ? Areas{Absolute(a1), Absolute(a2)} : Areas{Absolute(a2), Absolute(a1)};
}

struct Smoothed
{
    f64 below = 0.0;
    f64 above = 0.0;
};

f64 Value(Fraction a)
{
    return static_cast<f64>(a.n) / static_cast<f64>(a.d);
}

Smoothed Exact(const Areas& a)
{
    return Smoothed{Value(a.below), Value(a.above)};
}

// Short U shapes (patterns 3 and 12) are rounded off, less the longer they are.
f64 SmoothArea(i64 length, Fraction a)
{
    const f64 value = Value(a);
    const f64 rounded = Sqrt(value * 0.5);
    const f64 p = length >= 32 ? 1.0 : static_cast<f64>(length) / 32.0;
    return rounded + (value - rounded) * p;
}

// The areas at pixel `left` of an edge line `left + right + 1` long whose ends have the crossing edges of `pattern`,
// shifted by `eighths` / 8 of a pixel.
Smoothed Orthogonal(u32 pattern, i64 left, i64 right, i64 eighths)
{
    const i64 length = left + right + 1;
    const Fraction start = Whole(0);
    const Fraction half = Make(length, 2);
    const Fraction end = Whole(length);
    const Fraction up = Make(4 + eighths, 8);    // o1
    const Fraction down = Make(eighths - 4, 8);  // o2
    const Fraction zero{};
    const Point middle{half, zero};
    switch (pattern)
    {
    case 1: return left <= right ? Exact(Area({start, down}, middle, left)) : Smoothed{};
    case 2: return left >= right ? Exact(Area(middle, {end, down}, left)) : Smoothed{};
    case 3:
    case 12:
    {
        const Fraction o = pattern == 3 ? down : up;
        const Areas a1 = Area({start, o}, middle, left);
        const Areas a2 = Area(middle, {end, o}, left);
        return Smoothed{SmoothArea(length, a1.below) + SmoothArea(length, a2.below),
                        SmoothArea(length, a1.above) + SmoothArea(length, a2.above)};
    }
    case 4: return left <= right ? Exact(Area({start, up}, middle, left)) : Smoothed{};
    case 6:
    case 9:
    {
        const Fraction from = pattern == 6 ? up : down;
        const Fraction to = pattern == 6 ? down : up;
        const Areas z = Area({start, from}, {end, to}, left);
        if (eighths == 0)
        {
            return Exact(z);
        }
        const Areas ls = Area({start, from}, middle, left) + Area(middle, {end, to}, left);
        return Exact(Half(z + ls));
    }
    case 7:
    case 14: return Exact(Area({start, up}, {end, down}, left));
    case 8: return left >= right ? Exact(Area(middle, {end, up}, left)) : Smoothed{};
    case 11:
    case 13: return Exact(Area({start, down}, {end, up}, left));
    default: break;  // 0, 5, 10, 15: nothing to blend
    }
    return Smoothed{};
}

u8 Byte(f64 v)
{
    const f64 scaled = 255.0 * v;
    return static_cast<u8>(scaled >= 255.0 ? 255 : static_cast<i32>(scaled));
}

}  // namespace

Vector<u8> MakeAreaTable()
{
    constexpr u32 kTile = 16;
    constexpr u32 kTiles = 5;
    // The offsets of the subsample positions, in eighths of a pixel; SMAA 1x reads the first.
    constexpr i64 kOffsets[7] = {0, -2, 2, -1, 1, -3, 3};
    constexpr u32 kSlot[16][2] = {{0, 0}, {3, 0}, {0, 3}, {3, 3}, {1, 0}, {4, 0}, {1, 3}, {4, 3},
                                  {0, 1}, {3, 1}, {0, 4}, {3, 4}, {1, 1}, {4, 1}, {1, 4}, {4, 4}};
    Vector<u8> table;
    table.Resize(static_cast<usize>(kAreaWidth) * kAreaHeight * 2);
    MemSet(table.Data(), 0, table.Size());
    for (u32 band = 0; band < 7; ++band)
    {
        for (u32 pattern = 0; pattern < 16; ++pattern)
        {
            for (u32 j = 0; j < kTile; ++j)
            {
                for (u32 i = 0; i < kTile; ++i)
                {
                    // Texel i stands for the distance i squared, so that long edges fit.
                    const Smoothed a = Orthogonal(pattern, static_cast<i64>(i) * i, static_cast<i64>(j) * j,
                                                  kOffsets[band]);
                    const u32 x = kTile * kSlot[pattern][0] + i;
                    const u32 y = kTile * kTiles * band + kTile * kSlot[pattern][1] + j;
                    const usize at = (static_cast<usize>(y) * kAreaWidth + x) * 2;
                    table[at] = Byte(a.below);
                    table[at + 1] = Byte(a.above);
                }
            }
        }
    }
    return table;
}

namespace
{

// The four edge bits a bilinear fetch at (-0.25, -0.125) encodes as `key` thirty-seconds, or false for no such fetch.
bool Decode(u32 key, bool (&edges)[4])
{
    for (u32 bits = 0; bits < 16; ++bits)
    {
        if ((bits & 1u) + 3u * ((bits >> 1) & 1u) + 7u * ((bits >> 2) & 1u) + 21u * ((bits >> 3) & 1u) == key)
        {
            for (u32 i = 0; i < 4; ++i)
            {
                edges[i] = ((bits >> i) & 1u) != 0;
            }
            return true;
        }
    }
    return false;
}

u8 DeltaLeft(const bool (&left)[4], const bool (&top)[4])
{
    if (!top[3])
    {
        return 0;
    }
    return top[2] && !left[1] && !left[3] ? 2 : 1;
}

u8 DeltaRight(const bool (&left)[4], const bool (&top)[4])
{
    if (!top[3] || left[1] || left[3])
    {
        return 0;
    }
    return top[2] && !left[0] && !left[2] ? 2 : 1;
}

}  // namespace

Vector<u8> MakeSearchTable()
{
    Vector<u8> table;
    table.Resize(static_cast<usize>(kSearchWidth) * kSearchHeight);
    for (u32 row = 0; row < kSearchHeight; ++row)
    {
        // The rows are the keys 32 down to 17 of the second coordinate (the lower keys are never looked up).
        const u32 top_key = 32 - row;
        for (u32 column = 0; column < kSearchWidth; ++column)
        {
            const bool right = column >= 33;
            bool left[4] = {};
            bool top[4] = {};
            u8 delta = 0;
            if (Decode(right ? column - 33 : column, left) && Decode(top_key, top))
            {
                delta = right ? DeltaRight(left, top) : DeltaLeft(left, top);
            }
            table[static_cast<usize>(row) * kSearchWidth + column] = static_cast<u8>(127 * delta);
        }
    }
    return table;
}

namespace
{

void AppendText(Vector<u8>* out, const char* text)
{
    for (; *text != 0; ++text)
    {
        out->Push(static_cast<u8>(*text));
    }
}

void AppendArray(Vector<u8>* out, const char* name, const Vector<u8>& bytes)
{
    char line[96];
    FormatTo(line, sizeof(line), "inline constexpr u8 %s[%zu] = {\n", name, bytes.Size());
    AppendText(out, line);
    for (usize i = 0; i < bytes.Size(); ++i)
    {
        FormatTo(line, sizeof(line), "%s%u,%s", i % 24 == 0 ? "    " : " ", static_cast<unsigned>(bytes[i]),
                 i % 24 == 23 || i + 1 == bytes.Size() ? "\n" : "");
        AppendText(out, line);
    }
    AppendText(out, "};\n");
}

}  // namespace

Vector<u8> MakeIncludeFile()
{
    Vector<u8> out;
    AppendText(&out, "// Generated by tools/smaa_mint. Do not edit; run smaa_mint to regenerate.\n"
                     "// The lookup tables of SMAA, computed from the method of Jimenez et al.\n"
                     "// Copyright (C) 2013 Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro, "
                     "Diego Gutierrez.\n"
                     "#pragma once\n\n#include \"types.h\"\n\nnamespace vse::renderer\n{\n\n");
    AppendArray(&out, "kSmaaAreaTable", MakeAreaTable());
    AppendText(&out, "\n");
    AppendArray(&out, "kSmaaSearchTable", MakeSearchTable());
    AppendText(&out, "\n}  // namespace vse::renderer\n");
    return out;
}

}  // namespace vse::smaa_mint
