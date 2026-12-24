// ui_widget_style_check: the UI widget style gate (Phase 15 Day 195). A C++ program since Phase 29 Day 528.
//
//   ui_widget_style_check --root <tree>
//
// A widget draws only from the theme: no .cpp under engine/ui/widgets/ may contain a hex color literal (0xRRGGBB,
// 0xAARRGGBB) or a decimal number of 3 or more (a pixel metric); sizes and colors come from `ThemeSet`, and a named
// constant that is a multiple of a theme metric lives in the widget's header. 0, 1, 2 and fractions such as 0.5f
// (halving, centering) are allowed. Comments and string literals are ignored.
//
// Exit status: 0 clean; 1 violations; 2 a file could not be read; 64 wrong arguments.
#include "gate_support.h"

#include "cstr/format.h"
#include "mem/heap_allocator.h"
#include "log/output.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using vse::usize;

bool IsDigit(char c)
{
    return c >= '0' && c <= '9';
}

bool IsHexDigit(char c)
{
    return IsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

// `[A-Za-z0-9_.]`
bool IsNumberNeighbor(char c)
{
    return gates::IsIdentifierChar(c) || c == '.';
}

// `0[xX]` and six hex digits. Shorter hex literals are bit masks and character codes, not colors or metrics.
bool HasHexColor(StringView code)
{
    for (usize i = 0; i + 8 <= code.Length(); ++i)
    {
        if (code[i] != '0' || (code[i + 1] != 'x' && code[i + 1] != 'X'))
        {
            continue;
        }
        bool all = true;
        for (usize k = 2; k < 8 && all; ++k)
        {
            all = IsHexDigit(code[i + k]);
        }
        if (all)
        {
            return true;
        }
    }
    return false;
}

// The line with its comments and the contents of its string and character literals blanked, in one pass: a quote inside
// a comment must not hide the comment's end. `*inside` carries a `/* */` comment from line to line.
Text StripCommentsAndLiterals(StringView code, bool* inside)
{
    vse::StringBuilder<vse::HeapAllocator> out(vse::HeapAllocator::Default());
    for (usize i = 0; i < code.Length(); ++i)
    {
        const char c = code[i];
        const bool pair = i + 1 < code.Length();
        if (*inside)
        {
            if (pair && c == '*' && code[i + 1] == '/')
            {
                ++i;
                *inside = false;
            }
            out.Append(' ');
        }
        else if (pair && c == '/' && code[i + 1] == '/')
        {
            break;
        }
        else if (pair && c == '/' && code[i + 1] == '*')
        {
            ++i;
            *inside = true;
            out.Append(' ');
        }
        else if (c == '"' || (c == '\'' && (i == 0 || !gates::IsIdentifierChar(code[i - 1]))))  // not 1'000
        {
            usize j = i + 1;
            while (j < code.Length() && code[j] != c)
            {
                j += code[j] == '\\' ? 2 : 1;
            }
            out.Append("\"\"");
            i = j;
        }
        else
        {
            out.Append(c);
        }
    }
    return vsebuild::MakeText(out.View());
}

// `(^|[^A-Za-z0-9_.])([3-9]|[1-9][0-9]+)(\.[0-9]*)?[fFuUlL]*($|[^A-Za-z0-9_.])`
bool HasLargeNumber(StringView code)
{
    for (usize p = 0; p < code.Length(); ++p)
    {
        if (!IsDigit(code[p]) || (p > 0 && IsNumberNeighbor(code[p - 1])))
        {
            continue;
        }
        usize j = p;
        while (j < code.Length() && IsDigit(code[j]))
        {
            ++j;
        }
        const usize digits = j - p;
        const bool big = digits == 1 ? (code[p] >= '3' && code[p] <= '9') : code[p] != '0';
        if (!big)
        {
            continue;
        }
        if (j < code.Length() && code[j] == '.')
        {
            ++j;
            while (j < code.Length() && IsDigit(code[j]))
            {
                ++j;
            }
        }
        while (j < code.Length() && (code[j] == 'f' || code[j] == 'F' || code[j] == 'u' || code[j] == 'U' ||
                                     code[j] == 'l' || code[j] == 'L'))
        {
            ++j;
        }
        if (j == code.Length() || !IsNumberNeighbor(code[j]))
        {
            return true;
        }
    }
    return false;
}

}  // namespace

int main(int argc, char** argv)
{
    gates::GateArguments args;
    int status = 0;
    if (!gates::ParseGateArguments("ui_widget_style_check", argc, argv, &args, &status))
    {
        return status;
    }
    gates::Report report;

    static const StringView kExtensions[] = {".cpp"};
    List<Text> files;
    if (!gates::ListSources(args.root, "engine/ui/widgets", kExtensions, 1, &files))
    {
        vse::out::PrintError("ui_widget_style_check: cannot read the tree under %s\n", args.root_text.CStr());
        return 2;
    }
    if (files.Size() == 0)
    {
        vse::out::PrintError("ui_widget_style_check: no .cpp file under %s/engine/ui/widgets\n", args.root_text.CStr());
        return 1;
    }
    for (const Text& file : files)
    {
        const StringView f = file.View();
        Text whole = vsebuild::MakeText("");
        if (!gates::ReadText(args.root, f, &whole))
        {
            vse::out::PrintError("ui_widget_style_check: cannot read %s\n", file.CStr());
            return 2;
        }
        List<StringView> lines;
        gates::Lines(whole.View(), &lines);
        bool in_comment = false;
        for (usize n = 0; n < lines.Size(); ++n)
        {
            // The script read the line with `;`, `[` and `]` tagged and showed it with only the `;` put back.
            const Text l = gates::TagText(lines[n]);
            const Text code = StripCommentsAndLiterals(l.View(), &in_comment);
            const char* what = nullptr;
            if (HasHexColor(code.View()))
            {
                what = ": a color literal in a widget (take it from the theme): ";
            }
            else if (HasLargeNumber(code.View()))
            {
                what = ": a number of 3 or more in a widget (take the metric from the theme): ";
            }
            if (what != nullptr)
            {
                char number[24];
                vse::FormatTo(number, sizeof(number), "%zu", n + 1);
                const Text shown = gates::ReplaceAll(l.View(), "<SEMI>", ";");
                report.Problem(vsebuild::Concat({f, ":", number, what, shown.View()}).View());
            }
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("%zu violation(s) in engine/ui/widgets\n", report.Count());
        return 1;
    }
    vse::out::Print("ui_widget_style_check: %s: clean\n", args.root_text.CStr());
    return 0;
}
