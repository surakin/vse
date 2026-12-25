#pragma once

//! The engine's SQLite virtual file system (internal to `engine/database/sqlite/`): SQLite's own, passed through so
//! that tests can inject faults.

#include <sqlite3.h>

namespace vse::database::sqlite_detail
{

/// Registers the VFS named `"engine"` over SQLite's default one (files, locks and shared memory are the system's). Call
/// once, after `sqlite3_initialize`.
///
/// - Thread-safety: not-thread-safe.
/// - Returns: `SQLITE_OK`, or the SQLite result code of the failure.
/// - Fails: returns the code, as described.
int RegisterEngineVfs();

}  // namespace vse::database::sqlite_detail
