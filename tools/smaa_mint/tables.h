#pragma once

//! The two lookup tables of subpixel morphological anti-aliasing (SMAA), computed from the published method.
//!
//! The method and the geometry of its patterns are those of "SMAA: Enhanced Subpixel Morphological Antialiasing"
//! (Jimenez et al.) and its reference scripts: Copyright (C) 2013 Jorge Jimenez, Jose I. Echevarria, Belen Masia,
//! Fernando Navarro and Diego Gutierrez. Only the orthogonal patterns are computed; the diagonal part of the area table
//! is zero.

#include "containers/vector.h"
#include "types.h"

namespace vse::smaa_mint
{

/// The area table's size: 160 x 560 texels of two bytes.
constexpr u32 kAreaWidth = 160;
constexpr u32 kAreaHeight = 560;
/// The search table's size: 64 x 16 texels of one byte.
constexpr u32 kSearchWidth = 64;
constexpr u32 kSearchHeight = 16;

/// Computes the area table, RG8 rows from the top.
Vector<u8> MakeAreaTable();

/// Computes the search table, R8 rows from the top.
Vector<u8> MakeSearchTable();

/// The text of the include file the engine compiles the tables from.
Vector<u8> MakeIncludeFile();

}  // namespace vse::smaa_mint
