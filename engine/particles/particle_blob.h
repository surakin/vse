#pragma once

//! The particle blob (`PRTC`): the emitters of one effect as an asset, written the same every time and checked on open.

// Layout of the blob's sections (little-endian):
//
//   16 header    32 bytes: emitter count, curve count, gradient count, a checksum of sections 17 to 19 (u32 each) and
//                16 reserved bytes (zero).
//   17 emitters  988 bytes each: the name (16 bytes, NUL padded), the offset (3 f32), the texture and mesh ids (u64
//                each), blend, flags (bit 0 looping, 1 prewarm, 2 surface only, 3 lit), space and shape (u8 each), then
//                every field of the description in the order of `EmitterDesc`, the pool indices of the size, speed and
//                alpha curves and of the gradient, the event mask and the link count (u32 each), then the pool indices
//                of the height and rotation curves, the force count and 8 force records of 48 bytes (a kind and 11 f32;
//                the unused records are zero), then the collision mode and response (u32 each) and the restitution,
//                friction, radius and lifetime loss (f32), then the look: the flipbook's columns, rows and cycles (u32
//                each), its blend flag (u32), the soft distance (f32), the alignment (u32), the stretch and its limit,
//                the tint (3 f32), the intensity (f32), the trail's tail width and alpha (f32), and its point count
//                (u32) and step (f32), then 2 link records of 24 bytes (kind, child index and count u32, probability
//                and inherit f32, inherit colour u32; the unused ones are zero).
//   18 curves    132 bytes each: a point count (u32) and 16 points of t and value (f32); the unused points are zero.
//   19 gradients 164 bytes each: a stop count (u32) and 8 stops of t, r, g, b, a (f32); the unused stops are zero.
//
// The textures and meshes an emitter names are the container's dependencies (role 1 for a texture, 2 for a mesh), so a
// manager loads them with the effect and refuses the effect when one is missing.

#include "asset/resource_id.h"
#include "asset/resource_type.h"
#include "containers/shared_bytes.h"
#include "containers/span.h"
#include "containers/vector.h"
#include "math/vector.h"
#include "particles/particle_events.h"
#include "particles/emitter_desc.h"
#include "particles/particle_look.h"
#include "particles/particle_types.h"
#include "string_view.h"
#include "types.h"

namespace vse::particles
{

/// The most emitters one effect holds.
inline constexpr u32 kMaxSystemEmitters = 32;

/// The longest name of an emitter in a blob, in characters.
inline constexpr u32 kMaxEmitterNameLength = 15;

/// The dependency role of an emitter's texture.
inline constexpr u32 kRoleTexture = 1;

/// The dependency role of an emitter's mesh.
inline constexpr u32 kRoleMesh = 2;

/// How a particle's colour is combined with the picture behind it.
enum class BlendMode : u8
{
    Alpha = 0,          ///< The colour over what is behind, by alpha.
    Additive = 1,       ///< The colour added to what is behind, scaled by alpha.
    Premultiplied = 2,  ///< The colour already scaled by alpha, over what is behind.
};

/// One emitter of an effect: its description and what the effect says about drawing and placing it.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct EmitterEntry
{
    char name[kMaxEmitterNameLength + 1] = {};  ///< The name, NUL terminated, 1 to 15 printable characters.
    Vec3 offset;                                ///< Where the emitter sits in the effect, in metres.
    asset::ResourceId texture;                  ///< The texture asset, or none for a plain square.
    asset::ResourceId mesh;                     ///< The mesh asset drawn for each particle, or none for a quad.
    BlendMode blend = BlendMode::Alpha;         ///< How the particles are blended.
    u8 events = 0;                              ///< The kinds it raises for the host (`ParticleEventBit`).
    u32 link_count = 0;                         ///< The links out of it.
    SubEmitterLink links[kMaxSubEmitterLinks];  ///< What its particles' events spawn; `emitter` indexes the effect.
    LookDesc look;     ///< How the particles are drawn: the flipbook, the soft fade, the alignment, the tint.
    EmitterDesc desc;  ///< The description.
};

/// Checks the events and links of an effect: each link within its limits and naming another emitter, no emitter with
/// two parents, a child without a schedule (no rate, no bursts), no cycle, and no chain longer than
/// `kMaxSubEmitterDepth` emitters.
///
/// - Returns: whether the effect passes.
/// - Ownership: borrows `emitters` for the call.
/// - Thread-safety: thread-safe.
bool ValidateSubEmitters(Span<const EmitterEntry> emitters);

/// Writes the blob of an effect, with the same bytes for the same emitters.
///
/// - Param types: the registry; it must hold `kParticles`, and `kTexture` and `kMesh` when an emitter names one.
/// - Param id: the blob's resource id, not none.
/// - Param emitters: 1 to `kMaxSystemEmitters` emitters, each with a distinct name of 1 to 15 printable characters, a
///   description that passes `EmitterDesc::Validate`, a finite offset within `kMaxMetres`, a known blend,
///   sub-emitter links that pass `ValidateSubEmitters`, and a texture and a mesh that are none or differ from `id`.
/// - Param out: receives the blob bytes; replaced (empty on a failure).
/// - Param target: the target platform code of the blob header.
/// - Returns: `Ok`; `InvalidParam` when a rule above is broken; `Budget` when the blob would be too large.
/// - Thread-safety: thread-safe for distinct outputs.
/// - Ownership: the arguments are read during the call; `out` receives a copy.
/// - Fails: as the return says.
Status WriteBlob(const asset::TypeRegistry& types, asset::ResourceId id, Span<const EmitterEntry> emitters,
                 Vector<byte>* out, u32 target = 0);

/// An effect's blob, checked and read.
///
/// - Thread-safety: thread-compatible; a view is immutable after `Open`.
/// - Ownership: shares the buffer it was opened over.
class ParticleBlobView
{
public:
    /// Makes an empty view.
    ///
    /// - Fails: never.
    ParticleBlobView() = default;

    /// Checks the container, the header, every table's bounds and each description before anything is read.
    ///
    /// Nothing the blob says sizes an allocation: the counts are bounded by `kMaxSystemEmitters` and the pools' sizes
    /// are checked against the sections' sizes first. The view is empty after a failure.
    ///
    /// - Param bytes: the loaded buffer; shared by the view; not null.
    /// - Param types: the registry.
    /// - Returns: `Ok`; `InvalidParam` for a null buffer; `Unsupported` for another type or version;
    ///   `Corrupt` for anything else that fails a check (a section of the wrong size, a count over
    ///   its limit, an index outside its pool, a checksum that differs, an unknown enum value or flag bit, a name or
    ///   an unused field that is not as the layout says, a texture or mesh that is not a dependency, a description
    ///   that `Validate` refuses).
    /// - Fails: as the return says; never aborts.
    Status Open(const SharedBytesPtr& bytes, const asset::TypeRegistry& types);

    /// The blob's own resource id.
    ///
    /// - Fails: never.
    asset::ResourceId Id() const { return id_; }

    /// How many emitters the effect has.
    ///
    /// - Fails: never.
    u32 EmitterCount() const { return static_cast<u32>(entries_.Size()); }

    /// Returns emitter `index`.
    ///
    /// - Param index: below `EmitterCount()`.
    /// - Returns: the entry, which stays valid while the view lives.
    /// - Aborts: `index` is not below `EmitterCount()`.
    const EmitterEntry& Emitter(u32 index) const;

    /// Returns the index of the emitter named `name`, or `kMaxSystemEmitters` when there is none.
    ///
    /// - Fails: never.
    u32 FindEmitter(StringView name) const;

    /// How many distinct curves and gradients the pools hold (equal ones are stored once).
    ///
    /// - Fails: never.
    u32 PoolCount() const { return curves_ + gradients_; }

    /// The buffer the view shares.
    ///
    /// - Ownership: borrowed.
    /// - Fails: never.
    const SharedBytesPtr& Bytes() const { return bytes_; }

private:
    asset::ResourceId id_;
    SharedBytesPtr bytes_;
    Vector<EmitterEntry> entries_;
    u32 curves_ = 0;
    u32 gradients_ = 0;
};

}  // namespace vse::particles
