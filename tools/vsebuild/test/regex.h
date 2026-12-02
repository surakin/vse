#pragma once
// The regular expressions of `vsebuild test -L` and `-LE` (and, later, the output rules of a test): the subset ctest
// reads. `.` any character, `[abc]` `[a-z]` `[^x]`, `*` `+` `?`, `|`, `( )`, `^` `$`, and `\` before a character that
// has a meaning of its own. A match is found anywhere in the text.
#include "common.h"

namespace vsebuild
{

/// A compiled regular expression.
///
/// - Thread-safety: thread-compatible; a compiled expression may be searched from several threads at once.
class Regex
{
public:
    /// Compiles a pattern.
    ///
    /// - Returns: false with `error` set when the pattern is not valid (an unbalanced bracket or parenthesis, a
    ///   repeat with nothing before it, a trailing backslash).
    bool Compile(vse::StringView pattern, Text* error);

    /// Returns whether the pattern matches anywhere in `text`.
    bool Search(vse::StringView text) const;

private:
    /// One instruction of the matcher: a program run for every position of the text at once.
    struct Inst
    {
        vse::u8 op = 0;  ///< An `Op` value.
        char c = 0;      ///< The character of `Char`.
        vse::u32 x = 0;  ///< The class of `Class`, the target of `Jmp` and the first one of `Split`.
        vse::u32 y = 0;  ///< The second target of `Split`.
    };

    /// A bracket expression: ranges of characters, negated or not.
    struct CharClass
    {
        bool negated = false;
        List<char> from;
        List<char> to;
    };

    List<Inst> program_;
    List<CharClass> classes_;

    friend class RegexCompiler;
};

}  // namespace vsebuild
