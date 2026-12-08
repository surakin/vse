#include "compare/compare.h"

#include "algorithm.h"
#include "containers/hash_map.h"
#include "io/directory.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::usize;

bool IsShellBlank(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

StringView LastSegment(StringView path)
{
    usize start = 0;
    for (usize i = 0; i < path.Length(); ++i)
    {
        if (path[i] == '/' || path[i] == '\\')
        {
            start = i + 1;
        }
    }
    return path.Substring(start);
}

bool IsAbsolutePath(StringView path)
{
    return (path.Length() > 0 && (path[0] == '/' || path[0] == '\\')) ||
           (path.Length() > 2 && path[1] == ':' && (path[2] == '/' || path[2] == '\\'));
}

// A path with `\` turned into `/` and its `.` and `..` segments folded (a `..` above an absolute root is dropped).
Text FoldPath(StringView path)
{
    const Text norm = NormalizePath(path);
    const StringView v = norm.View();
    const bool absolute = v.Length() > 0 && v[0] == '/';
    List<StringView> parts;
    usize i = 0;
    while (i <= v.Length())
    {
        usize j = i;
        while (j < v.Length() && v[j] != '/')
        {
            ++j;
        }
        const StringView segment = v.Substring(i, j - i);
        if (segment.Length() == 0 || segment == StringView("."))
        {
        }
        else if (segment == StringView(".."))
        {
            if (parts.Size() > 0 && !(parts[parts.Size() - 1] == StringView("..")))
            {
                parts.Pop();
            }
            else if (!absolute)
            {
                parts.Push(segment);
            }
        }
        else
        {
            parts.Push(segment);
        }
        i = j + 1;
    }
    Text out = MakeText(absolute ? "/" : "");
    for (usize k = 0; k < parts.Size(); ++k)
    {
        if (k > 0)
        {
            out.Append('/');
        }
        out.Append(parts[k]);
    }
    if (out.Length() == 0)
    {
        out.Append('.');
    }
    return out;
}

Text AbsoluteIn(StringView path, StringView directory)
{
    return IsAbsolutePath(path) ? FoldPath(path) : FoldPath(View(JoinPath(directory, path)));
}

bool EqualsIgnoringCase(StringView a, StringView b)
{
    if (a.Length() != b.Length())
    {
        return false;
    }
    for (usize i = 0; i < a.Length(); ++i)
    {
        char x = a[i];
        char y = b[i];
        x = (x >= 'A' && x <= 'Z') ? static_cast<char>(x - 'A' + 'a') : x;
        y = (y >= 'A' && y <= 'Z') ? static_cast<char>(y - 'A' + 'a') : y;
        if (x != y)
        {
            return false;
        }
    }
    return true;
}

// A program's name without its directory, `.exe` and a version suffix (`/usr/bin/clang++-18` is `clang++`).
Text ToolName(StringView program)
{
    StringView name = LastSegment(program);
    if (name.Length() > 4 && EqualsIgnoringCase(name.Substring(name.Length() - 4), ".exe"))
    {
        name = name.Substring(0, name.Length() - 4);
    }
    usize end = name.Length();
    while (end > 0 && ((name[end - 1] >= '0' && name[end - 1] <= '9') || name[end - 1] == '.'))
    {
        --end;
    }
    if (end > 0 && end < name.Length() && name[end - 1] == '-')
    {
        name = name.Substring(0, end - 1);
    }
    return MakeText(name);
}

bool IsArchiver(StringView name)
{
    return name == StringView("ar") || name == StringView("llvm-ar") || name == StringView("gcc-ar") ||
           name == StringView("lib") || name == StringView("llvm-lib") || name == StringView("libtool");
}

bool IsCompilerOrLinker(StringView name)
{
    for (const char* known :
         {"clang", "clang++", "gcc", "g++", "cc", "c++", "cl", "clang-cl", "link", "lld-link", "ld"})
    {
        if (name == StringView(known) || name.EndsWith(View(Concat({"-", known}))))
        {
            return true;
        }
    }
    return false;
}

bool HasExtension(StringView path, StringView extension)
{
    return path.Length() > extension.Length() && path.EndsWith(extension);
}

bool IsSourceFile(StringView path)
{
    for (const char* e : {".c", ".cc", ".cpp", ".cxx", ".m", ".mm", ".S", ".s", ".asm"})
    {
        if (HasExtension(path, e))
        {
            return true;
        }
    }
    return false;
}

bool IsObjectFile(StringView path)
{
    return HasExtension(path, ".o") || HasExtension(path, ".obj");
}

bool IsLibraryFile(StringView path)
{
    return HasExtension(path, ".a") || HasExtension(path, ".lib") || HasExtension(path, ".so") ||
           HasExtension(path, ".dylib") || HasExtension(path, ".tbd") || LastSegment(path).Contains(".so.");
}

// The words of every command of a text (a response file: blank-separated, quoted like a shell's words).
void SplitResponseWords(StringView text, QuoteStyle style, List<Text>* out)
{
    List<List<Text>> commands;
    SplitShellLine(text, &commands, style);
    for (List<Text>& c : commands)
    {
        for (Text& w : c)
        {
            out->Push(vse::Move(w));
        }
    }
}

// A word that starts with `@` and is a dynamic loader path (macOS: `-install_name @rpath/libx.dylib`), not a response
// file.
bool IsLoaderPath(StringView word)
{
    return word.StartsWith("@rpath/") || word.StartsWith("@loader_path/") || word.StartsWith("@executable_path/");
}

// Copies a command with each `@file` replaced by the file's words (read by `read`); false when one cannot be read.
template <typename Read>
bool ExpandResponseFiles(const List<Text>& command, QuoteStyle style, Read read, List<Text>* out, Text* missing)
{
    for (const Text& word : command)
    {
        if (word.Length() > 1 && word.View()[0] == '@' && !IsLoaderPath(word.View()))
        {
            Text text = MakeText("");
            if (!read(word.View().Substring(1), &text))
            {
                *missing = MakeText(word.View().Substring(1));
                return false;
            }
            SplitResponseWords(text, style, out);
        }
        else
        {
            out->Push(MakeText(word));
        }
    }
    return true;
}

// The value of an option written `-o value` or `-ovalue`; empty when absent.
Text OptionValue(const List<Text>& arguments, StringView option)
{
    for (usize i = 1; i < arguments.Size(); ++i)
    {
        const StringView a = arguments[i];
        if (a == option && i + 1 < arguments.Size())
        {
            return MakeText(arguments[i + 1]);
        }
        // `/OUT:` and `/out:` are one option to lib.exe and link.exe; cl's `/Fo` is written one way.
        if (option.StartsWith("/") && a.Length() > option.Length() &&
            EqualsIgnoringCase(a.Substring(0, option.Length()), option))
        {
            return MakeText(a.Substring(option.Length()));
        }
    }
    return MakeText("");
}

bool HasArgument(const List<Text>& arguments, StringView a)
{
    for (usize i = 1; i < arguments.Size(); ++i)
    {
        if (arguments[i].View() == a)
        {
            return true;
        }
    }
    return false;
}

// Turns the build trees and the root inside a word into `${build}` and `${source}`.
class PathMapper
{
public:
    explicit PathMapper(const ComparePaths& paths)
    {
        // Longest first: the build trees are usually under the root.
        Add(paths.cmake_build, "${build}");
        Add(paths.our_build, "${build}");
        Add(paths.root, "${source}");
        vse::Sort(vse::Span<Prefix>(prefixes_.Data(), prefixes_.Size()),
                  [](const Prefix& a, const Prefix& b) { return a.from.Length() > b.from.Length(); });
    }

    Text Map(StringView word) const
    {
        Text out = MakeText("");
        usize i = 0;
        while (i < word.Length())
        {
            bool replaced = false;
            for (const Prefix& p : prefixes_)
            {
                const StringView rest = word.Substring(i);
                if (rest.StartsWith(p.from) &&
                    (rest.Length() == p.from.Length() || rest[p.from.Length()] == '/' || rest[p.from.Length()] == '\\'))
                {
                    out.Append(p.to);
                    i += p.from.Length();
                    replaced = true;
                    break;
                }
            }
            if (!replaced)
            {
                out.Append(word[i]);
                ++i;
            }
        }
        return out;
    }

    // A source's name: relative to the root, or `${build}/...` for a generated one.
    Text SourceKey(StringView absolute) const
    {
        const Text folded = FoldPath(absolute);
        const Text mapped = Map(folded);
        if (mapped.View().StartsWith("${source}/"))
        {
            return MakeText(mapped.View().Substring(10));
        }
        return MakeText(mapped);
    }

private:
    struct Prefix
    {
        Text from = MakeText("");
        Text to = MakeText("");
    };

    void Add(StringView from, StringView to)
    {
        if (from.Length() > 0)
        {
            prefixes_.Push(Prefix{FoldPath(from), MakeText(to)});
        }
    }

    List<Prefix> prefixes_;
};

void SortTexts(List<Text>* list)
{
    vse::Sort(vse::Span<Text>(list->Data(), list->Size()),
              [](const Text& a, const Text& b) { return a.View() < b.View(); });
}

List<Text> CopyList(const List<Text>& from)
{
    List<Text> out;
    for (const Text& t : from)
    {
        out.Push(MakeText(t));
    }
    return out;
}

bool EqualLists(const List<Text>& a, const List<Text>& b)
{
    if (a.Size() != b.Size())
    {
        return false;
    }
    for (usize i = 0; i < a.Size(); ++i)
    {
        if (!(a[i].View() == b[i].View()))
        {
            return false;
        }
    }
    return true;
}

// The items of two sorted lists that only one of them has (as multisets).
void SortedDifference(const List<Text>& a, const List<Text>& b, List<Text>* only_a, List<Text>* only_b)
{
    usize i = 0;
    usize k = 0;
    while (i < a.Size() || k < b.Size())
    {
        if (k == b.Size() || (i < a.Size() && a[i].View() < b[k].View()))
        {
            only_a->Push(MakeText(a[i++]));
        }
        else if (i == a.Size() || b[k].View() < a[i].View())
        {
            only_b->Push(MakeText(b[k++]));
        }
        else
        {
            ++i;
            ++k;
        }
    }
}

// Whether a clang-cl option (without its leading `-` or `/`) is one of cl's, which clang-cl reads with either: the
// uppercase ones (`MDd`, `TP`, `Zi`, `EHs-c-`, `O2`) but clang's `-W...` and `-X...`, and the lowercase ones cl has.
bool IsClStyleOption(StringView o)
{
    if (o.Length() == 0)
    {
        return false;
    }
    if (o[0] >= 'A' && o[0] <= 'Z')
    {
        return o[0] != 'W' && o[0] != 'X';
    }
    if (o == StringView("w") || o == StringView("nologo") || o == StringView("utf-8") ||
        o == StringView("showIncludes"))
    {
        return true;
    }
    for (const char* prefix : {"std:", "external:", "permissive", "wd", "fp:", "clang:"})
    {
        if (o.StartsWith(prefix))
        {
            return true;
        }
    }
    return o.StartsWith("imsvc") && o.Length() > StringView("imsvc").Length();
}

void NormalizeCompile(const RawCompile& raw, StringView directory, const PathMapper& mapper, NormalCommands* out)
{
    const List<Text>& args = raw.arguments;
    if (args.Size() == 0)
    {
        return;
    }
    NormalCompile c;
    c.compiler = ToolName(args[0]);
    c.flavor = MakeText("plain");
    const bool msvc = c.compiler.View() == StringView("cl") || c.compiler.View() == StringView("clang-cl");
    auto mapped_dir = [&](StringView dir) { return mapper.Map(View(AbsoluteIn(dir, directory))); };
    for (usize i = 1; i < args.Size(); ++i)
    {
        // cl reads `-X` and `/X` as the same option, and CMake writes some of its own with a dash (`-MDd`,
        // `-std:c++20`,
        // `-external:W0`): spelled with a slash here, so the two builds compare on what they ask. clang-cl's dash
        // options include clang's own (`-fsanitize=`, `-Wno-...`), so only its cl-style ones are respelled.
        Text slashed = MakeText("");
        StringView a = args[i];
        const bool clang_cl = c.compiler.View() == StringView("clang-cl");
        if (a.Length() > 1 && a[0] == '-' && !(a == raw.input.View()) &&
            (c.compiler.View() == StringView("cl") || (clang_cl && IsClStyleOption(a.Substring(1)))))
        {
            slashed = Concat({"/", a.Substring(1)});
            a = slashed.View();
        }
        const bool has_next = i + 1 < args.Size();
        if (a == raw.input.View())
        {
            continue;
        }
        if (clang_cl && (a == StringView("--") || a == StringView("/clang:-MD") || a.StartsWith("/clang:-MF") ||
                         a.StartsWith("/clang:-MT")))
        {
            continue;  // the end of options, and CMake's dependency file (vsebuild reads /showIncludes instead)
        }
        if (clang_cl && a.StartsWith("/imsvc") && a.Length() > StringView("/imsvc").Length())
        {
            // The joined form (`-imsvcC:\dir`, clang-cl's system directory): the directory, mapped.
            c.include_dirs.Push(Concat({"-imsvc ", View(mapped_dir(a.Substring(StringView("/imsvc").Length())))}));
            continue;
        }
        if (msvc && a.StartsWith("/external:I") && a.Length() > StringView("/external:I").Length())
        {
            // The joined form (`/external:IC:\dir`, as CMake writes a SYSTEM directory): the directory, mapped.
            c.include_dirs.Push(
                Concat({"/external:I ", View(mapped_dir(a.Substring(StringView("/external:I").Length())))}));
            continue;
        }
        if (msvc && (a == StringView("/Zi") || a == StringView("/FS") || a == StringView("/external:W0")))
        {
            // CMake gives /Zi and /FS twice (its debug flags and its debug-information format) and /external:W0 twice
            // (its SYSTEM directories and the toolchain's); the second changes nothing.
            bool seen = false;
            for (const Text& o : c.options)
            {
                seen = seen || o.View() == a;
            }
            if (seen)
            {
                continue;
            }
        }
        if (a == StringView("-o") || a == StringView("-MT") || a == StringView("-MF") || a == StringView("-MQ"))
        {
            ++i;
            continue;
        }
        if (a == StringView("-c") || a == StringView("-MD") || a == StringView("-MMD") ||
            (msvc && (a == StringView("/c") || a == StringView("/showIncludes") || a.StartsWith("/Fo") ||
                      a.StartsWith("/Fd") || a.StartsWith("-Fo") || a.StartsWith("-Fd"))))
        {
            continue;
        }
        StringView define;
        bool is_define = false;
        if ((a == StringView("-D") || (msvc && a == StringView("/D"))) && has_next)
        {
            define = args[++i];
            is_define = true;
        }
        else if (a.StartsWith("-D") || (msvc && a.StartsWith("/D")))
        {
            define = a.Substring(2);
            is_define = true;
        }
        if (is_define)
        {
            if (!define.StartsWith("CMAKE_INTDIR"))
            {
                c.defines.Push(Concat({"-D", View(mapper.Map(define))}));
            }
            continue;
        }
        if ((a == StringView("-I") || (msvc && a == StringView("/I"))) && has_next)
        {
            c.include_dirs.Push(Concat({"-I", View(mapped_dir(args[++i]))}));
            continue;
        }
        if (a.StartsWith("-I") || (msvc && a.StartsWith("/I")))
        {
            c.include_dirs.Push(Concat({"-I", View(mapped_dir(a.Substring(2)))}));
            continue;
        }
        if ((a == StringView("-isystem") || a == StringView("-iquote") || a == StringView("-idirafter") ||
             a == StringView("-imsvc") || a == StringView("/external:I")) &&
            has_next)
        {
            c.include_dirs.Push(Concat({a, " ", View(mapped_dir(args[++i]))}));
            continue;
        }
        if (a == StringView("-include") && has_next)
        {
            c.options.Push(Concat({"-include ", View(mapped_dir(args[++i]))}));
            continue;
        }
        if ((a.StartsWith("-W") && !a.StartsWith("-Wl,") && !a.StartsWith("-Wa,") && !a.StartsWith("-Wp,")) ||
            (msvc && (a.StartsWith("/W") || a.StartsWith("/wd") || a.StartsWith("/we"))))
        {
            c.warnings.Push(MakeText(a));
            continue;
        }
        if (a.StartsWith("-fsanitize=") || a.StartsWith("/fsanitize="))
        {
            if (a.Contains("address"))
            {
                c.flavor = MakeText("asan");
            }
            else if (a.Contains("thread"))
            {
                c.flavor = MakeText("tsan");
            }
        }
        c.options.Push(mapper.Map(a));
    }
    SortTexts(&c.defines);
    SortTexts(&c.warnings);
    for (const Text& source : raw.sources)
    {
        NormalCompile one;
        one.source = mapper.SourceKey(source);
        one.flavor = MakeText(c.flavor);
        one.compiler = MakeText(c.compiler);
        one.defines = CopyList(c.defines);
        one.warnings = CopyList(c.warnings);
        one.include_dirs = CopyList(c.include_dirs);
        one.options = CopyList(c.options);
        out->compiles.Push(vse::Move(one));
    }
}

using IndexMap = vse::HashMap<Text, usize, vse::HeapAllocator>;

void AddSourcesOfObject(const RawCommands& raw, const IndexMap& compile_of, StringView object, const PathMapper& mapper,
                        List<Text>* sources)
{
    const usize* index = compile_of.Find(MakeText(object));
    if (index == nullptr)
    {
        sources->Push(Concat({"(object of no compile) ", View(mapper.Map(object))}));
        return;
    }
    for (const Text& s : raw.compiles[*index].sources)
    {
        sources->Push(mapper.SourceKey(s));
    }
}

// A system library once, where it first appears (a static link may name one again for the archives after it; the
// order that matters is the first).
void AddSystemLibrary(List<Text>* system, Text item)
{
    for (const Text& have : *system)
    {
        if (have.View() == item.View())
        {
            return;
        }
    }
    system->Push(vse::Move(item));
}

void NormalizeLink(const RawCommands& raw, const RawLink& link, const IndexMap& compile_of, const IndexMap& archive_of,
                   const PathMapper& mapper, NormalCommands* out)
{
    const List<Text>& args = link.arguments;
    if (args.Size() == 0)
    {
        return;
    }
    NormalLink l;
    l.name = MakeText(LastSegment(link.output));
    // A Windows program is named as on the other systems (`net_tests_asan`, not `net_tests_asan.exe`), so the listed
    // differences name it once.
    if (l.name.Length() > 4 && EqualsIgnoringCase(l.name.View().Substring(l.name.Length() - 4), ".exe"))
    {
        l.name = MakeText(l.name.View().Substring(0, l.name.Length() - 4));
    }
    l.compiler = ToolName(args[0]);
    l.flavor = MakeText("plain");
    for (usize i = 1; i < args.Size(); ++i)
    {
        const StringView a = args[i];
        const bool has_next = i + 1 < args.Size();
        if (a.StartsWith("-fsanitize=") || a.StartsWith("/fsanitize="))
        {
            if (a.Contains("address"))
            {
                l.flavor = MakeText("asan");
            }
            else if (a.Contains("thread"))
            {
                l.flavor = MakeText("tsan");
            }
        }
        if (a == StringView("-o") && has_next)
        {
            ++i;
            continue;
        }
        if ((a.Length() >= 5 && EqualsIgnoringCase(a.Substring(0, 5), "/OUT:")) ||
            (a.Length() >= 5 && EqualsIgnoringCase(a.Substring(0, 5), "/pdb:")) ||
            (a.Length() >= 8 && EqualsIgnoringCase(a.Substring(0, 8), "/implib:")) ||
            a.StartsWith("-Wl,--dependency-file") || a == StringView("-Wl,--start-group") ||
            a == StringView("-Wl,--end-group") || a == StringView("-Wl,-(") || a == StringView("-Wl,-)"))
        {
            continue;
        }
        if (a == StringView("-Xlinker") && has_next)
        {
            const StringView value = args[++i];
            if (!value.StartsWith("--dependency-file"))
            {
                l.options.Push(Concat({"-Xlinker ", View(mapper.Map(value))}));
            }
            continue;
        }
        if (a.StartsWith("-l"))
        {
            AddSystemLibrary(&l.system, MakeText(a));
            continue;
        }
        if (a == StringView("-framework") && has_next)
        {
            AddSystemLibrary(&l.system, Concat({"-framework ", args[++i]}));
            continue;
        }
        if (a.Length() > 0 && a[0] != '-' && a[0] != '/' && !a.Contains("\\") && !a.Contains("/") && IsLibraryFile(a))
        {
            // A library named without a directory (`kernel32.lib`): the linker searches its library path for it, so it
            // is a system library by its name, not a file of the build tree.
            AddSystemLibrary(&l.system, MakeText(a));
            continue;
        }
        if (a.Length() > 0 && a[0] != '-')
        {
            const Text path = AbsoluteIn(a, raw.directory);
            if (IsObjectFile(path))
            {
                AddSourcesOfObject(raw, compile_of, path, mapper, &l.sources);
                continue;
            }
            if (const usize* archive = archive_of.Find(MakeText(path)))
            {
                for (const Text& o : raw.archives[*archive].objects)
                {
                    AddSourcesOfObject(raw, compile_of, o, mapper, &l.sources);
                }
                continue;
            }
            if (IsLibraryFile(path))
            {
                AddSystemLibrary(&l.system, mapper.Map(path));
                continue;
            }
        }
        l.options.Push(mapper.Map(a));
    }
    SortTexts(&l.sources);
    List<Text> unique;
    for (Text& s : l.sources)
    {
        if (unique.Size() == 0 || !(unique[unique.Size() - 1].View() == s.View()))
        {
            unique.Push(vse::Move(s));
        }
    }
    l.sources = vse::Move(unique);
    out->links.Push(vse::Move(l));
}

// The differences found so far, each once.
class Differences
{
public:
    void Add(StringView kind, StringView subject, StringView detail)
    {
        const Text key = Concat({kind, "|", subject});
        if (usize* index = index_.Find(key))
        {
            Text& d = list_[*index].detail;
            if (!d.View().Contains(detail))
            {
                d.Append(", ");
                d.Append(detail);
            }
            return;
        }
        index_.Insert(MakeText(key), list_.Size());
        list_.Push(Difference{MakeText(kind), MakeText(subject), MakeText(detail)});
    }

    void TakeSorted(List<Difference>* out)
    {
        vse::Sort(vse::Span<Difference>(list_.Data(), list_.Size()),
                  [](const Difference& a, const Difference& b)
                  {
                      if (!(a.kind.View() == b.kind.View()))
                      {
                          return a.kind.View() < b.kind.View();
                      }
                      return a.subject.View() < b.subject.View();
                  });
        *out = vse::Move(list_);
    }

private:
    List<Difference> list_;
    IndexMap index_{vse::HeapAllocator::Default()};
};

// The flags of one side only, as `<prefix> <flag>` subjects; returns whether the two lists hold the same items.
bool AddSetDifferences(const List<Text>& ours, const List<Text>& cmake, StringView prefix, StringView detail,
                       Differences* out)
{
    List<Text> a = CopyList(ours);
    List<Text> b = CopyList(cmake);
    SortTexts(&a);
    SortTexts(&b);
    List<Text> only_ours;
    List<Text> only_cmake;
    SortedDifference(a, b, &only_ours, &only_cmake);
    for (const Text& f : only_ours)
    {
        out->Add("flag-vsebuild", View(Concat({prefix, " ", f})), detail);
    }
    for (const Text& f : only_cmake)
    {
        out->Add("flag-cmake", View(Concat({prefix, " ", f})), detail);
    }
    return only_ours.Size() == 0 && only_cmake.Size() == 0;
}

void CompareCompile(const NormalCompile& o, const NormalCompile& c, Differences* out)
{
    const StringView s = o.source;
    const StringView flavor = o.flavor;
    if (!(o.compiler.View() == c.compiler.View()))
    {
        out->Add("flag-vsebuild", View(Concat({s, " compiler=", o.compiler})), flavor);
        out->Add("flag-cmake", View(Concat({s, " compiler=", c.compiler})), flavor);
    }
    AddSetDifferences(o.defines, c.defines, s, flavor, out);
    AddSetDifferences(o.warnings, c.warnings, s, flavor, out);
    if (AddSetDifferences(o.include_dirs, c.include_dirs, s, flavor, out) &&
        !EqualLists(o.include_dirs, c.include_dirs))
    {
        out->Add("order", View(Concat({s, " include_dirs"})), flavor);
    }
    if (AddSetDifferences(o.options, c.options, s, flavor, out) && !EqualLists(o.options, c.options))
    {
        out->Add("order", View(Concat({s, " options"})), flavor);
    }
}

bool SameCompile(const NormalCompile& a, const NormalCompile& b)
{
    return a.compiler.View() == b.compiler.View() && EqualLists(a.defines, b.defines) &&
           EqualLists(a.warnings, b.warnings) && EqualLists(a.include_dirs, b.include_dirs) &&
           EqualLists(a.options, b.options);
}

void CompareLink(const NormalLink& o, const NormalLink& c, Differences* out)
{
    const StringView n = o.name;
    if (!(o.compiler.View() == c.compiler.View()))
    {
        out->Add("link-vsebuild", View(Concat({n, " compiler=", o.compiler})), "");
        out->Add("link-cmake", View(Concat({n, " compiler=", c.compiler})), "");
    }
    List<Text> only_ours;
    List<Text> only_cmake;
    SortedDifference(o.sources, c.sources, &only_ours, &only_cmake);
    for (const Text& s : only_ours)
    {
        out->Add("object-vsebuild", View(Concat({n, " ", s})), "");
    }
    for (const Text& s : only_cmake)
    {
        out->Add("object-cmake", View(Concat({n, " ", s})), "");
    }
    for (const List<Text>* pair : {&o.system, &o.options})
    {
        const List<Text>& mine = *pair;
        const List<Text>& theirs = pair == &o.system ? c.system : c.options;
        List<Text> a = CopyList(mine);
        List<Text> b = CopyList(theirs);
        SortTexts(&a);
        SortTexts(&b);
        List<Text> x;
        List<Text> y;
        SortedDifference(a, b, &x, &y);
        for (const Text& f : x)
        {
            out->Add("link-vsebuild", View(Concat({n, " ", f})), "");
        }
        for (const Text& f : y)
        {
            out->Add("link-cmake", View(Concat({n, " ", f})), "");
        }
        if (x.Size() == 0 && y.Size() == 0 && !EqualLists(mine, theirs))
        {
            out->Add("order", View(Concat({n, pair == &o.system ? " system_libs" : " link_options"})), "");
        }
    }
}

const char* const kKinds[] = {"only-cmake",   "only-vsebuild",   "flag-cmake", "flag-vsebuild", "order",
                              "object-cmake", "object-vsebuild", "link-cmake", "link-vsebuild"};

}  // namespace

namespace
{

// The Windows command line's rules (CommandLineToArgvW), with `&&` outside quotes ending a command.
void SplitWindowsLine(StringView line, List<List<Text>>* out)
{
    out->Push(List<Text>());
    Text word = MakeText("");
    bool in_word = false;
    bool quoted = false;
    auto end_word = [&]()
    {
        if (in_word)
        {
            (*out)[out->Size() - 1].Push(vse::Move(word));
            word = MakeText("");
            in_word = false;
        }
    };
    usize i = 0;
    const usize n = line.Length();
    while (i < n)
    {
        const char c = line[i];
        if (!quoted && IsShellBlank(c))
        {
            end_word();
            ++i;
        }
        else if (!quoted && c == '&' && i + 1 < n && line[i + 1] == '&')
        {
            end_word();
            out->Push(List<Text>());
            i += 2;
        }
        else if (c == '\\')
        {
            in_word = true;
            usize run = 0;
            while (i < n && line[i] == '\\')
            {
                ++run;
                ++i;
            }
            if (i < n && line[i] == '"')
            {
                for (usize k = 0; k < run / 2; ++k)
                {
                    word.Append('\\');
                }
                if (run % 2 == 1)
                {
                    word.Append('"');
                    ++i;
                }
            }
            else
            {
                for (usize k = 0; k < run; ++k)
                {
                    word.Append('\\');
                }
            }
        }
        else if (c == '"')
        {
            in_word = true;
            if (quoted && i + 1 < n && line[i + 1] == '"')
            {
                word.Append('"');
                i += 2;
            }
            else
            {
                quoted = !quoted;
                ++i;
            }
        }
        else
        {
            in_word = true;
            word.Append(c);
            ++i;
        }
    }
    end_word();
}

// The commands of a line Ninja runs through `cmd /C "<commands>"` (as CMake writes its Windows links): what is inside
// the quotes, which cmd takes as they are; any other line unchanged.
StringView UnwrapCmd(StringView line)
{
    usize i = 0;
    while (i < line.Length() && IsShellBlank(line[i]))
    {
        ++i;
    }
    usize start = i;
    usize end = i;
    if (i < line.Length() && line[i] == '"')
    {
        start = i + 1;
        end = start;
        while (end < line.Length() && line[end] != '"')
        {
            ++end;
        }
        i = end < line.Length() ? end + 1 : end;
    }
    else
    {
        while (end < line.Length() && !IsShellBlank(line[end]))
        {
            ++end;
        }
        i = end;
    }
    if (!(ToolName(line.Substring(start, end - start)).View() == StringView("cmd")))
    {
        return line;
    }
    while (i < line.Length() && IsShellBlank(line[i]))
    {
        ++i;
    }
    if (i + 2 > line.Length() || !EqualsIgnoringCase(line.Substring(i, 2), "/c") ||
        (i + 2 < line.Length() && !IsShellBlank(line[i + 2])))
    {
        return line;
    }
    StringView rest = line.Substring(i + 2);
    while (rest.Length() > 0 && IsShellBlank(rest[0]))
    {
        rest = rest.Substring(1);
    }
    while (rest.Length() > 0 && IsShellBlank(rest[rest.Length() - 1]))
    {
        rest = rest.Substring(0, rest.Length() - 1);
    }
    if (rest.Length() >= 2 && rest[0] == '"' && rest[rest.Length() - 1] == '"')
    {
        rest = rest.Substring(1, rest.Length() - 2);
    }
    return rest;
}

}  // namespace

void SplitShellLine(StringView line, List<List<Text>>* out, QuoteStyle style)
{
    out->Clear();
    if (style == QuoteStyle::Windows)
    {
        SplitWindowsLine(line, out);
        List<List<Text>> kept;
        for (List<Text>& c : *out)
        {
            if (c.Size() > 0)
            {
                kept.Push(vse::Move(c));
            }
        }
        *out = vse::Move(kept);
        return;
    }
    out->Push(List<Text>());
    Text word = MakeText("");
    bool in_word = false;
    auto end_word = [&]()
    {
        if (in_word)
        {
            (*out)[out->Size() - 1].Push(vse::Move(word));
            word = MakeText("");
            in_word = false;
        }
    };
    usize i = 0;
    const usize n = line.Length();
    while (i < n)
    {
        const char c = line[i];
        if (IsShellBlank(c))
        {
            end_word();
            ++i;
        }
        else if (c == '&' && i + 1 < n && line[i + 1] == '&')
        {
            end_word();
            out->Push(List<Text>());
            i += 2;
        }
        else if (c == '\'')
        {
            in_word = true;
            ++i;
            while (i < n && line[i] != '\'')
            {
                word.Append(line[i++]);
            }
            ++i;
        }
        else if (c == '"')
        {
            in_word = true;
            ++i;
            while (i < n && line[i] != '"')
            {
                if (line[i] == '\\' && i + 1 < n &&
                    (line[i + 1] == '"' || line[i + 1] == '\\' || line[i + 1] == '$' || line[i + 1] == '`'))
                {
                    ++i;
                }
                word.Append(line[i++]);
            }
            ++i;
        }
        else if (c == '\\' && i + 1 < n)
        {
            in_word = true;
            word.Append(line[i + 1]);
            i += 2;
        }
        else
        {
            in_word = true;
            word.Append(c);
            ++i;
        }
    }
    end_word();
    List<List<Text>> kept;
    for (List<Text>& c : *out)
    {
        if (c.Size() > 0)
        {
            kept.Push(vse::Move(c));
        }
    }
    *out = vse::Move(kept);
}

bool ReadNinjaCommands(StringView text, StringView cmake_build, QuoteStyle style, const DiscoveryHost& host,
                       RawCommands* out, Text* error)
{
    out->directory = FoldPath(cmake_build);
    const StringView dir = out->directory;
    auto read = [&](StringView path, Text* into) { return host.ReadTextFile(View(AbsoluteIn(path, dir)), into); };
    usize start = 0;
    while (start < text.Length())
    {
        usize end = start;
        while (end < text.Length() && text[end] != '\n')
        {
            ++end;
        }
        StringView line = text.Substring(start, end - start);
        start = end + 1;
        if (style == QuoteStyle::Windows)
        {
            line = UnwrapCmd(line);
        }
        List<List<Text>> commands;
        SplitShellLine(line, &commands, style);
        for (const List<Text>& whole : commands)
        {
            // `cmake -E vs_link_exe|vs_link_dll [options] -- <link command>`: the link is what follows `--`.
            List<Text> command;
            if (ToolName(whole[0]).View() == StringView("cmake") && whole.Size() > 2 &&
                (whole[2].View() == StringView("vs_link_exe") || whole[2].View() == StringView("vs_link_dll")))
            {
                for (usize k = 3; k < whole.Size(); ++k)
                {
                    if (whole[k].View() == StringView("--"))
                    {
                        for (usize m = k + 1; m < whole.Size(); ++m)
                        {
                            command.Push(MakeText(whole[m]));
                        }
                        break;
                    }
                }
            }
            else
            {
                command = CopyList(whole);
            }
            if (command.Size() == 0)
            {
                continue;
            }
            const Text program = ToolName(command[0]);
            if (command[0].View() == StringView(":") || command[0].View() == StringView("cd") ||
                program.View() == StringView("cmake") || program.View().Contains("ranlib"))
            {
                continue;
            }
            List<Text> args;
            Text missing = MakeText("");
            if (!ExpandResponseFiles(command, style, read, &args, &missing))
            {
                *error = Concat({"cannot read the response file ", missing});
                return false;
            }
            if (IsArchiver(program))
            {
                RawArchive a;
                usize first = 1;
                if (program.View() == StringView("lib") || program.View() == StringView("llvm-lib"))
                {
                    a.output = AbsoluteIn(View(OptionValue(args, "/OUT:")), dir);
                }
                else if (program.View() == StringView("libtool"))
                {
                    a.output = AbsoluteIn(View(OptionValue(args, "-o")), dir);
                }
                else if (args.Size() > 2)
                {
                    a.output = AbsoluteIn(args[2], dir);
                    first = 3;
                }
                for (usize i = first; i < args.Size(); ++i)
                {
                    if (IsObjectFile(args[i]))
                    {
                        a.objects.Push(AbsoluteIn(args[i], dir));
                    }
                }
                out->archives.Push(vse::Move(a));
                continue;
            }
            if (!IsCompilerOrLinker(program))
            {
                continue;
            }
            // A step that only preprocesses or writes assembly is neither a compile nor a link.
            if (HasArgument(args, "-E") || HasArgument(args, "-S") || HasArgument(args, "/E") ||
                HasArgument(args, "/P") || HasArgument(args, "/EP"))
            {
                continue;
            }
            if (HasArgument(args, "-c") || HasArgument(args, "/c"))
            {
                RawCompile c;
                for (usize i = args.Size(); i > 1; --i)
                {
                    if (IsSourceFile(args[i - 1]))
                    {
                        c.input = MakeText(args[i - 1]);
                        break;
                    }
                }
                if (c.input.Length() == 0)
                {
                    continue;  // a precompiled header or another input the comparison has no rules for
                }
                Text object = OptionValue(args, "-o");
                if (object.Length() == 0)
                {
                    object = OptionValue(args, "/Fo");
                }
                c.object = AbsoluteIn(object, dir);
                const Text input = AbsoluteIn(c.input, dir);
                const StringView name = LastSegment(input);
                const StringView parent = LastSegment(input.View().Substring(0, input.Length() - name.Length() - 1));
                if (name.StartsWith("unity_") && parent == StringView("Unity"))
                {
                    // CMake's unity file: one `#include "<absolute path>"` line per source.
                    Text unity = MakeText("");
                    if (!host.ReadTextFile(input, &unity))
                    {
                        *error = Concat({"cannot read the unity file ", input});
                        return false;
                    }
                    const StringView u = unity;
                    usize p = 0;
                    while (p < u.Length())
                    {
                        usize q = p;
                        while (q < u.Length() && u[q] != '\n')
                        {
                            ++q;
                        }
                        const StringView l = u.Substring(p, q - p);
                        p = q + 1;
                        if (l.StartsWith("#include \"") && l.LastIndexOf('"') > 10)
                        {
                            c.sources.Push(AbsoluteIn(l.Substring(10, l.LastIndexOf('"') - 10), dir));
                        }
                    }
                }
                else
                {
                    c.sources.Push(MakeText(input));
                }
                c.arguments = vse::Move(args);
                out->compiles.Push(vse::Move(c));
                continue;
            }
            Text output = OptionValue(args, "-o");
            if (output.Length() == 0)
            {
                output = OptionValue(args, "/OUT:");
            }
            if (output.Length() == 0)
            {
                continue;
            }
            RawLink l;
            l.output = AbsoluteIn(output, dir);
            l.arguments = vse::Move(args);
            out->links.Push(vse::Move(l));
        }
    }
    return true;
}

bool PlanCommands(const BuildPlan& plan, StringView build_dir, QuoteStyle style, RawCommands* out, Text* error)
{
    out->directory = FoldPath(build_dir);
    auto read = [&](StringView path, Text* into)
    {
        for (const GeneratedFile& g : plan.generated)
        {
            if (g.path.View() == path)
            {
                *into = MakeText(g.text);
                return true;
            }
        }
        return false;
    };
    for (usize i = 0; i < plan.graph.Size(); ++i)
    {
        if (plan.graph.IsGroup(i))
        {
            continue;
        }
        const BuildNode& n = plan.graph.Node(i);
        const StringView d = n.description;
        List<Text> args;
        Text missing = MakeText("");
        if (!ExpandResponseFiles(n.command, style, read, &args, &missing))
        {
            *error = Concat({"'", d, "' names the response file ", missing, ", which the plan does not write"});
            return false;
        }
        if (d.StartsWith("compile ") && n.inputs.Size() > 0 && n.outputs.Size() > 0)
        {
            RawCompile c;
            c.input = MakeText(n.inputs[0]);
            c.object = FoldPath(n.outputs[0]);
            if (n.inputs.Size() > 1)
            {
                for (usize k = 1; k < n.inputs.Size(); ++k)
                {
                    c.sources.Push(MakeText(n.inputs[k]));
                }
            }
            else
            {
                c.sources.Push(MakeText(n.inputs[0]));
            }
            c.arguments = vse::Move(args);
            out->compiles.Push(vse::Move(c));
        }
        else if (d.StartsWith("archive ") && n.outputs.Size() > 0)
        {
            RawArchive a;
            a.output = FoldPath(n.outputs[0]);
            for (const Text& o : n.inputs)
            {
                a.objects.Push(FoldPath(o));
            }
            out->archives.Push(vse::Move(a));
        }
        else if (d.StartsWith("link ") && n.outputs.Size() > 0)
        {
            RawLink l;
            l.output = FoldPath(n.outputs[0]);
            l.arguments = vse::Move(args);
            out->links.Push(vse::Move(l));
        }
    }
    return true;
}

Text MakeProgramFromCache(StringView cache)
{
    usize start = 0;
    while (start < cache.Length())
    {
        usize end = start;
        while (end < cache.Length() && cache[end] != '\n')
        {
            ++end;
        }
        StringView line = cache.Substring(start, end - start);
        start = end + 1;
        while (line.Length() > 0 && IsShellBlank(line[line.Length() - 1]))
        {
            line = line.Substring(0, line.Length() - 1);
        }
        if (line.StartsWith("CMAKE_MAKE_PROGRAM:"))
        {
            const usize equals = line.IndexOf('=');
            if (equals + 1 < line.Length())
            {
                return MakeText(line.Substring(equals + 1));
            }
        }
    }
    return MakeText("ninja");
}

void NormalizeCommands(const RawCommands& raw, const ComparePaths& paths, NormalCommands* out)
{
    const PathMapper mapper(paths);
    IndexMap compile_of(vse::HeapAllocator::Default());
    IndexMap archive_of(vse::HeapAllocator::Default());
    for (usize i = 0; i < raw.compiles.Size(); ++i)
    {
        compile_of.Insert(FoldPath(raw.compiles[i].object), i);
        NormalizeCompile(raw.compiles[i], raw.directory, mapper, out);
    }
    for (usize i = 0; i < raw.archives.Size(); ++i)
    {
        archive_of.Insert(FoldPath(raw.archives[i].output), i);
    }
    for (const RawLink& l : raw.links)
    {
        NormalizeLink(raw, l, compile_of, archive_of, mapper, out);
    }
}

void CompareCommands(const NormalCommands& ours, const NormalCommands& cmake, List<Difference>* out)
{
    Differences found;
    // Compiles, grouped by source and flavor: equal ones pair first, the rest in order, the leftovers are one side's.
    IndexMap group_of(vse::HeapAllocator::Default());
    struct Group
    {
        List<usize> ours;
        List<usize> cmake;
    };
    List<Group> groups;
    auto group = [&](const NormalCompile& c) -> Group&
    {
        const Text key = Concat({c.source, "|", c.flavor});
        if (const usize* g = group_of.Find(key))
        {
            return groups[*g];
        }
        group_of.Insert(MakeText(key), groups.Size());
        groups.Push(Group());
        return groups[groups.Size() - 1];
    };
    for (usize i = 0; i < ours.compiles.Size(); ++i)
    {
        group(ours.compiles[i]).ours.Push(i);
    }
    for (usize i = 0; i < cmake.compiles.Size(); ++i)
    {
        group(cmake.compiles[i]).cmake.Push(i);
    }
    for (Group& g : groups)
    {
        List<usize> left_ours;
        for (const usize o : g.ours)
        {
            bool matched = false;
            for (usize k = 0; k < g.cmake.Size(); ++k)
            {
                if (SameCompile(ours.compiles[o], cmake.compiles[g.cmake[k]]))
                {
                    g.cmake[k] = g.cmake[g.cmake.Size() - 1];
                    g.cmake.Pop();
                    matched = true;
                    break;
                }
            }
            if (!matched)
            {
                left_ours.Push(o);
            }
        }
        const usize pairs = left_ours.Size() < g.cmake.Size() ? left_ours.Size() : g.cmake.Size();
        for (usize k = 0; k < pairs; ++k)
        {
            CompareCompile(ours.compiles[left_ours[k]], cmake.compiles[g.cmake[k]], &found);
        }
        for (usize k = pairs; k < left_ours.Size(); ++k)
        {
            const NormalCompile& c = ours.compiles[left_ours[k]];
            found.Add("only-vsebuild", c.source, c.flavor);
        }
        for (usize k = pairs; k < g.cmake.Size(); ++k)
        {
            const NormalCompile& c = cmake.compiles[g.cmake[k]];
            found.Add("only-cmake", c.source, c.flavor);
        }
    }
    // Links, by output name and flavor: links of one key pair in order (two programs of one name in two directories
    // are two links), the leftovers are one side's.
    IndexMap link_group_of(vse::HeapAllocator::Default());
    List<Group> link_groups;
    auto link_group = [&](const NormalLink& l) -> Group&
    {
        const Text key = Concat({l.name, "|", l.flavor});
        if (const usize* g = link_group_of.Find(key))
        {
            return link_groups[*g];
        }
        link_group_of.Insert(MakeText(key), link_groups.Size());
        link_groups.Push(Group());
        return link_groups[link_groups.Size() - 1];
    };
    for (usize i = 0; i < ours.links.Size(); ++i)
    {
        link_group(ours.links[i]).ours.Push(i);
    }
    for (usize i = 0; i < cmake.links.Size(); ++i)
    {
        link_group(cmake.links[i]).cmake.Push(i);
    }
    for (const Group& g : link_groups)
    {
        const usize pairs = g.ours.Size() < g.cmake.Size() ? g.ours.Size() : g.cmake.Size();
        for (usize k = 0; k < pairs; ++k)
        {
            CompareLink(ours.links[g.ours[k]], cmake.links[g.cmake[k]], &found);
        }
        for (usize k = pairs; k < g.ours.Size(); ++k)
        {
            found.Add("only-vsebuild", ours.links[g.ours[k]].name, "link");
        }
        for (usize k = pairs; k < g.cmake.Size(); ++k)
        {
            found.Add("only-cmake", cmake.links[g.cmake[k]].name, "link");
        }
    }
    found.TakeSorted(out);
}

bool ParseDifferences(StringView text, List<Allowance>* out, Text* error)
{
    usize start = 0;
    vse::u32 number = 0;
    while (start < text.Length())
    {
        usize end = start;
        while (end < text.Length() && text[end] != '\n')
        {
            ++end;
        }
        StringView line = text.Substring(start, end - start);
        start = end + 1;
        ++number;
        while (line.Length() > 0 && IsShellBlank(line[line.Length() - 1]))
        {
            line = line.Substring(0, line.Length() - 1);
        }
        if (line.Length() == 0 || line[0] == '#')
        {
            continue;
        }
        vse::StringBuilder<vse::HeapAllocator> where(vse::HeapAllocator::Default());
        where.AppendUInt(number).Append(": ");
        const usize first = line.IndexOf('|');
        const usize second = first < line.Length() ? first + 1 + line.Substring(first + 1).IndexOf('|') : line.Length();
        if (first == line.Length() || second >= line.Length())
        {
            *error = Concat({where.View(), "not <kind>|<pattern>|<reason>"});
            return false;
        }
        Allowance a;
        a.kind = MakeText(line.Substring(0, first));
        const usize bracket = a.kind.View().IndexOf('[');
        if (bracket < a.kind.Length())
        {
            const StringView qualifier = a.kind.View().Substring(bracket);
            if (!qualifier.EndsWith("]") || !(qualifier == StringView("[plain]") || qualifier == StringView("[asan]") ||
                                              qualifier == StringView("[tsan]")))
            {
                *error = Concat({where.View(), "the flavor of a kind is [plain], [asan] or [tsan], not ", qualifier});
                return false;
            }
            a.flavor = MakeText(qualifier.Substring(1, qualifier.Length() - 2));
            a.kind = MakeText(a.kind.View().Substring(0, bracket));
        }
        a.pattern = MakeText(line.Substring(first + 1, second - first - 1));
        a.reason = MakeText(line.Substring(second + 1));
        a.line = number;
        bool known = false;
        for (const char* k : kKinds)
        {
            known = known || a.kind.View() == StringView(k);
        }
        if (!known)
        {
            *error = Concat({where.View(), "unknown kind ", a.kind});
            return false;
        }
        if (a.pattern.Length() == 0 || a.reason.Length() == 0)
        {
            *error = Concat({where.View(), "an entry needs a pattern and a reason"});
            return false;
        }
        out->Push(vse::Move(a));
    }
    return true;
}

void ApplyDifferences(const List<Difference>& differences, const NormalCommands& ours, const NormalCommands& cmake,
                      bool judge_stale, List<Allowance>* allowances, CompareReport* out)
{
    out->compiles = ours.compiles.Size() > cmake.compiles.Size() ? ours.compiles.Size() : cmake.compiles.Size();
    out->links = ours.links.Size() > cmake.links.Size() ? ours.links.Size() : cmake.links.Size();
    for (const Difference& d : differences)
    {
        bool listed = false;
        for (Allowance& a : *allowances)
        {
            if (a.kind.View() == d.kind.View() && vse::io::MatchesWildcard(a.pattern, d.subject))
            {
                a.used = true;
                listed = true;
            }
        }
        if (listed)
        {
            ++out->listed;
        }
        else
        {
            out->unlisted.Push(Difference{MakeText(d.kind), MakeText(d.subject), MakeText(d.detail)});
        }
    }
    if (!judge_stale)
    {
        return;
    }
    // What was compared: an unused entry whose path or link part names one of these is stale; one about something
    // outside the comparison is not judged.
    List<Text> scope;
    for (const NormalCommands* side : {&ours, &cmake})
    {
        for (const NormalCompile& c : side->compiles)
        {
            scope.Push(MakeText(c.source));
        }
        for (const NormalLink& l : side->links)
        {
            scope.Push(MakeText(l.name));
        }
    }
    SortTexts(&scope);
    // The flavors compiled on either side: an entry about a flavor neither compiles cannot happen here.
    auto compared_flavor = [&](StringView flavor)
    {
        for (const NormalCommands* side : {&ours, &cmake})
        {
            for (const NormalCompile& c : side->compiles)
            {
                if (c.flavor.View() == flavor)
                {
                    return true;
                }
            }
        }
        return false;
    };
    for (const Allowance& a : *allowances)
    {
        if (a.used || (a.flavor.Length() > 0 && !compared_flavor(a.flavor.View())))
        {
            continue;
        }
        const StringView head = a.pattern.View().Substring(0, a.pattern.View().IndexOf(' '));
        for (usize i = 0; i < scope.Size(); ++i)
        {
            if ((i == 0 || !(scope[i].View() == scope[i - 1].View())) && vse::io::MatchesWildcard(head, scope[i]))
            {
                out->stale.Push(Allowance{MakeText(a.kind), MakeText(a.flavor), MakeText(a.pattern), MakeText(a.reason),
                                          a.line, false});
                break;
            }
        }
    }
}

void AppendReport(const CompareReport& report, Text* out)
{
    for (const Difference& d : report.unlisted)
    {
        out->Append(d.kind);
        out->Append('|');
        out->Append(d.subject);
        if (d.detail.Length() > 0)
        {
            out->Append("  (");
            out->Append(d.detail);
            out->Append(')');
        }
        out->Append('\n');
    }
    for (const Allowance& a : report.stale)
    {
        vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
        b.Append("stale entry (line ").AppendUInt(a.line).Append("): ").Append(a.kind).Append('|').Append(a.pattern);
        out->Append(b.View());
        out->Append('\n');
    }
    vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
    b.Append("compare-cmake: ")
        .AppendUInt(report.compiles)
        .Append(" compiles and ")
        .AppendUInt(report.links)
        .Append(" links compared; ")
        .AppendUInt(report.listed)
        .Append(" listed differences, ")
        .AppendUInt(report.unlisted.Size())
        .Append(" not listed, ")
        .AppendUInt(report.stale.Size())
        .Append(" stale entries\n");
    out->Append(b.View());
}

}  // namespace vsebuild
