#pragma once
// pkg-config's `.pc` files, read by the tool itself (no `pkg-config` program is run): variables with `${name}`
// expansion, the `Cflags`, `Libs`, `Libs.private`, `Requires` and `Requires.private` fields, version requirements, and
// the search path (`PKG_CONFIG_PATH`, then `PKG_CONFIG_LIBDIR` or the system's directories).
//
// A package resolves as CMake's `pkg_check_modules(... IMPORTED_TARGET)` uses it: the include directories of the
// package and of everything it requires (public and private, as `pkg-config --cflags`), and the link items of the
// package and its public requirements (`pkg-config --libs`), each `-l` name turned into the library file found in the
// `-L` directories and then the system's.
#include "common.h"
#include "toolchain/host.h"

namespace vsebuild
{

/// One entry of `Requires`: a package, optionally with a version comparison (`x11 >= 1.6`).
struct PcRequirement
{
    Text name = MakeText("");
    Text op = MakeText("");       ///< Empty, `=`, `!=`, `<`, `<=`, `>`, `>=`.
    Text version = MakeText("");  ///< The version compared with, when `op` is set.
};

/// A parsed `.pc` file, its variables expanded.
struct PcFile
{
    Text name = MakeText("");                  ///< `Name:` (a display name).
    Text version = MakeText("");               ///< `Version:`.
    List<Text> cflags;                         ///< `Cflags:`, split into arguments.
    List<Text> libs;                           ///< `Libs:`.
    List<Text> libs_private;                   ///< `Libs.private:`.
    List<PcRequirement> requirements;          ///< `Requires:`.
    List<PcRequirement> requirements_private;  ///< `Requires.private:`.
};

/// Parses a `.pc` file. `path` gives `${pcfiledir}`.
///
/// - Returns: false with `error` (the line and what is wrong) for a line that is neither a variable nor a field, an
///   undefined variable, an unterminated quote, a bad requirement or a missing `Version:`.
bool ParsePcFile(vse::StringView text, vse::StringView path, PcFile* out, Text* error);

/// Returns whether `version` meets `op required` (`>=`, ...), comparing dotted versions number by number.
bool PcVersionMeets(vse::StringView version, vse::StringView op, vse::StringView required);

/// The directories searched for `.pc` files, in order: each entry of `PKG_CONFIG_PATH`, then each entry of
/// `PKG_CONFIG_LIBDIR` when it is set, else the system's directories that exist (`/usr/lib/pkgconfig`,
/// `/usr/lib64/pkgconfig`, `/usr/lib/x86_64-linux-gnu/pkgconfig`, `/usr/share/pkgconfig`, the `/usr/local` ones).
void PcSearchDirectories(const DiscoveryHost& host, List<Text>* out);

/// The directories a `-l` name is looked for in after the package's own `-L` directories (those that exist).
void SystemLibraryDirectories(const DiscoveryHost& host, List<Text>* out);

/// A resolved package.
struct PcPackage
{
    Text name = MakeText("");     ///< The package (file) name: `wayland-client`.
    Text version = MakeText("");  ///< Its version.
    List<Text> include_dirs;      ///< The `-I` directories of it and every requirement, in order, once each.
    List<Text> other_cflags;      ///< The other compile flags (`-D...`, `-pthread`).
    List<Text> link_items;        ///< Library files (`/usr/lib/libX11.so`) and the other link flags (`-pthread`).
};

/// Finds a package and its requirements.
///
/// - Param minimum_version: empty, or the oldest version accepted.
/// - Returns: false with `error` (the package and why: not found in the directories searched, too old, a requirement
///   missing or not met, a file that cannot be read) when it cannot be resolved.
bool ResolvePcPackage(DiscoveryHost* host, const List<Text>& directories, vse::StringView name,
                      vse::StringView minimum_version, PcPackage* out, Text* error);

/// Splits a field into arguments as pkg-config does: blanks separate, quotes and `\` keep them.
///
/// - Returns: false for an unterminated quote.
bool SplitPcArguments(vse::StringView text, List<Text>* out);

}  // namespace vsebuild
