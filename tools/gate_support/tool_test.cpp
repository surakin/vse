#include "tool_test.h"

#include "cstr/format.h"
#include "io/directory.h"
#include "io/file.h"
#include "io/file_system.h"
#include "log/output.h"
#include "os/os.h"
#include "os/process.h"

namespace gates
{

namespace
{

vse::io::Path ParsePath(StringView text)
{
    vse::io::Path path;
    if (!vse::io::Path::Parse(text, vse::io::NativePathStyle(), &path))
    {
        Die(vsebuild::Concat({"not a path: ", text}).View());
    }
    return path;
}

void CopyTreeAt(const vse::io::Path& from, const vse::io::Path& to)
{
    vse::io::CreateDirectories(to);
    vse::Vector<vse::io::DirectoryItem> items;
    if (!vse::io::ListDirectory(from, true, &items).Ok())
    {
        Die(vsebuild::Concat({"cannot list ", from.View()}).View());
    }
    for (const vse::io::DirectoryItem& item : items)
    {
        const vse::io::Path source = from.Join(item.name);
        const vse::io::Path target = to.Join(item.name);
        if (item.type == vse::io::FileType::Directory)
        {
            CopyTreeAt(source, target);
        }
        else if (!vse::io::Copy(source, target, true).Ok())
        {
            Die(vsebuild::Concat({"cannot copy ", source.View()}).View());
        }
    }
}

}  // namespace

void Die(StringView message)
{
    vse::out::PrintError("%.*s\n", static_cast<int>(message.Length()), message.Data());
    vse::os::Exit(1);
}

ToolRun RunTool(StringView program, const List<Text>& arguments, bool search_path)
{
    ToolRun result;
    List<StringView> views;
    for (const Text& a : arguments)
    {
        views.Push(a.View());
    }
    vse::os::ProcessOptions options;
    options.program = program;
    options.search_path = search_path;
    options.arguments = vse::Span<const StringView>(views.Data(), views.Size());
    options.stdout_to = vse::os::ProcessOutput::Pipe;
    options.stderr_to = vse::os::ProcessOutput::Stdout;
    vse::os::Process process;
    if (vse::os::Process::Spawn(options, &process) != vse::os::SpawnError::None)
    {
        return result;
    }
    vse::Vector<vse::u8, vse::HeapAllocator> out_bytes;
    vse::Vector<vse::u8, vse::HeapAllocator> err_bytes;
    process.CollectOutput(&out_bytes, &err_bytes);
    vse::os::ProcessExit exit;
    if (process.Wait(&exit) && !exit.signaled)
    {
        result.code = exit.code;
    }
    result.output = vsebuild::MakeText(StringView(reinterpret_cast<const char*>(out_bytes.Data()), out_bytes.Size()));
    return result;
}

ToolRun RunToolInEnvironment(StringView program, const List<Text>& arguments, const List<Text>& environment,
                             Text* error_output)
{
    ToolRun result;
    *error_output = vsebuild::MakeText("");
    List<StringView> arg_views;
    for (const Text& a : arguments)
    {
        arg_views.Push(a.View());
    }
    List<StringView> env_views;
    for (const Text& e : environment)
    {
        env_views.Push(e.View());
    }
    vse::os::ProcessOptions options;
    options.program = program;
    options.arguments = vse::Span<const StringView>(arg_views.Data(), arg_views.Size());
    options.environment = vse::Span<const StringView>(env_views.Data(), env_views.Size());
    options.replace_environment = true;
    options.stdout_to = vse::os::ProcessOutput::Pipe;
    options.stderr_to = vse::os::ProcessOutput::Pipe;
    vse::os::Process process;
    if (vse::os::Process::Spawn(options, &process) != vse::os::SpawnError::None)
    {
        return result;
    }
    vse::Vector<vse::u8, vse::HeapAllocator> out_bytes;
    vse::Vector<vse::u8, vse::HeapAllocator> err_bytes;
    process.CollectOutput(&out_bytes, &err_bytes);
    vse::os::ProcessExit exit;
    if (process.Wait(&exit) && !exit.signaled)
    {
        result.code = exit.code;
    }
    result.output = vsebuild::MakeText(StringView(reinterpret_cast<const char*>(out_bytes.Data()), out_bytes.Size()));
    *error_output = vsebuild::MakeText(StringView(reinterpret_cast<const char*>(err_bytes.Data()), err_bytes.Size()));
    return result;
}

ToolRun RunExpecting(StringView program, const List<Text>& arguments, int expected)
{
    ToolRun run = RunTool(program, arguments);
    if (run.code != expected)
    {
        Text args = vsebuild::MakeText("");
        for (const Text& a : arguments)
        {
            args.Append(' ');
            args.Append(a.View());
        }
        char numbers[48];
        vse::FormatTo(numbers, sizeof(numbers), "exit code %d, expected %d", run.code, expected);
        Die(vsebuild::Concat({"the tool", args.View(), ": ", numbers, "\n", run.output.View()}).View());
    }
    return run;
}

void ExpectText(StringView text, StringView output)
{
    if (output.Find(text) == output.Length())
    {
        Die(vsebuild::Concat({"expected '", text, "' in:\n", output}).View());
    }
}

void CopyTree(StringView from, StringView to)
{
    const vse::io::Path target = ParsePath(to);
    vse::io::RemoveAll(target);
    CopyTreeAt(ParsePath(from), target);
}

void ResetDirectory(StringView path)
{
    const vse::io::Path dir = ParsePath(path);
    vse::io::RemoveAll(dir);
    if (!vse::io::CreateDirectories(dir).Ok())
    {
        Die(vsebuild::Concat({"cannot create ", path}).View());
    }
}

Text ReadOrDie(StringView path)
{
    Text text = vsebuild::MakeText("");
    if (!ReadTextAt(path, &text))
    {
        Die(vsebuild::Concat({"cannot read ", path}).View());
    }
    return text;
}

void WriteOrDie(StringView path, StringView content)
{
    if (!vse::io::WriteFile(ParsePath(path), content.Data(), content.Length()).Ok())
    {
        Die(vsebuild::Concat({"cannot write ", path}).View());
    }
}

List<Text> BlobsIn(StringView directory)
{
    List<Text> names;
    vse::Vector<vse::io::DirectoryItem> items;
    if (vse::io::ListDirectory(ParsePath(directory), true, &items).Ok())
    {
        for (const vse::io::DirectoryItem& item : items)
        {
            if (item.name.View().EndsWith(".blob"))
            {
                names.Push(vsebuild::MakeText(item.name.View()));
            }
        }
    }
    return names;
}

List<Text> ListNames(StringView directory)
{
    List<Text> names;
    vse::Vector<vse::io::DirectoryItem> items;
    if (vse::io::ListDirectory(ParsePath(directory), true, &items).Ok())
    {
        for (const vse::io::DirectoryItem& item : items)
        {
            names.Push(vsebuild::MakeText(item.name.View()));
        }
    }
    return names;
}

bool PathExists(StringView path)
{
    return vse::io::Exists(ParsePath(path));
}

Text FoundationHeaderIncludes(StringView root, bool with_gpu_probe)
{
    static const StringView kHeader[1] = {StringView(".h")};
    List<Text> found;
    if (!ListSources(ParsePath(root), "engine/foundation", kHeader, 1, &found))
    {
        return vsebuild::MakeText("");
    }
    Text out = vsebuild::MakeText("");
    for (const Text& file : found)
    {
        const StringView under = file.View().Substring(StringView("engine/foundation/").Length());
        bool skipped = under.EndsWith("_platform.h") || under.EndsWith("_linux.h") ||
                       (!with_gpu_probe && under == "os/gpu_driver_probe.h");
        List<StringView> parts;
        Split(under, '/', &parts);
        for (usize i = 0; i + 1 < parts.Size(); ++i)  // a directory, not the file's own name
        {
            const StringView d = parts[i];
            skipped = skipped || d == "linux" || d == "macos" || d == "windows" || d == "posix" || d == "generated" ||
                      d == "unity";
        }
        if (!skipped)
        {
            out = vsebuild::Concat({out.View(), "#include \"", under, "\"\n"});
        }
    }
    return out;
}

}  // namespace gates
