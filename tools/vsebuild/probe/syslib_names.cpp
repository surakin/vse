#include "probe/syslib_names.h"

#include "containers/array.h"

namespace vsebuild
{
namespace
{

struct SyslibName
{
    const char* cmake;
    const char* probe;
};

constexpr vse::Array<SyslibName, 6> kSyslibNames = {{
    {"PkgConfig::WaylandClient", "wayland-client"},
    {"PkgConfig::XkbCommon", "xkbcommon"},
    {"PkgConfig::X11Client", "x11"},
    {"PkgConfig::XcursorClient", "xcursor"},
    {"PkgConfig::XiClient", "xi"},
    {"PkgConfig::XfixesClient", "xfixes"},
}};

}  // namespace

const char* ProbeNameOfSyslib(vse::StringView cmake_name)
{
    for (const SyslibName& entry : kSyslibNames)
    {
        if (cmake_name == vse::StringView(entry.cmake))
        {
            return entry.probe;
        }
    }
    return nullptr;
}

}  // namespace vsebuild
