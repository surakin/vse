#pragma once

//! The result of every navigation call. Navigation never aborts on bad input (a host number, a blob, a stale
//! reference): it returns one of these and leaves its output as documented.

#include "types.h"

namespace vse::nav
{

/// What a navigation call reports. The numbers are stored in blobs' error reports and sent through the C API: never
/// renumbered.
///
/// - Thread-safety: thread-compatible plain data.
enum class Status : u8
{
    Ok = 0,            ///< The call did what was asked.
    InvalidParam = 1,  ///< An argument was out of range, not finite or inconsistent; nothing was changed.
    OutOfNodes = 2,    ///< The search ran out of its node pool or its budget before it finished; the result is partial.
    PartialPath = 3,   ///< The goal was not reached; the path leads to the closest point that was.
    Stale = 4,         ///< A reference points into a tile that was replaced or removed, or into a query that was reset.
    Corrupt = 5,       ///< A blob or a tile failed its checks; nothing from it was used.
    Unsupported = 6,   ///< The version, the feature or the agent type is not known to this build.
    NotFound = 7,      ///< Nothing of what was asked for exists (no polygon near the point, no such agent).
    Budget = 8,        ///< A limit (agents, obstacles, tiles, memory) was reached; nothing was added.
    InProgress = 9,    ///< A sliced search or a queued request has not finished; ask again later.
};

/// Returns whether a status is `Ok`.
///
/// - Fails: never.
inline constexpr bool Succeeded(Status status)
{
    return status == Status::Ok;
}

/// Returns the name of a status as a static string (`"Ok"`, `"InvalidParam"`, ...), for logs and tests.
///
/// - Returns: a string with static storage; never null.
/// - Ownership: the string is static; the caller never frees it.
/// - Fails: never; an unknown value gives `"Unknown"`.
const char* StatusName(Status status);

}  // namespace vse::nav
