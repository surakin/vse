// What `asset_mint particles-info` and `particles-verify` say about a particle blob.
//
// The functions read a blob's bytes, print through the log's output devices and return the program's exit code: 0 for
// a blob that passes, 1 for one that does not.
#pragma once

#include "containers/vector.h"
#include "types.h"

namespace vse::asset_mint
{

/// Prints the emitters of a particle blob: name, capacity, rate, lifetime, shape and blend, and the assets they use.
///
/// - Param bytes: the blob file.
/// - Returns: 0, or 1 when the blob does not open.
int ParticlesInfo(const Vector<byte>& bytes);

/// Checks a particle blob: it opens (container, header, tables, every description) and its content hash matches.
///
/// - Param bytes: the blob file.
/// - Returns: 0 when every check passes, 1 otherwise.
int ParticlesVerify(const Vector<byte>& bytes);

}  // namespace vse::asset_mint
