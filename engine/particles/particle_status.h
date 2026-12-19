#pragma once

//! The result of every particle call.
//!
//! The module never aborts on bad input (a host number, an asset, a stale handle): it returns one of these and leaves
//! its output as documented.

#include "types.h"

namespace vse::particles
{

/// What a particle call reports. The numbers appear in blobs' error reports and in the C API: never renumbered.
///
/// - Thread-safety: thread-compatible plain data.
enum class Status : u8
{
    Ok = 0,            ///< The call did what was asked.
    InvalidParam = 1,  ///< An argument was out of range, not finite or inconsistent; nothing was changed.
    Stale = 2,         ///< A handle names an emitter that was destroyed or whose slot was reused.
    Corrupt = 3,       ///< A blob or a description failed its checks; nothing from it was used.
    Unsupported = 4,   ///< The version, the feature or the shape is not known to this build.
    NotFound = 5,      ///< Nothing of what was asked for exists (no such emitter, no such parameter).
    Budget = 6,        ///< A limit (particles, emitters, trail points, steps) was reached; nothing was added.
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

}  // namespace vse::particles
