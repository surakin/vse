#include "editor/vscode.h"

namespace vsebuild
{

const char* const
    kVscodeBegin = "// vsebuild:begin (written by `vsebuild vscode`; keep your own entries outside these two lines)";
const char* const kVscodeEnd = "// vsebuild:end";

namespace
{

using vse::StringView;
using vse::usize;

// `${workspaceFolder}/<rest>` for a path under the root, the path itself otherwise.
Text Workspace(const VscodeRequest& request, StringView path)
{
    const StringView root = request.root.View();
    if (path.StartsWith(root) && (path.Length() == root.Length() || path[root.Length()] == '/'))
    {
        return Concat({"${workspaceFolder}", path.Substring(root.Length())});
    }
    return MakeText(path);
}

// A JSON string literal for `text` (quotes and backslashes escaped; the paths have nothing else to escape).
Text Quoted(StringView text)
{
    Text out = MakeText("\"");
    for (usize i = 0; i < text.Length(); ++i)
    {
        if (text[i] == '"' || text[i] == '\\')
        {
            out.Append('\\');
        }
        out.Append(text[i]);
    }
    out.Append('"');
    return out;
}

Text Task(const VscodeRequest& request, StringView label, StringView arguments, bool is_default_build)
{
    const Text tool = Quoted(Workspace(request, request.tool.View()).View());
    const Text build_dir = Quoted(Workspace(request, request.build_dir.View()).View());
    Text out = Concat({"        {\n            \"label\": \"", label,
                       "\",\n            \"type\": \"shell\",\n            \"command\": ", tool.View(),
                       ",\n            \"args\": [", arguments, ", \"--build-dir\", ", build_dir.View(),
                       "],\n            \"options\": {\"cwd\": \"${workspaceFolder}\"},\n            \"group\": ",
                       is_default_build ? "{\"kind\": \"build\", \"isDefault\": true}" : "\"test\"",
                       ",\n            \"problemMatcher\": \"$gcc\"\n        },\n"});
    return out;
}

// Whether `text` at `at` starts a `//` comment, and where the line ends.
usize LineEnd(StringView text, usize at)
{
    while (at < text.Length() && text[at] != '\n')
    {
        ++at;
    }
    return at;
}

// The index just after the `[` that follows the key `"name"` outside comments and strings; Length() when none.
usize ArrayStart(StringView text, StringView name)
{
    for (usize i = 0; i < text.Length();)
    {
        if (text[i] == '/' && i + 1 < text.Length() && text[i + 1] == '/')
        {
            i = LineEnd(text, i);
        }
        else if (text[i] == '/' && i + 1 < text.Length() && text[i + 1] == '*')
        {
            const usize close = text.Substring(i + 2).Find("*/");
            i = close == text.Length() - (i + 2) ? text.Length() : i + 2 + close + 2;
        }
        else if (text[i] == '"')
        {
            usize end = i + 1;
            while (end < text.Length() && text[end] != '"')
            {
                end += text[end] == '\\' ? 2 : 1;
            }
            const StringView word = text.Substring(i + 1, end > i + 1 ? end - i - 1 : 0);
            i = end + 1;
            if (word == name)
            {
                usize k = i;
                while (k < text.Length() && (text[k] == ' ' || text[k] == '\t' || text[k] == '\n' || text[k] == '\r'))
                {
                    ++k;
                }
                if (k < text.Length() && text[k] == ':')
                {
                    ++k;
                    while (k < text.Length() &&
                           (text[k] == ' ' || text[k] == '\t' || text[k] == '\n' || text[k] == '\r'))
                    {
                        ++k;
                    }
                    if (k < text.Length() && text[k] == '[')
                    {
                        return k + 1;
                    }
                }
            }
        }
        else
        {
            ++i;
        }
    }
    return text.Length();
}

// The index just after the `{` that opens the file's object (the first thing that is not a comment); Length() when
// there is none.
usize ObjectStart(StringView text)
{
    for (usize i = 0; i < text.Length();)
    {
        if (text[i] == '/' && i + 1 < text.Length() && text[i + 1] == '/')
        {
            i = LineEnd(text, i);
        }
        else if (text[i] == '/' && i + 1 < text.Length() && text[i + 1] == '*')
        {
            const usize close = text.Substring(i + 2).Find("*/");
            i = close == text.Length() - (i + 2) ? text.Length() : i + 2 + close + 2;
        }
        else if (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' || text[i] == '\r')
        {
            ++i;
        }
        else
        {
            return text[i] == '{' ? i + 1 : text.Length();
        }
    }
    return text.Length();
}

// Whether `"name"` appears as a string anywhere outside comments (an array that is not an array, say `"tasks": {}`).
bool KeyPresent(StringView text, StringView name)
{
    const Text quoted = Concat({"\"", name, "\""});
    return text.Find(quoted.View()) != text.Length();
}

}  // namespace

Text VscodeTaskEntries(const VscodeRequest& request)
{
    Text out = MakeText("");
    out.Append(Task(request, "vsebuild: build", "\"build\"", true).View());
    out.Append(Task(request, "vsebuild: test the current phase", "\"test\"", false).View());
    out.Append(Task(request, "vsebuild: test what changed", "\"test\", \"--affected\"", false).View());
    return out;
}

Text VscodeLaunchEntries(const VscodeRequest& request)
{
    const char* type = request.platform == Platform::Windows ? "cppvsdbg" : "cppdbg";
    Text out = MakeText("");
    for (const VscodeProgram& p : request.programs)
    {
        const Text program = Quoted(Workspace(request, p.path.View()).View());
        const Text cwd = Quoted(Workspace(request, p.directory.View()).View());
        const Text name = Quoted(Concat({"vsebuild: ", p.name.View()}).View());
        out.Append(Concat({"        {\n            \"name\": ", name.View(), ",\n            \"type\": \"", type,
                           "\",\n            \"request\": \"launch\",\n            \"program\": ", program.View(),
                           ",\n            \"args\": [],\n            \"cwd\": ", cwd.View(),
                           ",\n            \"stopAtEntry\": false"})
                       .View());
        if (request.platform != Platform::Windows)
        {
            out.Append(Concat({",\n            \"MIMode\": \"", request.platform == Platform::Macos ? "lldb" : "gdb",
                               "\",\n            \"setupCommands\": [{\"text\": \"-enable-pretty-printing\", "
                               "\"ignoreFailures\": true}]"})
                           .View());
        }
        out.Append("\n        },\n");
    }
    return out;
}

bool MergeVscodeFile(const Text& existing, StringView array_name, const Text& entries, Text* merged, Text* error)
{
    Text block = Concat({"        ", kVscodeBegin, "\n", entries.View(), "        ", kVscodeEnd, "\n"});
    const StringView text = existing.View();
    bool blank = true;
    for (usize i = 0; i < text.Length(); ++i)
    {
        blank = blank && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' || text[i] == '\r');
    }
    if (blank)
    {
        *merged = Concat({"{\n    \"version\": \"", array_name == StringView("tasks") ? "2.0.0" : "0.2.0",
                          "\",\n    \"", array_name, "\": [\n", block.View(), "    ]\n}\n"});
        return true;
    }
    const usize begin = text.Find(kVscodeBegin);
    const usize end = text.Find(kVscodeEnd);
    if ((begin == text.Length()) != (end == text.Length()) || (begin != text.Length() && end < begin))
    {
        *error = MakeText(
            "the file has one of the two vsebuild marker lines, or them in the wrong order; remove it or restore the pair");
        return false;
    }
    if (begin != text.Length())
    {
        // From the start of the begin line to the end of the end line (and its newline).
        usize line_start = begin;
        while (line_start > 0 && text[line_start - 1] != '\n')
        {
            --line_start;
        }
        usize line_end = LineEnd(text, end);
        if (line_end < text.Length())
        {
            ++line_end;
        }
        *merged = Concat({text.Substring(0, line_start), block.View(), text.Substring(line_end)});
        return true;
    }
    const usize at = ArrayStart(text, array_name);
    if (at == text.Length())
    {
        // No such array: it is added as the first member of the file's one object (a file with no object is refused).
        const usize open = ObjectStart(text);
        if (open == text.Length() || KeyPresent(text, array_name))
        {
            *error = Concat({"the file has no \"", array_name, "\": [ array to put the entries in"});
            return false;
        }
        *merged = Concat(
            {text.Substring(0, open), "\n    \"", array_name, "\": [\n", block.View(), "    ],", text.Substring(open)});
        return true;
    }
    // Right after the `[` (and the rest of its line): the block goes first, the person's entries follow it.
    usize after = at;
    while (after < text.Length() && (text[after] == ' ' || text[after] == '\t'))
    {
        ++after;
    }
    if (after < text.Length() && text[after] == '\r')
    {
        ++after;
    }
    if (after < text.Length() && text[after] == '\n')
    {
        ++after;
        *merged = Concat({text.Substring(0, after), block.View(), text.Substring(after)});
    }
    else
    {
        *merged = Concat({text.Substring(0, at), "\n", block.View(), text.Substring(at)});
    }
    return true;
}

}  // namespace vsebuild
