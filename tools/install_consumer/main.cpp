// install_consumer: installs the engine to a scratch prefix, checks what was installed, then builds a small C host
// against the installed package alone (nothing of the source tree on its include path) and runs it. A C++ program since
// Phase 29 Day 531 (it was tests/engine_library/install_consumer.cmake, run with cmake -P).
//
//   install_consumer --root <tree> --work <scratch dir> --form pkgconfig|cmake
//                    --install-program <program> [--install-arg <arg>]... [--cc <compiler>] [--cmake <cmake>] [--tree
//                    <build dir>]
//
// The install command is run with its arguments, `@PREFIX@` standing for the scratch prefix (`vsebuild install @PREFIX@
// --build-dir ...`, or `cmake --install <build> --prefix @PREFIX@ --component engine_sdk`). The `pkgconfig` form reads
// `lib/pkgconfig/engine.pc` itself (no pkg-config program needed) and compiles tests/engine_library/consumer/main.c
// with
// `--cc` (`cc` by default); the `cmake` form configures, builds and runs tests/engine_library/consumer with `--cmake`.
// With `--tree` naming a vsebuild tree that is not a shared one, it prints "SKIP: ..." and exits 0.
//
// Exit status: 0 done or skipped; 1 a check failed (the message says which); 64 wrong arguments.
#include "tool_test.h"

#include "io/file_system.h"

#include "log/output.h"
#include "os/command_line.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using vse::usize;

// The value of `name=` in a .pc file's variable lines (empty when there is none).
Text PcVariable(StringView pc, StringView name)
{
    List<StringView> lines;
    gates::Lines(pc, &lines);
    for (const StringView line : lines)
    {
        if (line.StartsWith(name) && line.Length() > name.Length() && line[name.Length()] == '=')
        {
            return vsebuild::MakeText(gates::Strip(line.Substring(name.Length() + 1)));
        }
    }
    return vsebuild::MakeText("");
}

// The text with each `${libdir}`, `${includedir}` and `${prefix}` of the file replaced by its value.
Text Expand(StringView text, const Text& prefix, const Text& libdir, const Text& includedir)
{
    Text out = vsebuild::MakeText("");
    for (usize i = 0; i < text.Length();)
    {
        const StringView rest = text.Substring(i);
        if (rest.StartsWith("${prefix}"))
        {
            out.Append(prefix.View());
            i += 9;
        }
        else if (rest.StartsWith("${libdir}"))
        {
            out.Append(libdir.View());
            i += 9;
        }
        else if (rest.StartsWith("${includedir}"))
        {
            out.Append(includedir.View());
            i += 13;
        }
        else
        {
            out.Append(text[i]);
            ++i;
        }
    }
    return out;
}

// The words of `Cflags:` or `Libs:` (the first line that starts with the key), expanded.
void PcWords(StringView pc, StringView key, const Text& prefix, const Text& libdir, const Text& includedir,
             List<Text>* out)
{
    List<StringView> lines;
    gates::Lines(pc, &lines);
    for (const StringView line : lines)
    {
        if (line.StartsWith(key))
        {
            const Text expanded = Expand(line.Substring(key.Length()), prefix, libdir, includedir);
            // Words split at blanks; a blank written `\ ` belongs to its word.
            Text word = vsebuild::MakeText("");
            const StringView e = expanded.View();
            for (usize i = 0; i <= e.Length(); ++i)
            {
                if (i < e.Length() && e[i] == '\\' && i + 1 < e.Length() && e[i + 1] == ' ')
                {
                    word.Append(' ');
                    ++i;
                }
                else if (i == e.Length() || e[i] == ' ' || e[i] == '\t' || e[i] == '\r')
                {
                    if (word.Length() > 0)
                    {
                        out->Push(vsebuild::MakeText(word.View()));
                    }
                    word = vsebuild::MakeText("");
                }
                else
                {
                    word.Append(e[i]);
                }
            }
            return;
        }
    }
}

void CheckInstalled(StringView prefix)
{
    // Only the public headers: engine.h, the ABI version, the C API and the loader.
    const List<Text> headers = gates::ListNames(vsebuild::Concat({prefix, "/include/engine"}).View());
    static const char* const kExpected[] = {"engine.h", "engine_abi_version.h", "engine_c.h", "engine_loader.h"};
    bool same = headers.Size() == 4;
    for (usize i = 0; same && i < 4; ++i)
    {
        same = headers[i].View() == StringView(kExpected[i]);
    }
    if (!same)
    {
        Text names = vsebuild::MakeText("");
        for (const Text& h : headers)
        {
            names.Append(h.View());
            names.Append(' ');
        }
        gates::Die(vsebuild::Concat({"the installed headers are ", names.View(),
                                     "; expected engine.h engine_abi_version.h engine_c.h engine_loader.h"})
                       .View());
    }
    // Nothing outside include, lib, bin and share.
    for (const Text& name : gates::ListNames(prefix))
    {
        if (name.View() != StringView("include") && name.View() != StringView("lib") &&
            name.View() != StringView("bin") && name.View() != StringView("share"))
        {
            gates::Die(vsebuild::Concat(
                           {"the install wrote ", prefix, "/", name.View(), ", outside include, lib, bin and share"})
                           .View());
        }
    }
    // A manifest (the tool's own install writes one): every path in it is inside the prefix and exists.
    const Text manifest_path = vsebuild::Concat({prefix, "/share/engine/manifest.txt"});
    if (gates::PathExists(manifest_path.View()))
    {
        const Text manifest = gates::ReadOrDie(manifest_path.View());
        List<StringView> lines;
        gates::Lines(manifest.View(), &lines);
        usize listed = 0;
        for (const StringView line : lines)
        {
            if (line.Length() == 0)
            {
                continue;
            }
            ++listed;
            if (line[0] == '/' || line.Find("..") != line.Length() || line.Find(":") != line.Length() ||
                !gates::PathExists(vsebuild::Concat({prefix, "/", line}).View()))
            {
                gates::Die(
                    vsebuild::Concat({"the manifest names ", line, ", which is outside the prefix or not installed"})
                        .View());
            }
        }
        if (listed < 6)
        {
            gates::Die("the manifest lists fewer files than a library, the headers and the package files");
        }
    }
}

// Reads engine.pc, compiles the host with what it says and runs it.
void PkgConfigForm(StringView prefix, StringView consumer_source, StringView work, StringView cc)
{
    const Text pc_path = vsebuild::Concat({prefix, "/lib/pkgconfig/engine.pc"});
    if (!gates::PathExists(pc_path.View()))
    {
        gates::Die(vsebuild::Concat({"the install wrote no ", pc_path.View()}).View());
    }
    const Text pc = gates::ReadOrDie(pc_path.View());
    const Text pc_prefix = PcVariable(pc.View(), "prefix");
    const Text libdir = Expand(PcVariable(pc.View(), "libdir").View(), pc_prefix, vsebuild::MakeText(""),
                               vsebuild::MakeText(""));
    const Text includedir = Expand(PcVariable(pc.View(), "includedir").View(), pc_prefix, vsebuild::MakeText(""),
                                   vsebuild::MakeText(""));
    List<Text> args;
    args.Push(vsebuild::Concat({consumer_source, "/main.c"}));
    PcWords(pc.View(), "Cflags:", pc_prefix, libdir, includedir, &args);
    PcWords(pc.View(), "Libs:", pc_prefix, libdir, includedir, &args);
    args.Push(vsebuild::MakeText("-o"));
    const Text exe = vsebuild::Concat({work, "/consumer_pc"});
    args.Push(vsebuild::MakeText(exe));
    const gates::ToolRun compiled = gates::RunTool(cc, args, true);
    if (compiled.code != 0)
    {
        gates::Die(
            vsebuild::Concat({"the host does not compile against engine.pc with ", cc, ":\n", compiled.output.View()})
                .View());
    }
    const gates::ToolRun ran = gates::RunTool(exe.View(), List<Text>(vse::HeapAllocator::Default()));
    vse::out::Print("%s", ran.output.CStr());
    if (ran.code != 0)
    {
        gates::Die(vsebuild::Concat({"the host built through engine.pc failed:\n", ran.output.View()}).View());
    }
}

// Writes, configures, builds and runs a consumer project of tests/engine_library/consumer with find_package(Engine).
void CMakeForm(StringView prefix, StringView consumer_source, StringView work, StringView cmake)
{
    const Text build = vsebuild::Concat({work, "/consumer_cmake"});
    // The tree holds no CMake file (`no_cmake_check`), so the host's project is written beside its build.
    const Text project = vsebuild::Concat({work, "/consumer_project"});
    vse::io::Path project_path;
    if (!vse::io::Path::Parse(project.View(), vse::io::NativePathStyle(), &project_path) ||
        !vse::io::CreateDirectories(project_path).Ok())
    {
        gates::Die(vsebuild::Concat({"cannot make ", project.View()}).View());
    }
    gates::WriteOrDie(vsebuild::Concat({project.View(), "/CMakeLists.txt"}).View(),
                      "cmake_minimum_required(VERSION 3.25)\n"
                      "project(engine_consumer C)\n"
                      "find_package(Engine REQUIRED)\n"
                      "add_executable(consumer main.c)\n"
                      "target_link_libraries(consumer PRIVATE engine::engine)\n");
    gates::WriteOrDie(vsebuild::Concat({project.View(), "/main.c"}).View(),
                      gates::ReadOrDie(vsebuild::Concat({consumer_source, "/main.c"}).View()).View());
    List<Text> configure;
    configure.Push(vsebuild::MakeText("-S"));
    configure.Push(vsebuild::MakeText(project));
    configure.Push(vsebuild::MakeText("-B"));
    configure.Push(vsebuild::MakeText(build));
    configure.Push(vsebuild::Concat({"-DCMAKE_PREFIX_PATH=", prefix}));
    configure.Push(vsebuild::MakeText("-DCMAKE_BUILD_TYPE=Release"));
    const gates::ToolRun configured = gates::RunTool(cmake, configure, true);
    if (configured.code != 0)
    {
        gates::Die(vsebuild::Concat({"the consumer's configure failed:\n", configured.output.View()}).View());
    }
    List<Text> build_args;
    build_args.Push(vsebuild::MakeText("--build"));
    build_args.Push(vsebuild::MakeText(build));
    const gates::ToolRun built = gates::RunTool(cmake, build_args, true);
    if (built.code != 0)
    {
        gates::Die(vsebuild::Concat({"the consumer's build failed:\n", built.output.View()}).View());
    }
    const gates::ToolRun ran = gates::RunTool(vsebuild::Concat({build.View(), "/consumer"}).View(),
                                              List<Text>(vse::HeapAllocator::Default()));
    vse::out::Print("%s", ran.output.CStr());
    if (ran.code != 0)
    {
        gates::Die(vsebuild::Concat({"the host built through find_package failed:\n", ran.output.View()}).View());
    }
}

int Usage(StringView detail)
{
    vse::out::PrintError(
        "install_consumer: %.*s\nusage: install_consumer --root <tree> --work <dir> --form pkgconfig|cmake "
        "--install-program <program> [--install-arg <arg>]... [--cc <compiler>] [--cmake <cmake>] [--tree <dir>]\n",
        static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {
        {"root", true}, {"work", true},  {"form", true}, {"install-program", true}, {"install-arg", true, true},
        {"cc", true},   {"cmake", true}, {"tree", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 8));
    StringView root;
    StringView work;
    StringView form;
    StringView install_program;
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("root", root) || !line.TryGetOption("work", work) ||
        !line.TryGetOption("form", form) || !line.TryGetOption("install-program", install_program))
    {
        return Usage(line.Ok() ? StringView("--root, --work, --form and --install-program are required")
                               : line.Error());
    }
    if (form != StringView("pkgconfig") && form != StringView("cmake"))
    {
        return Usage("--form is pkgconfig or cmake");
    }
    StringView tree;
    if (line.TryGetOption("tree", tree))
    {
        const Text conf_path = vsebuild::Concat({tree, "/vsebuild.conf"});
        if (gates::PathExists(conf_path.View()))
        {
            const Text conf = gates::ReadOrDie(conf_path.View());
            List<StringView> lines;
            gates::Lines(conf.View(), &lines);
            bool shared = false;
            for (const StringView l : lines)
            {
                shared = shared || gates::Strip(l) == StringView("shared = on");
            }
            if (!shared)
            {
                vse::out::Print("SKIP: the tree is not a shared one (the engine library is built with --shared)\n");
                return 0;
            }
        }
    }
    StringView cc = "cc";
    line.TryGetOption("cc", cc);
    StringView cmake;
    if (form == StringView("cmake") && !line.TryGetOption("cmake", cmake))
    {
        vse::out::Print("SKIP: no cmake given: the find_package form runs where CMake is installed\n");
        return 0;
    }
    if (form == StringView("cmake"))
    {
        List<Text> probe;
        probe.Push(vsebuild::MakeText("--version"));
        if (gates::RunTool(cmake, probe, true).code != 0)
        {
            vse::out::Print("SKIP: cmake is not installed: the find_package form runs where it is\n");
            return 0;
        }
    }
    gates::ResetDirectory(work);
    const Text prefix = vsebuild::Concat({work, "/prefix"});
    List<Text> install_args;
    for (usize i = 0; i < line.OptionCount("install-arg"); ++i)
    {
        const StringView a = line.OptionAt("install-arg", i);
        install_args.Push(a == StringView("@PREFIX@") ? vsebuild::MakeText(prefix) : vsebuild::MakeText(a));
    }
    const gates::ToolRun installed = gates::RunTool(install_program, install_args, true);
    if (installed.code != 0)
    {
        gates::Die(vsebuild::Concat({"install failed (", install_program, "):\n", installed.output.View()}).View());
    }
    CheckInstalled(prefix.View());
    const Text consumer_source = vsebuild::Concat({root, "/tests/engine_library/consumer"});
    if (form == StringView("pkgconfig"))
    {
        PkgConfigForm(prefix.View(), consumer_source.View(), work, cc);
    }
    else
    {
        CMakeForm(prefix.View(), consumer_source.View(), work, cmake);
    }
    vse::out::Print("install_consumer: %.*s ok\n", static_cast<int>(form.Length()), form.Data());
    return 0;
}
