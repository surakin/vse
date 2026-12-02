#pragma once
// The regular expressions of `vsebuild test -L` and `-LE` and of the output rules of a test (`pass_regex`,
// `fail_regex`, `skip_regex`): the ones ctest reads, because the matcher is the one ctest uses (KWSys's, vendored under
// `third_party/kwsys_regex`): `.` any character, `[abc]` `[a-z]` `[^x]`, `*` `+` `?`, `|`, `( )`, `^`, `$`, and `\`
// before a character that has a meaning of its own. A match is found anywhere in the text.
#include "common.h"

#include "containers/unique_ptr.h"

namespace vsebuild
{

class RegexState;

/// A compiled regular expression.
///
/// - Thread-safety: thread-compatible; a compiled expression is searched from one thread at a time (the matcher keeps
/// the
///   match positions in the expression).
class Regex
{
public:
    Regex();
    ~Regex();

    /// Compiles a pattern.
    ///
    /// - Returns: false with `error` set when the pattern is not valid (an unbalanced bracket or parenthesis, a repeat
    /// of
    ///   nothing, a program too big).
    bool Compile(vse::StringView pattern, Text* error);

    /// Returns whether the pattern matches anywhere in `text`.
    bool Search(vse::StringView text) const;

private:
    vse::UniquePtr<RegexState> state_;
};

}  // namespace vsebuild
