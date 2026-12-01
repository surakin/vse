#pragma once
// Tab-separated records, the form of the tool's private files (the configure cache, the build state): fields separated
// by tabs, a field's own tab, line break, carriage return and backslash escaped, so any path fits in a field.
#include "common.h"

namespace vsebuild
{

/// Appends a tab and then `field`, escaped.
void AppendTabField(Text* line, vse::StringView field);

/// Splits one line (without its line break) into its fields, unescaped. A line without tabs is one field.
void SplitTabFields(vse::StringView line, List<Text>* out);

/// Parses decimal digits (no sign, no blanks) that fit in 64 bits.
bool ParseDecimalField(vse::StringView text, vse::u64* out);

/// Parses an optional `-` and decimal digits that fit in a signed 64-bit value.
bool ParseSignedField(vse::StringView text, vse::i64* out);

/// Parses exactly 16 lowercase hexadecimal digits.
bool ParseHex64Field(vse::StringView text, vse::u64* out);

/// Appends `value` as exactly 16 lowercase hexadecimal digits.
void AppendHex64(Text* out, vse::u64 value);

}  // namespace vsebuild
