#include "text_fields.h"

namespace vsebuild
{

using vse::StringView;
using vse::usize;

void AppendTabField(Text* line, StringView field)
{
    line->Append('\t');
    usize run = 0;  // the start of the characters that need no escape: appended together
    for (usize i = 0; i < field.Length(); ++i)
    {
        const char c = field[i];
        if (c != '\\' && c != '\t' && c != '\n' && c != '\r')
        {
            continue;
        }
        line->Append(field.Substring(run, i - run));
        run = i + 1;
        line->Append(c == '\\' ? "\\\\" : (c == '\t' ? "\\t" : (c == '\n' ? "\\n" : "\\r")));
    }
    line->Append(field.Substring(run));
}

void SplitTabFields(StringView line, List<Text>* out)
{
    out->Clear();
    usize start = 0;
    for (usize i = 0; i <= line.Length(); ++i)
    {
        if (i != line.Length() && line[i] != '\t')
        {
            continue;
        }
        const StringView raw = line.Substring(start, i - start);
        start = i + 1;
        if (raw.IndexOf('\\') == raw.Length())
        {
            out->Push(MakeText(raw));  // no escape in it: one copy
            continue;
        }
        Text field = MakeText("");
        for (usize k = 0; k < raw.Length(); ++k)
        {
            if (raw[k] == '\\' && k + 1 < raw.Length())
            {
                const char n = raw[++k];
                field.Append(n == 't' ? '\t' : (n == 'n' ? '\n' : (n == 'r' ? '\r' : n)));
                continue;
            }
            field.Append(raw[k]);
        }
        out->Push(vse::Move(field));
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
