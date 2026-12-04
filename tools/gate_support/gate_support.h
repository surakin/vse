#pragma once
// The support the source gates share (tools/*_check): the files of a tree in a fixed order, an allow list with a
// reason per entry, the lines of a source file with its comments and literals taken out, and the problem report in the
// scripts' format (`error: <file>:<line>: <what>`). The gates were CMake scripts until Phase 29 Day 527; the messages
// are the scripts'.
#include "common.h"
#include "io/path.h"

namespace gates
{

using vse::StringView;
using vse::usize;
using vsebuild::List;
using vsebuild::Text;

/// What the command line of a gate gave.
struct GateArguments
{
    vse::io::Path root;
    Text root_text = vsebuild::MakeText("");
    Text allowlist = vsebuild::MakeText("");  ///< The given `--allowlist`, else `<root>/tools/<gate>/allowlist.txt`.
};

/// Reads `--root <tree> [--allowlist <file>]`; false, with the exit status 64 in `status` and the usage printed, when
/// they are wrong.
bool ParseGateArguments(const char* gate, int argc, char** argv, GateArguments* out, int* status);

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

/// `text` with every string literal replaced by `""` (the scripts' pattern `"([^"\\]|\\.)*"`: a quote that is not
/// closed stays). `out` may be the text `text` views.
void StripStringLiterals(StringView text, Text* out);

/// `text` with every `"..."` (no escapes: a quote up to the next quote) replaced by `""`; a quote with no partner stays
/// (the scripts' pattern `"[^"]*"`).
Text StripQuotedPairs(StringView text);

/// What `CodeLines` takes out of a line besides block comments.
struct CodeOptions
{
    bool strip_characters = false;            ///< A character literal becomes `''`.
    bool strip_strings = false;               ///< A string literal becomes `""`.
    bool open_on_any_comment_start = false;   ///< A `/*` left on the line opens a block even when a `*/` follows it
                                              ///< (platform_neutral_check).
    bool line_comment_after_strings = false;  ///< A `//` inside a string literal that has no backslash does not start a
                                              ///< comment (the scripts' pattern
                                              ///< `^(([^"/]|"([^"\\]|.)*"|/[^/])*)//.*$`); else the first `//` does.
};

/// The code of source lines, one by one, with the comments and the literals replaced: a character literal by `''` (when
/// `strip_characters`), a string literal by `""` (when `strip_strings`; the gates keep them on an `#include` line), a
/// block comment by a blank and a line comment cut off; it carries whether a block comment is open at the end of the
/// previous line.
class CodeLines
{
public:
    /// Sets the code of `line` in `code` and returns true, or returns false when the whole line is inside a block
    /// comment.
    bool Next(StringView line, const CodeOptions& options, Text* code);

private:
    bool in_block_ = false;
};

/// `text` as the scripts held it: `;` as `<SEMI>`, `[` as `<LB>` and `]` as `<RB>` (a CMake list cannot hold them).
Text TagText(StringView text);

/// Sorts `paths` bytewise (the order of CMake's `list(SORT)`, which differs from the walk's order where one name is a
/// prefix of another).
void SortPaths(List<Text>* paths);

/// `text` with every `from` replaced by `to`.
Text ReplaceAll(StringView text, StringView from, StringView to);

/// An allow list of `path|reason` lines (`#` comments and blank lines are skipped; a path ending in `/` covers a
/// directory).
class AllowList
{
public:
    /// One entry of the list.
    struct Entry
    {
        Text path = vsebuild::MakeText("");
        Text reason = vsebuild::MakeText("");
        bool used = false;  ///< Set by the gate when the entry exempted something.
    };

    /// Reads the list at `path` (a missing file is an empty list). Reports an entry without a `|` or a path, and an
    /// entry without a reason, the way the scripts do.
    void Load(StringView path, Report* report);

    /// The index of the last entry that covers `file`, or -1.
    int Find(StringView file) const;

    /// The path the list was read from, as the messages name it.
    StringView Path() const { return path_.View(); }

    List<Entry> entries;

private:
    Text path_ = vsebuild::MakeText("");
};

/// Whether `code` holds a call of one of `names`: the name (a whole identifier, optionally after one of `prefixes`,
/// such as
/// `::` or `std::`) then blanks and `(`, not preceded by an identifier character or one of `not_before` (`.>` keeps
/// member calls out).
bool HasCall(StringView code, const char* const* names, usize name_count, const char* not_before,
             const char* const* prefixes, usize prefix_count);

/// Whether `list` holds `name` (the lists of the gates are arrays of C strings).
bool InList(const char* const* list, usize count, StringView name);

/// Whether `c` is a letter, a digit or `_`.
bool IsIdentifierChar(char c);

}  // namespace gates
