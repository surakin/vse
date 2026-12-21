#pragma once

//! The text source form of a particle effect (`.particles.src`) and its minter. An offline tool's code: never linked
//! into the engine; its tests compile it directly.
//!
//! Line-oriented text; `#` starts a comment; fields are separated by spaces or tabs. `id` comes first (written by
//! `asset_mint adopt`), then one block per emitter: an `emitter NAME` line and the lines below it up to the next one.
//! A file of one emitter is one block. Every line below is optional and may appear once unless it says otherwise; what
//! it leaves out keeps the description's default.
//!
//!     id 0123456789abcdef
//!     emitter flame                  (a name of 1 to 15 printable characters, distinct in the file)
//!       capacity 2000                (the most live particles)
//!       seed 7
//!       lifetime 0.8 1.4             (seconds, min max)
//!       rate 120                     (particles per second)
//!       burst 0 50 [1.0 3]           (repeatable: time count [interval repeats])
//!       loop on|off                  duration 5      delay 0.5      prewarm on|off
//!       shape point | sphere R | hemisphere R | box X Y Z | disc R [ARC] | cone ANGLE R | edge HALF | mesh  [surface]
//!       speed 1 2                    spread 0.2      spin -1 1      size 0.1 0.2      rotation 0 6.28
//!       colour R G B A [R G B A]     (the low end of the start colour, then the high end; one colour is both)
//!       space world|local            inherit 0.5     offset X Y Z
//!       size_curve T V               (repeatable: one point; also speed_curve, alpha_curve, size_y_curve,
//!                                     rotation_curve)
//!       collide off|planes|world kill|bounce|stick [RESTITUTION [FRICTION [RADIUS [LOSS]]]]
//!       force gravity X Y Z          (repeatable, up to 8, applied in order)
//!             drag LIN [QUAD] | wind X Y Z COUPLING [GUST [HZ]] | attractor X Y Z STRENGTH RADIUS
//!             radial X Y Z STRENGTH RADIUS
//!             vortex AX AY AZ X Y Z SPEED RADIUS RATE | noise AMPLITUDE FREQUENCY [SX SY SZ]
//!       stop T R G B A               (repeatable: one stop of the colour over life)
//!       texture 0123456789abcdef     mesh 0123456789abcdef      (asset ids; none by default)
//!       blend alpha|additive|premultiplied
//!       flipbook COLUMNS ROWS [CYCLES] [blend]   (frames of the texture, row by row from the top left)
//!       soft METRES                  (fade against the surface behind, 0 = hard)
//!       align camera|horizontal|vertical|velocity
//!       stretch FACTOR [LIMIT]       (with align velocity: the long side grows by FACTOR of the size per m/s, up to
//!       LIMIT) tint R G B                   intensity X      (multiply the colour; above 1 is brighter than white)
//!       lit on|off                           (lit by the frame's lights; quads only)
//!       trail POINTS SECONDS [WIDTH ALPHA]   (a ribbon behind each particle, drawn instead of its quad: how many
//!                                     positions, the seconds between them, and the tail's width and alpha as factors)
//!
//!       events birth|death|collision|finished ...   (the events the host is told of)
//!       sub death|collision CHILD COUNT [PROBABILITY [INHERIT [colour]]]
//!                     (spawn COUNT particles of the emitter CHILD where a particle dies or hits; CHILD has no rate or
//!                     burst of its own; at most 2 per emitter, one parent per child, chains of at most 3)

#include "asset/resource_id.h"
#include "asset/resource_type.h"
#include "asset/status.h"
#include "containers/array.h"
#include "containers/vector.h"
#include "particles/particle_blob.h"
#include "string_view.h"
#include "types.h"

namespace vse::asset
{

/// A parsed particle source.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: owns its emitters.
struct ParticleSource
{
    ResourceId id;                             ///< The effect's id.
    Vector<particles::EmitterEntry> emitters;  ///< The emitters in file order.
};

/// Where and why a particle source was refused.
///
/// - Thread-safety: immutable value.
struct ParticleSourceError
{
    u32 line = 0;                  ///< 1-based line number; 0 when the error is about the file as a whole.
    Array<char, 96> message = {};  ///< A sentence.
};

/// Parses the text.
///
/// - Param text: the source text.
/// - Param out: receives the effect; replaced.
/// - Param error: receives the line and the reason on a failure.
/// - Fails: `Invalid` with `error` filled in: a missing or repeated `id`, a line before the first emitter, an unknown
///   or repeated line, a number that does not parse, too many fields, a description that fails `Validate`, a feature
///   this version lacks.
/// - Ownership: borrows `text` for the call; `*out` is replaced.
Status ParseParticleSource(StringView text, ParticleSource* out, ParticleSourceError* error);

/// Parses the text and writes the blob.
///
/// - Param types: the type registry.
/// - Param out: receives the blob; replaced.
/// - Param target: the target platform code of the blob.
/// - Fails: those of `ParseParticleSource`, and `Invalid` for what `particles::WriteBlob` refuses.
/// - Ownership: borrows its arguments for the call; `*out` is replaced.
Status MintParticles(StringView text, const TypeRegistry& types, Vector<byte>* out, ParticleSourceError* error,
                     u32 target = 0);

}  // namespace vse::asset
