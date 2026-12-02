#include "test/regex.h"

#include "RegularExpression.hxx"

namespace vsebuild
{

/// The vendored matcher and the pattern's text (it reads null-terminated text).
class RegexState
{
public:
    kwsys_regex::RegularExpression expression;
};

Regex::Regex() = default;

Regex::~Regex() = default;

bool Regex::Compile(vse::StringView pattern, Text* error)
{
    state_ = vse::MakeUnique<RegexState>();
    const Text text = MakeText(pattern);
    if (!state_->expression.compile(text.CStr()))
    {
        *error = MakeText(kwsys_regex::RegularExpressionError());
        state_.Reset();
        return false;
    }
    return true;
}

bool Regex::Search(vse::StringView text) const
{
    if (!state_)
    {
        return false;
    }
    const Text copy = MakeText(text);
    return state_->expression.find(copy.CStr());
}

}  // namespace vsebuild
