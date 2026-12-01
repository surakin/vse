#include "text_fields.h"

namespace vsebuild
{

using vse::StringView;
using vse::usize;

void AppendTabField(Text* line, StringView field)
{
    line->Append('\t');
    for (usize i = 0; i < field.Length(); ++i)
    {
        const char c = field[i];
        if (c == '\\')
        {
            line->Append("\\\\");
        }
        else if (c == '\t')
        {
            line->Append("\\t");
        }
        else if (c == '\n')
        {
            line->Append("\\n");
        }
        else if (c == '\r')
        {
            line->Append("\\r");
        }
        else
        {
            line->Append(c);
        }
    }
}

void SplitTabFields(StringView line, List<Text>* out)
{
    out->Clear();
    Text field = MakeText("");
    for (usize i = 0; i <= line.Length(); ++i)
    {
        if (i == line.Length() || line[i] == '\t')
        {
            out->Push(vse::Move(field));
            field = MakeText("");
            continue;
        }
        if (line[i] == '\\' && i + 1 < line.Length())
        {
            const char n = line[++i];
            field.Append(n == 't' ? '\t' : (n == 'n' ? '\n' : (n == 'r' ? '\r' : n)));
            continue;
        }
        field.Append(line[i]);
    }
}

bool ParseDecimalField(StringView text, vse::u64* out)
{
    if (text.Length() == 0 || text.Length() > 20)
    {
        return false;
    }
    vse::u64 value = 0;
    for (usize i = 0; i < text.Length(); ++i)
    {
        const char c = text[i];
        if (c < '0' || c > '9')
        {
            return false;
        }
        const vse::u64 digit = static_cast<vse::u64>(c - '0');
        if (value > (~vse::u64{0} - digit) / 10)
        {
            return false;
        }
        value = value * 10 + digit;
    }
    *out = value;
    return true;
}

bool ParseSignedField(StringView text, vse::i64* out)
{
    const bool negative = text.Length() > 0 && text[0] == '-';
    vse::u64 magnitude = 0;
    if (!ParseDecimalField(negative ? text.Substring(1) : text, &magnitude) ||
        magnitude > (negative ? vse::u64{1} << 63 : (vse::u64{1} << 63) - 1))
    {
        return false;
    }
    *out = negative ? static_cast<vse::i64>(~magnitude + 1) : static_cast<vse::i64>(magnitude);
    return true;
}

bool ParseHex64Field(StringView text, vse::u64* out)
{
    if (text.Length() != 16)
    {
        return false;
    }
    vse::u64 value = 0;
    for (usize i = 0; i < 16; ++i)
    {
        const char c = text[i];
        vse::u64 digit = 0;
        if (c >= '0' && c <= '9')
        {
            digit = static_cast<vse::u64>(c - '0');
        }
        else if (c >= 'a' && c <= 'f')
        {
            digit = static_cast<vse::u64>(c - 'a' + 10);
        }
        else
        {
            return false;
        }
        value = (value << 4) | digit;
    }
    *out = value;
    return true;
}

void AppendHex64(Text* out, vse::u64 value)
{
    const char* digits = "0123456789abcdef";
    for (int shift = 60; shift >= 0; shift -= 4)
    {
        out->Append(digits[(value >> shift) & 0xf]);
    }
}

}  // namespace vsebuild
