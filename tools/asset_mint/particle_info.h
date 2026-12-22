// What `asset_mint particles-info` and `particles-verify` say about a particle blob.
//
// The functions read a blob's bytes, print through the log's output devices and return the program's exit code: 0 for
// a blob that passes, 1 for one that does not.
#pragma once

#include "containers/span.h"
#include "containers/vector.h"
#include "particles/particle_blob.h"
#include "types.h"

namespace vse::asset_mint
{

/// Returns the most particles an emitter as authored can hold at once: the capacity, or less when its rate and bursts
/// over the longest lifetime cannot fill it. An emitter that only a parent's events spawn in is bounded by its
/// capacity.
u32 WorstCaseLive(const particles::EmitterEntry& entry);

/// Returns the bytes the particles of an emitter take on the CPU simulator, without alignment or bookkeeping.
u64 CpuParticleBytes(const particles::EmitterDesc& desc);

/// Returns the bytes of the GPU simulator's ring, without the device's alignment.
u64 GpuParticleBytes(const particles::EmitterDesc& desc);

/// Prints the emitters of a particle blob: name, capacity, rate, lifetime, shape and blend, the assets they use, the
/// worst-case live count and the estimated memory.
///
/// - Param bytes: the blob file.
/// - Returns: 0, or 1 when the blob does not open.
int ParticlesInfo(const Vector<byte>& bytes);

/// Checks a particle blob: it opens (container, header, tables, every description) and its content hash matches. With
/// asset blobs given, every texture and mesh the effect names must be among them, of its kind, and pass the same
/// checks.
///
/// - Param bytes: the blob file.
/// - Returns: 0 when every check passes, 1 otherwise.
/// - Param assets: the blob files of the assets the effect names; empty to leave them unchecked.
int ParticlesVerify(const Vector<byte>& bytes, Span<const Vector<byte>> assets);

}  // namespace vse::asset_mint
