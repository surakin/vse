#pragma once

//! The text source form of a navigation mesh (`.nav.src`) and its minter. An offline tool's code: never linked into the
//! engine; its tests compile it directly.
//!
//! Line-oriented text; `#` starts a comment; fields are separated by spaces or tabs:
//!
//!     id 0123456789abcdef
//!     cell_size 0.3             (metres across a voxel; default 0.3)
//!     cell_height 0.2           (metres up a voxel; default 0.2)
//!     tile_cells 64             (voxels across a tile; default 64)
//!     border_cells 5            (voxels past a tile's edge; default 5)
//!     agent big 0.5 1.8 0.4 45 0.4     (name radius height max_climb max_slope_degrees max_drop; 1 to 8 of them)
//!     terrain ground.hght 0 0 0 [area N]    (an `HGHT` file next to this one, placed at x y z)
//!     box -5 0 -5 5 1 5 [area N]            (a solid box: min x y z, max x y z)
//!     link big 0 1 0  5 1 0  0.5 two [area N] [flags N] [user N]   (an off-mesh link: agent, start, end, radius, `one`
//!     or
//!                                      `two` ways; area default jump, flags default jump, a user id for the game)
//!     auto_drop big             (adds a one-way drop link from every ledge the agent can step off)
//!     volume box x0 y0 z0 x1 y1 z1 area N   (paints the surfaces inside the box with the area)
//!     volume cylinder cx cz radius y0 y1 area N
//!
//! `id` comes first (written by `asset_mint adopt`). At least one `agent` and one geometry line are required. Geometry
//! from mesh blobs is not read yet.

#include "asset/resource_id.h"
#include "asset/resource_type.h"
#include "asset/status.h"
#include "containers/array.h"
#include "containers/span.h"
#include "containers/vector.h"
#include "string_view.h"
#include "types.h"

namespace vse::asset
{

/// Where and why a navigation source was refused.
///
/// - Thread-safety: immutable value.
struct NavSourceError
{
    u32 line = 0;                  ///< 1-based line number; 0 when the error is about the file as a whole.
    Array<char, 96> message = {};  ///< A sentence.
};

/// Reads a file named by a source (a terrain), relative to the source file.
///
/// - Param user: the pointer given with the callback.
/// - Param name: the name as written in the source.
/// - Param out: receives the bytes; replaced.
/// - Returns: whether the file was read.
using NavFileReader = bool (*)(void* user, StringView name, Vector<byte>* out);

/// Mints a navigation mesh: parses the source, reads its terrains through `reader`, bakes every tile for every agent
/// and writes the blob.
///
/// - Param text: the source text.
/// - Param reader: reads the files the source names; not null.
/// - Param user: passed to `reader`.
/// - Param types: the type registry.
/// - Param out: receives the blob; replaced.
/// - Param error: receives the line and the reason on a failure.
/// - Param target: the target platform code of the blob.
/// - Fails: `Invalid` with `error` filled in: a missing or repeated record, an unknown record, a number that does not
///   parse, a file that cannot be read or is not a height map, geometry the bake refuses, a bake over its budget.
/// - Ownership: borrows its arguments for the call; `*out` is replaced.
Status MintNavMesh(StringView text, NavFileReader reader, void* user, const TypeRegistry& types, Vector<byte>* out,
                   NavSourceError* error, u32 target = 0);

}  // namespace vse::asset
