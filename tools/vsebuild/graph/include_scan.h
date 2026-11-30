#pragma once
// The includes of a source file, as the dependency gate and the build tool read them: a line that starts (after blanks)
// with `#`, then blanks, then `include` or `import` (Objective-C++), then blanks, then a path in quotes or angle
// brackets. Nothing else is interpreted: a commented-out line (`// #include "x.h"`) is not an include, but an include
// inside `#if 0` or `/* ... */` still counts, and so does one inside a platform `#if`, which is what a layering gate
// wants (the edge exists on some platform). A line continuation is not followed.
#include "common.h"

namespace vsebuild
{

/// One include line of a file.
struct IncludeLine
{
    vse::u32 line;  ///< 1-based line number.
    bool angled;    ///< `<...>` rather than `"..."`.
    Text path;      ///< What is between the delimiters (never empty).
};

/// Appends the includes of a file's text to `out`, in line order.
void ScanIncludes(vse::StringView text, List<IncludeLine>* out);

/// Returns the 1-based number of the first line of `text` on which `include` or `import`, then blanks, then the include
/// written with its delimiters (`"path"` or `<path>`) appears anywhere; 0 when no line has it. This is how the gate
/// names the line of a violation.
vse::u32 FindIncludeLine(vse::StringView text, vse::StringView path, bool angled);

}  // namespace vsebuild
