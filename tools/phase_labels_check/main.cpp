// phase_labels_check: fails, naming the tests, if any test lacks a `phaseN` label or has more than one, and checks the
// phase map (tests/phases.txt) against the build. A C++ program since Phase 29 Day 530 (it was
// tests/phase_labels/check.cmake, run with cmake -P; the two gave the same report on the build and on every fixture
// before the script was deleted).
//
//   phase_labels_check --module-map <tests/module_map.txt> --root <tree>
//       every path a line of the module map names exists, and every tracked file is covered by a line (the file itself
//       or a directory above it), so `--affected` can tell which phases a change touches.
//   phase_labels_check --map <tests/phases.txt> (--ctest <ctest> --build-dir <dir> | --listing <file>)
//       [--check-flavors --platform linux|windows|macos [--built-flavors plain,asan,...]] [--check-unused]
//       [--current-phase-file <file> [--side-phases-file <file>]]
//
// The tests come from `ctest -N -V` of a CMake build, or from a listing file (the lines of `vsebuild test --list`: a
// name, a tab, the labels joined by `;`). --check-flavors checks that each phase has tests in exactly the sanitizer
// flavors its `flavors` line lists for the platform (a `flavors <phase> <platform>: <list>` line applies on that
// platform only, an unqualified line everywhere else, a phase whose lines all name other platforms must have no tests
// here); --built-flavors names the flavors this configuration builds (a flavor it cannot build is not demanded).
// --check-unused also fails on a map line that matches no test or file. The current phase file (with the side phases
// file) fails on a map phase above the current phase that is not a side phase.
//
// Exit status: 0 passes; 1 problems; 2 an input could not be read; 64 wrong arguments.
#include "tool_test.h"

#include "cstr/format.h"
#include "log/output.h"
#include "os/command_line.h"
#include "test/phase_map.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using vse::usize;

struct TestInfo
{
    Text number = vsebuild::MakeText("");
    Text name = vsebuild::MakeText("");
    List<Text> labels;
};

int Usage(StringView detail)
{
    vse::out::PrintError(
        "phase_labels_check: %.*s\nusage: phase_labels_check --map <file> (--ctest <ctest> --build-dir <dir> | "
        "--listing <file>) [--check-flavors --platform <p> [--built-flavors <list>]] [--check-unused] "
        "[--current-phase-file <file> [--side-phases-file <file>]]\n",
        static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

bool IsNumber(StringView text)
{
    if (text.Length() == 0)
    {
        return false;
    }
    for (usize i = 0; i < text.Length(); ++i)
    {
        if (text[i] < '0' || text[i] > '9')
        {
            return false;
        }
    }
    return true;
}

usize ToNumber(StringView text)
{
    usize value = 0;
    for (usize i = 0; i < text.Length(); ++i)
    {
        value = value * 10 + static_cast<usize>(text[i] - '0');
    }
    return value;
}

bool HasLabel(const List<Text>& labels, StringView label)
{
    for (const Text& l : labels)
    {
        if (l.View() == label)
        {
            return true;
        }
    }
    return false;
}

Text WithoutComment(StringView line)
{
    const usize hash = line.IndexOf('#');
    return vsebuild::MakeText(hash == line.Length() ? line : line.Substring(0, hash));
}

// `ctest -N -V`: "Test #N: name" lines, each after its "Labels: a b" line (which comes first in the verbose listing).
bool ReadCtest(StringView ctest, StringView build_dir, List<TestInfo>* tests, List<Text>* unbuilt, Text* error)
{
    List<Text> args;
    args.Push(vsebuild::MakeText("--test-dir"));
    args.Push(vsebuild::MakeText(build_dir));
    args.Push(vsebuild::MakeText("-N"));
    args.Push(vsebuild::MakeText("-V"));
    const gates::ToolRun run = gates::RunTool(ctest, args);
    if (run.code != 0)
    {
        *error = vsebuild::Concat({"ctest -N -V failed: ", run.output.View()});
        return false;
    }
    List<StringView> lines;
    gates::Lines(run.output.View(), &lines);
    List<Text> pending;
    for (const StringView line : lines)
    {
        if (line.StartsWith("Labels: "))
        {
            pending = List<Text>();
            List<StringView> parts;
            gates::Split(line.Substring(8), ' ', &parts);
            for (const StringView p : parts)
            {
                if (p.Length() > 0)
                {
                    pending.Push(vsebuild::MakeText(p));
                }
            }
            continue;
        }
        usize i = 0;
        while (i < line.Length() && line[i] == ' ')
        {
            ++i;
        }
        const StringView rest = line.Substring(i);
        if (!rest.StartsWith("Test "))
        {
            continue;
        }
        usize j = 5;
        while (j < rest.Length() && rest[j] == ' ')
        {
            ++j;
        }
        if (j >= rest.Length() || rest[j] != '#')
        {
            continue;
        }
        usize k = j + 1;
        while (k < rest.Length() && rest[k] >= '0' && rest[k] <= '9')
        {
            ++k;
        }
        if (k == j + 1 || rest.Substring(k).StartsWith(": ") == false)
        {
            continue;
        }
        const StringView number = rest.Substring(j + 1, k - j - 1);
        const StringView name = rest.Substring(k + 2);
        // Catch2's stand-in for a sanitizer flavor's executable that was never built: not a test; the flavor is not
        // built here.
        const usize at = name.Find("_NOT_BUILT");
        if (at != name.Length() && (name.Find("_asan") != name.Length() || name.Find("_tsan") != name.Length()))
        {
            unbuilt->Push(vsebuild::MakeText(name.Find("_asan") != name.Length() ? "asan" : "tsan"));
            pending = List<Text>();
            continue;
        }
        TestInfo info;
        info.number = vsebuild::MakeText(number);
        info.name = vsebuild::MakeText(name);
        info.labels = static_cast<List<Text>&&>(pending);
        pending = List<Text>();
        tests->Push(static_cast<TestInfo&&>(info));
    }
    return true;
}

bool ReadListing(StringView path, List<TestInfo>* tests, Text* error)
{
    Text text = vsebuild::MakeText("");
    if (!gates::ReadTextAt(path, &text))
    {
        *error = vsebuild::Concat({"cannot read ", path});
        return false;
    }
    List<StringView> lines;
    gates::Lines(text.View(), &lines);
    usize n = 0;
    for (const StringView line : lines)
    {
        if (line.Length() == 0)
        {
            continue;
        }
        ++n;
        const usize tab = line.IndexOf('\t');
        TestInfo info;
        char number[24];
        vse::FormatTo(number, sizeof(number), "%zu", n);
        info.number = vsebuild::MakeText(number);
        info.name = vsebuild::MakeText(tab == line.Length() ? line : line.Substring(0, tab));
        if (tab != line.Length())
        {
            List<StringView> parts;
            gates::Split(line.Substring(tab + 1), ';', &parts);
            for (const StringView p : parts)
            {
                if (p.Length() > 0)
                {
                    info.labels.Push(vsebuild::MakeText(p));
                }
            }
        }
        tests->Push(static_cast<TestInfo&&>(info));
    }
    return true;
}

struct MapLine
{
    bool test = false;
    bool optional = false;
    Text pattern = vsebuild::MakeText("");
    usize phase = 0;
};

Text PhaseLabel(usize phase)
{
    char text[32];
    vse::FormatTo(text, sizeof(text), "phase%zu", phase);
    return vsebuild::MakeText(text);
}

Text Count(usize n)
{
    char text[24];
    vse::FormatTo(text, sizeof(text), "%zu", n);
    return vsebuild::MakeText(text);
}

// Does any path match `pattern` followed by anything (file(GLOB root/pattern*)): the segments are matched directory by
// directory.
bool AnyPathMatches(StringView root, StringView prefix, StringView pattern)
{
    const usize slash = pattern.IndexOf('/');
    const bool last = slash == pattern.Length();
    const StringView segment = last ? pattern : pattern.Substring(0, slash);
    const Text directory = vsebuild::Concat({root, prefix.Length() > 0 ? "/" : "", prefix});
    for (const Text& name : gates::ListNames(directory.View()))
    {
        if (last)
        {
            if (vsebuild::GlobMatches(vsebuild::Concat({segment, "*"}).View(), name.View(), true))
            {
                return true;
            }
        }
        else if (vsebuild::GlobMatches(segment, name.View(), true))
        {
            const Text next = prefix.Length() > 0 ? vsebuild::Concat({prefix, "/", name.View()})
                                                  : vsebuild::MakeText(name.View());
            if (AnyPathMatches(root, next.View(), pattern.Substring(slash + 1)))
            {
                return true;
            }
        }
    }
    return false;
}

// tests/module_map.txt: every named path exists, and every tracked path has a line (checked per directory, with git's
// file list).
int CheckModuleMap(StringView map_path, StringView root)
{
    Text text = vsebuild::MakeText("");
    if (!gates::ReadTextAt(map_path, &text))
    {
        vse::out::PrintError("phase_labels_check: cannot read %.*s\n", static_cast<int>(map_path.Length()),
                             map_path.Data());
        return 2;
    }
    List<Text> paths;
    List<StringView> lines;
    gates::Lines(text.View(), &lines);
    Text missing = vsebuild::MakeText("");
    for (const StringView raw : lines)
    {
        const Text no_comment = WithoutComment(raw);
        const StringView l = gates::Strip(no_comment.View());
        if (l.Length() == 0)
        {
            continue;
        }
        usize end = 0;
        while (end < l.Length() && l[end] != ' ' && l[end] != '\t')
        {
            ++end;
        }
        paths.Push(vsebuild::MakeText(l.Substring(0, end)));
        if (!gates::PathExists(vsebuild::Concat({root, "/", l.Substring(0, end)}).View()))
        {
            missing.Append(vsebuild::Concat({"  ", l.Substring(0, end), "\n"}).View());
        }
    }
    if (missing.Length() > 0)
    {
        vse::out::PrintError("tests/module_map.txt names paths that do not exist:\n%s", missing.CStr());
        return 1;
    }
    // The other direction: a tracked file the map does not cover. The build system and the vendored code are decided
    // before the map.
    List<Text> args;
    args.Push(vsebuild::MakeText("-C"));
    args.Push(vsebuild::MakeText(root));
    args.Push(vsebuild::MakeText("ls-files"));
    const gates::ToolRun git = gates::RunTool("git", args, true);
    if (git.code != 0 || !gates::PathExists(vsebuild::Concat({root, "/.git"}).View()))
    {
        vse::out::Print("module map: the paths exist (no git file list here)\n");
        return 0;
    }
    List<StringView> files;
    gates::Lines(git.output.View(), &files);
    List<Text> checked;
    Text unmapped = vsebuild::MakeText("");
    for (const StringView file : files)
    {
        const usize slash = file.LastIndexOf('/');
        const StringView name = slash == file.Length() ? file : file.Substring(slash + 1);
        if (file.Length() == 0 || name == ".gitkeep" || name == "CMakeLists.txt" || file.StartsWith("cmake/") ||
            file.StartsWith("third_party/") || file == "CMakePresets.json")
        {
            continue;
        }
        const StringView key = slash == file.Length() ? file : file.Substring(0, slash);
        if (HasLabel(checked, key))
        {
            continue;
        }
        checked.Push(vsebuild::MakeText(key));
        bool covered = false;
        for (const Text& p : paths)
        {
            covered = covered || file == p.View() ||
                      (file.StartsWith(p.View()) && file.Length() > p.Length() && file[p.Length()] == '/');
        }
        if (!covered)
        {
            unmapped.Append(vsebuild::Concat({"  ", key, "\n"}).View());
        }
    }
    if (unmapped.Length() > 0)
    {
        vse::out::PrintError(
            "these tracked paths have no line in tests/module_map.txt, so a scoped run could not tell which phases a "
            "change in them touches (add a line: the path, then the phases whose tests exercise it, or - for "
            "none):\n%s",
            unmapped.CStr());
        return 1;
    }
    vse::out::Print("module map: every path exists and every tracked path has a line\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"map", true},
                                                         {"ctest", true},
                                                         {"build-dir", true},
                                                         {"listing", true},
                                                         {"check-flavors", false},
                                                         {"platform", true},
                                                         {"built-flavors", true},
                                                         {"check-unused", false},
                                                         {"current-phase-file", true},
                                                         {"side-phases-file", true},
                                                         {"module-map", true},
                                                         {"root", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 12));
    StringView map_path;
    StringView ctest;
    StringView build_dir;
    StringView listing;
    StringView platform;
    StringView built_text;
    StringView current_file;
    StringView side_file;
    StringView module_map;
    StringView tree_root;
    if (line.Ok() && line.TryGetOption("module-map", module_map))
    {
        if (!line.TryGetOption("root", tree_root))
        {
            return Usage("--module-map needs --root");
        }
        return CheckModuleMap(module_map, tree_root);
    }
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("map", map_path))
    {
        return Usage(line.Ok() ? StringView("--map is required, and nothing else") : line.Error());
    }
    line.TryGetOption("ctest", ctest);
    line.TryGetOption("build-dir", build_dir);
    line.TryGetOption("listing", listing);
    line.TryGetOption("platform", platform);
    line.TryGetOption("built-flavors", built_text);
    line.TryGetOption("current-phase-file", current_file);
    line.TryGetOption("side-phases-file", side_file);
    const bool check_flavors = line.HasFlag("check-flavors");
    const bool check_unused = line.HasFlag("check-unused");
    if ((listing.Length() == 0) == (ctest.Length() == 0 || build_dir.Length() == 0))
    {
        return Usage("name either --listing, or --ctest with --build-dir");
    }

    List<TestInfo> tests;
    List<Text> unbuilt;
    Text error = vsebuild::MakeText("");
    if (listing.Length() > 0 ? !ReadListing(listing, &tests, &error)
                             : !ReadCtest(ctest, build_dir, &tests, &unbuilt, &error))
    {
        vse::out::PrintError("phase_labels_check: %s\n", error.CStr());
        return 2;
    }
    const Text source = listing.Length() > 0 ? vsebuild::MakeText(listing) : vsebuild::MakeText(build_dir);

    Text map_text = vsebuild::MakeText("");
    if (!gates::ReadTextAt(map_path, &map_text))
    {
        vse::out::PrintError("phase_labels_check: cannot read %.*s\n", static_cast<int>(map_path.Length()),
                             map_path.Data());
        return 2;
    }
    // The map's pattern lines (not the `flavors` lines), in order.
    List<MapLine> map;
    List<StringView> map_lines;
    gates::Lines(map_text.View(), &map_lines);
    for (const StringView raw : map_lines)
    {
        const Text no_comment = WithoutComment(raw);
        const StringView text = gates::Strip(no_comment.View());
        if (text.Length() == 0 || text.StartsWith("flavors ") || text.StartsWith("flavors\t"))
        {
            continue;
        }
        usize split = 0;
        while (split < text.Length() && text[split] != ' ' && text[split] != '\t')
        {
            ++split;
        }
        const StringView phase = gates::Strip(text.Substring(split));
        if (split == text.Length() || !IsNumber(phase))
        {
            vse::out::PrintError("%.*s: cannot read the line '%.*s' (want '<pattern>  <phase>')\n",
                                 static_cast<int>(map_path.Length()), map_path.Data(), static_cast<int>(text.Length()),
                                 text.Data());
            return 2;
        }
        MapLine entry;
        StringView pattern = text.Substring(0, split);
        if (pattern.StartsWith("testopt:"))
        {
            entry.test = true;
            entry.optional = true;
            pattern = pattern.Substring(8);
        }
        else if (pattern.StartsWith("test:"))
        {
            entry.test = true;
            pattern = pattern.Substring(5);
        }
        entry.pattern = vsebuild::MakeText(pattern);
        entry.phase = ToNumber(phase);
        map.Push(static_cast<MapLine&&>(entry));
    }
    // The phase labels in the map's order, without repeats.
    List<Text> phases;
    List<usize> phase_numbers;
    for (const MapLine& m : map)
    {
        const Text label = PhaseLabel(m.phase);
        if (!HasLabel(phases, label.View()))
        {
            phases.Push(vsebuild::MakeText(label.View()));
            phase_numbers.Push(m.phase);
        }
    }

    if (tests.Size() == 0)
    {
        vse::out::PrintError("phase_labels_check: no tests found in %s\n", source.CStr());
        return 1;
    }

    Text problems = vsebuild::MakeText("");
    usize labeled = 0;
    usize known = 0;
    // count[phase index][flavor: 0 plain, 1 asan, 2 tsan]
    List<usize> counts;
    for (usize i = 0; i < phases.Size() * 3; ++i)
    {
        counts.Push(0);
    }
    for (const TestInfo& t : tests)
    {
        bool any_phase = false;
        usize flavor = 0;
        for (const Text& l : t.labels)
        {
            any_phase = any_phase || l.View().StartsWith("phase");
            if (l.View() == "asan")
            {
                flavor = 1;
            }
            if (l.View() == "tsan")
            {
                flavor = 2;
            }
        }
        const Text entry = vsebuild::Concat({t.number.View(), ": ", t.name.View()});
        if (!any_phase)
        {
            problems.Append(vsebuild::Concat({"  no phase label: ", entry.View(), "\n"}).View());
            continue;
        }
        ++labeled;
        StringView first;
        bool have_first = false;
        for (usize p = 0; p < phases.Size(); ++p)
        {
            if (!HasLabel(t.labels, phases[p].View()))
            {
                continue;
            }
            if (!have_first)
            {
                have_first = true;
                first = phases[p].View();
                ++known;
                ++counts[p * 3 + flavor];
            }
            else
            {
                problems.Append(vsebuild::Concat(
                                    {"  more than one phase label: ", entry.View(), " (also ", phases[p].View(), ")\n"})
                                    .View());
            }
        }
    }
    if (labeled != known)
    {
        problems.Append(vsebuild::Concat({"  ", Count(labeled).View(), " tests carry a phase label but only ",
                                          Count(known).View(), " carry one the map defines\n"})
                            .View());
    }

    if (check_flavors)
    {
        if (platform != "linux" && platform != "windows" && platform != "macos")
        {
            vse::out::PrintError(
                "phase_labels_check: --check-flavors needs --platform linux, windows or macos (got '%.*s')\n",
                static_cast<int>(platform.Length()), platform.Data());
            return 64;
        }
        List<Text> built;
        List<StringView> built_parts;
        gates::Split(built_text.Length() > 0 ? built_text : StringView("plain,asan,tsan"), ',', &built_parts);
        for (const StringView b : built_parts)
        {
            bool is_unbuilt = HasLabel(unbuilt, b);
            if (!is_unbuilt)
            {
                built.Push(vsebuild::MakeText(b));
            }
        }
        // Per phase label: the flavors of the line for this platform, else the unqualified one; elsewhere-only means
        // none.
        List<Text> here_label;
        List<Text> here_list;
        List<Text> any_label;
        List<Text> any_list;
        List<Text> elsewhere_label;
        List<Text> keys;
        for (const StringView raw : map_lines)
        {
            const Text no_comment = WithoutComment(raw);
            const StringView text = no_comment.View();
            if (!(text.StartsWith("flavors ") || text.StartsWith("flavors\t")))
            {
                continue;
            }
            // flavors <phase> [<platform>:] <list>|none
            usize i = 7;
            while (i < text.Length() && (text[i] == ' ' || text[i] == '\t'))
            {
                ++i;
            }
            usize j = i;
            while (j < text.Length() && text[j] >= '0' && text[j] <= '9')
            {
                ++j;
            }
            bool ok = j > i && j < text.Length() && (text[j] == ' ' || text[j] == '\t');
            StringView platform_name;
            StringView listed;
            if (ok)
            {
                StringView rest = gates::Strip(text.Substring(j));
                const usize colon = rest.IndexOf(':');
                if (colon != rest.Length())
                {
                    platform_name = rest.Substring(0, colon);
                    for (usize c = 0; c < platform_name.Length(); ++c)
                    {
                        ok = ok && platform_name[c] >= 'a' && platform_name[c] <= 'z';
                    }
                    ok = ok && platform_name.Length() > 0;
                    rest = gates::Strip(rest.Substring(colon + 1));
                }
                listed = rest;
                if (listed != "none")
                {
                    List<StringView> parts;
                    gates::Split(listed, ',', &parts);
                    for (const StringView p : parts)
                    {
                        ok = ok && (p == "plain" || p == "asan" || p == "tsan");
                    }
                }
            }
            if (!ok)
            {
                problems.Append(
                    vsebuild::Concat({"  cannot read the map line '", text,
                                      "' (want 'flavors <phase> [<platform>:] plain,asan,tsan' or '... none')\n"})
                        .View());
                continue;
            }
            const Text label = PhaseLabel(ToNumber(text.Substring(i, j - i)));
            if (platform_name.Length() > 0 && platform_name != "linux" && platform_name != "windows" &&
                platform_name != "macos")
            {
                problems.Append(vsebuild::Concat({"  the map line '", text, "' names the platform '", platform_name,
                                                  "' (want linux, windows or macos)\n"})
                                    .View());
                continue;
            }
            const Text key = vsebuild::Concat({label.View(), ":", platform_name});
            if (HasLabel(keys, key.View()))
            {
                problems.Append(
                    platform_name.Length() == 0
                        ? vsebuild::Concat({"  two 'flavors' lines for ", label.View(), "\n"}).View()
                        : vsebuild::Concat({"  two 'flavors' lines for ", label.View(), " on ", platform_name, "\n"})
                              .View());
            }
            keys.Push(vsebuild::MakeText(key.View()));
            if (!HasLabel(phases, label.View()))
            {
                problems.Append(
                    vsebuild::Concat({"  'flavors' line for ", label.View(), ", which has no lines in the map\n"})
                        .View());
            }
            const Text stored = listed == "none" ? vsebuild::MakeText("-") : vsebuild::MakeText(listed);
            if (platform_name.Length() == 0)
            {
                any_label.Push(vsebuild::MakeText(label.View()));
                any_list.Push(vsebuild::MakeText(stored.View()));
            }
            else if (platform_name == platform)
            {
                here_label.Push(vsebuild::MakeText(label.View()));
                here_list.Push(vsebuild::MakeText(stored.View()));
            }
            else
            {
                elsewhere_label.Push(vsebuild::MakeText(label.View()));
            }
        }
        for (usize p = 0; p < phases.Size(); ++p)
        {
            const StringView label = phases[p].View();
            StringView want;
            bool defined = false;
            for (usize i = 0; i < here_label.Size(); ++i)
            {
                if (here_label[i].View() == label)
                {
                    want = here_list[i].View();
                    defined = true;
                }
            }
            for (usize i = 0; i < any_label.Size() && !defined; ++i)
            {
                if (any_label[i].View() == label)
                {
                    want = any_list[i].View();
                    defined = true;
                }
            }
            if (!defined && HasLabel(elsewhere_label, label))
            {
                want = "";  // the phase's tests exist only on other platforms
            }
            else if (!defined)
            {
                problems.Append(vsebuild::Concat({"  no 'flavors' line in the map for ", label, "\n"}).View());
                continue;
            }
            List<StringView> wanted;
            gates::Split(want, ',', &wanted);
            static const char* const kFlavors[] = {"plain", "asan", "tsan"};
            for (usize f = 0; f < 3; ++f)
            {
                if (!HasLabel(built, kFlavors[f]))
                {
                    continue;
                }
                bool listed_here = false;
                for (const StringView w : wanted)
                {
                    listed_here = listed_here || w == kFlavors[f];
                }
                const usize n = counts[p * 3 + f];
                if (listed_here && n == 0)
                {
                    problems.Append(vsebuild::Concat({"  ", label, " has no ", kFlavors[f],
                                                      " tests, but the map lists that flavor\n"})
                                        .View());
                }
                else if (!listed_here && n > 0)
                {
                    problems.Append(vsebuild::Concat({"  ", label, " has ", Count(n).View(), " ", kFlavors[f],
                                                      " tests, but the map does not list that flavor\n"})
                                        .View());
                }
            }
        }
    }

    if (check_unused)
    {
        // The root: the directory above the map's directory.
        const usize last = map_path.LastIndexOf('/');
        StringView dir = last == map_path.Length() ? StringView(".") : map_path.Substring(0, last);
        const usize up = dir.LastIndexOf('/');
        const Text root = vsebuild::MakeText(up == dir.Length() ? StringView(".") : dir.Substring(0, up));
        for (const MapLine& m : map)
        {
            bool used = m.optional;
            if (!used && m.test)
            {
                for (const TestInfo& t : tests)
                {
                    used = used || vsebuild::GlobMatches(m.pattern.View(), t.name.View(), false);
                }
            }
            else if (!used)
            {
                const StringView pattern = m.pattern.View();
                used = AnyPathMatches(root.View(), "",
                                      pattern.EndsWith("/") ? pattern.Substring(0, pattern.Length() - 1) : pattern);
            }
            if (!used)
            {
                problems.Append(vsebuild::Concat({"  unused line in the map: ", m.pattern.View(), "\n"}).View());
            }
        }
    }

    if (current_file.Length() > 0)
    {
        Text current = vsebuild::MakeText("");
        StringView current_number;
        if (gates::ReadTextAt(current_file, &current))
        {
            List<StringView> lines;
            gates::Lines(current.View(), &lines);
            for (const StringView l : lines)
            {
                const StringView s = gates::Strip(l);
                if (s.Length() > 0 && s[0] != '#')
                {
                    current_number = s;
                    break;
                }
            }
        }
        if (!IsNumber(current_number))
        {
            problems.Append(
                vsebuild::Concat({"  ", current_file, ": '", current_number,
                                  "' is not a phase number (the file is missing, empty or holds something else)\n"})
                    .View());
        }
        else
        {
            const usize now = ToNumber(current_number);
            List<usize> side;
            Text side_text = vsebuild::MakeText("");
            if (side_file.Length() > 0 && gates::ReadTextAt(side_file, &side_text))
            {
                List<StringView> lines;
                gates::Lines(side_text.View(), &lines);
                for (const StringView l : lines)
                {
                    const Text nc = WithoutComment(l);
                    const StringView s = gates::Strip(nc.View());
                    if (s.Length() == 0)
                    {
                        continue;
                    }
                    if (!IsNumber(s))
                    {
                        problems.Append(
                            vsebuild::Concat({"  ", side_file, ": '", s, "' is not a phase number\n"}).View());
                        continue;
                    }
                    side.Push(ToNumber(s));
                }
            }
            // A side phase is above the current one and has lines in the map; an entry that is neither is stale.
            for (const usize n : side)
            {
                bool in_map = false;
                for (const usize p : phase_numbers)
                {
                    in_map = in_map || p == n;
                }
                if (n <= now)
                {
                    problems.Append(vsebuild::Concat({"  ", side_file, ": side phase ", Count(n).View(),
                                                      " is not above the current phase ", Count(now).View(),
                                                      " (remove the line when a side phase closes)\n"})
                                        .View());
                }
                else if (!in_map)
                {
                    problems.Append(vsebuild::Concat({"  ", side_file, ": side phase ", Count(n).View(),
                                                      " has no lines in the map (a mistyped number?)\n"})
                                        .View());
                }
            }
            for (const usize n : phase_numbers)
            {
                bool is_side = false;
                for (const usize s : side)
                {
                    is_side = is_side || s == n;
                }
                if (n > now && !is_side)
                {
                    problems.Append(vsebuild::Concat({"  phase", Count(n).View(), " is above the current phase ",
                                                      Count(now).View(), " and is not a side phase (SIDE_PHASES)\n"})
                                        .View());
                }
            }
        }
    }

    if (problems.Length() > 0)
    {
        vse::out::PrintError("%s: every test must have exactly one phase label (tests/phases.txt):\n%s", source.CStr(),
                             problems.CStr());
        return 1;
    }
    vse::out::Print("%zu tests, each with exactly one phase label\n", tests.Size());
    return 0;
}
