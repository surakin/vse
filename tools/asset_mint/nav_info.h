// What `asset_mint nav-info` and `nav-verify` say about a navigation blob.
//
// The functions read a blob's bytes, print through the log's output devices and return the program's exit code: 0 for
// a blob that passes, 1 for one that does not.
#pragma once

#include "containers/vector.h"
#include "types.h"

namespace vse::asset_mint
{

/// Prints the tiles, polygons, vertices, links and agent types of a navigation blob, and the memory each loaded tile
/// takes.
///
/// - Param bytes: the blob file.
/// - Returns: 0, or 1 when the blob does not open.
int NavInfo(const Vector<byte>& bytes);

/// Checks a navigation blob. A blob that opens whole passes; one that does not is opened by range over the same bytes
/// and each tile that fails is reported.
///
/// - Param bytes: the blob file.
/// - Returns: 0 when every check passes, 1 otherwise.
int NavVerify(const Vector<byte>& bytes);

}  // namespace vse::asset_mint
