#pragma once
// The module map's `syslib` lines name a system library as the CMake build does (`PkgConfig::WaylandClient`) while both
// build systems exist; the probes have their own names (`wayland-client`). This table joins the two.
#include "common.h"

namespace vsebuild
{

/// Returns the probe name of a system library named as the module map's `syslib` lines name it (the CMake imported
/// target: `PkgConfig::WaylandClient` -> `wayland-client`), or null for a name the table does not know.
const char* ProbeNameOfSyslib(vse::StringView cmake_name);

}  // namespace vsebuild
