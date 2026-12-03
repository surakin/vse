#pragma once
// The support the source gates share (tools/*_check): the files of a tree in a fixed order, an allow list with a reason
// per entry, the lines of a source file with its comments and literals taken out, and the problem report in the
// scripts' format
// (`error: <file>:<line>: <what>`). The gates were CMake scripts until Phase 29 Day 527; the messages are the scripts'.
#include "common.h"
#include "io/path.h"

namespace gates
{

using vse::StringView;
using vse::usize;
using vsebuild::List;
using vsebuild::Text;

/// Counts the problems of a gate and prints each as `error: <text>` on the error stream (one line, whatever the path's
/// length).
class Report
{
public:
    /// Prints and counts one problem.
    void Problem(StringView text);
    /// Returns how many problems were reported.
    usize Count() const { return count_; }

private:
    usize count_ = 0;
};

/// Returns `text` without the blanks (space, tab, CR, LF, FF, VT) at both ends, as CMake's `string(STRIP)`.
StringView Strip(StringView text);

/// Splits `text` at every `separator` (the empty parts stay, a trailing one too, as in a CMake list).
void Split(StringView text, char separator, List<StringView>* parts);

/// Whether the allow-list path `entry` covers the file `file`: the same path, or a directory (a trailing `/`) that is a
/// prefix.
bool Covers(StringView entry, StringView file);

/// Reads the whole of the file `rel` under `root` into `out`; false when it cannot be read.
bool ReadText(const vse::io::Path& root, StringView rel, Text* out);

/// Reads the file at `path_text` (a path as the command line gives it) into `out`; false when it cannot be read.
bool ReadTextAt(StringView path_text, Text* out);

/// Lists, sorted by path, the files under `root`/`dir` (each of `dirs`, a `;` list) whose names end in one of
/// `extensions`, as paths relative to `root` with `/`. A directory that does not exist is empty. Each file once.
bool ListSources(const vse::io::Path& root, StringView dirs, const StringView* extensions, usize extension_count,
                 List<Text>* out);

/// The extensions of C and C++ sources, headers and includes the gates read: `.h .hpp .cpp .cc .inl .inc .mm .m .c`.
extern const StringView kSourceExtensions[9];

/// Splits `text` into its lines at `\n` (a trailing `\r` stays, as in the scripts).
void Lines(StringView text, List<StringView>* lines);

/// The code of source lines, one by one, with the comments and the literals replaced: a character literal by `''`, a
/// string literal by `""` (not on an `#include` line), a block comment by a blank and a line comment cut off; it
/// carries whether a block comment is open at the end of the previous line.
class CodeLines
{
public:
    /// Sets the code of `line` in `code` and returns true, or returns false when the whole line is inside a block
    /// comment.
    bool Next(StringView line, bool keep_strings, Text* code);

private:
    bool in_block_ = false;
};

}  // namespace gates
