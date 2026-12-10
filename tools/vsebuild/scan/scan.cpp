#include "scan/scan.h"

#include "probe/syslib_names.h"

#include "buildfile/build_file.h"
#include "graph/include_scan.h"

#include "algorithm.h"
#include "build_defs.h"
#include "containers/array.h"
#include "containers/hash_map.h"
#include "cstr/format.h"
#include "io/directory.h"
#include "io/file.h"
#include "io/file_system.h"
#include "jobs/parallel_for.h"
#include "jobs/scheduler.h"
#include "jobs/topology.h"
#include "lang/initializer_list.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::usize;

constexpr vse::u64 kMaxScanFileBytes = vse::u64{64} * 1024 * 1024;

// The directories the scan reads, and the death-test child the rule adds.
constexpr const char* kScanRoots[] = {"engine", "game", "tools", "tests"};
constexpr const char* kDeathTestChild = "tests/debug/support/death_test_child.cpp";

Text NumberText(vse::u64 value)
{
    vse::Array<char, 24> buffer;
    vse::FormatTo(buffer.Data(), buffer.Size(), "%llu", static_cast<unsigned long long>(value));
    return MakeText(StringView(buffer.Data()));
}

bool ContainsText(StringView haystack, StringView needle)
{
    return haystack.Find(needle) != haystack.Length();
}

StringView FileNameOf(StringView path)
{
    for (usize i = path.Length(); i > 0; --i)
    {
        if (path[i - 1] == '/')
        {
            return path.Substring(i);
        }
    }
    return path;
}

StringView StemOf(StringView path)
{
    const StringView name = FileNameOf(path);
    for (usize i = name.Length(); i > 0; --i)
    {
        if (name[i - 1] == '.')
        {
            return name.Substring(0, i - 1);
        }
    }
    return name;
}

bool IsCompiled(StringView path, Language* language)
{
    struct Extension
    {
        const char* suffix;
        Language language;
    };
    constexpr Extension kExtensions[] = {{".cpp", Language::Cxx},   {".cc", Language::Cxx}, {".c", Language::C},
                                         {".mm", Language::ObjCxx}, {".m", Language::ObjC}, {".S", Language::Asm}};
    for (const Extension& e : kExtensions)
    {
        if (path.EndsWith(StringView(e.suffix)))
        {
            *language = e.language;
            return true;
        }
    }
    return false;
}

bool IsHeader(StringView path)
{
    return path.EndsWith(".h") || path.EndsWith(".hpp") || path.EndsWith(".inc");
}

bool InList(const List<Text>& list, StringView value)
{
    for (const Text& item : list)
    {
        if (item == value)
        {
            return true;
        }
    }
    return false;
}

void AddUnique(List<Text>* list, StringView value)
{
    if (!InList(*list, value))
    {
        list->Push(MakeText(value));
    }
}

List<Text> CopyTexts(const List<Text>& from)
{
    List<Text> out;
    for (const Text& t : from)
    {
        out.Push(MakeText(t.View()));
    }
    return out;
}

// --- files -----------------------------------------------------------------------------------------------------------

struct FileUse
{
    usize file;    // the included file
    Text because;  // `<file>:<line> includes "<path>"`
    Text dir;      // the include directory it was found through; empty for the including file's own directory
};

struct ScannedFile
{
    Text path = MakeText("");
    Text module = MakeText("");  // the owning module, empty when none
    Text text = MakeText("");    // the file's contents
    bool compiled = false;
    Language language = Language::Cxx;
    bool entry = false;
    List<IncludeLine> includes;  // its includes, found when it was read
    List<FileUse> uses;          // the resolved quoted includes of scanned files
    List<Text> outside_dirs;     // the include directories of its includes found outside the scanned trees
};

struct CollectContext
{
    StringView root_text;
    List<Text>* out;
};

vse::io::WalkAction CollectAny(void* user, const vse::io::WalkEntry& entry)
{
    CollectContext& ctx = *static_cast<CollectContext*>(user);
    if (!entry.error.Ok() || entry.type == vse::io::FileType::Directory)
    {
        return entry.name == "fixtures" ? vse::io::WalkAction::SkipSubtree : vse::io::WalkAction::Continue;
    }
    StringView tail = entry.path.View().Substring(ctx.root_text.Length());
    while (tail.Length() > 0 && (tail[0] == '/' || tail[0] == '\\'))
    {
        tail = tail.Substring(1);
    }
    Text rel(vse::HeapAllocator::Default());
    for (usize i = 0; i < tail.Length(); ++i)
    {
        rel.Append(tail[i] == '\\' ? '/' : tail[i]);
    }
    ctx.out->Push(vse::Move(rel));
    return vse::io::WalkAction::Continue;
}

// Every file under `dir` (relative to the root), `/`-separated and sorted; `fixtures/` directories are skipped.
bool ListFiles(const vse::io::Path& root, StringView dir, List<Text>* out, Text* error)
{
    const vse::io::Path path = dir.Length() == 0 ? root : root.Join(dir);
    if (!vse::io::Exists(path))
    {
        return true;
    }
    CollectContext ctx{root.View(), out};
    vse::io::WalkOptions options;
    options.max_depth = 128;
    options.sorted = true;
    const vse::io::Status status = vse::io::WalkDirectory(path, options, &CollectAny, &ctx);
    if (!status.Ok())
    {
        *error = Concat({"cannot read the directory ", dir, ": ", vse::io::ErrorName(status.error)});
        return false;
    }
    return true;
}

bool ReadWhole(const vse::io::Path& root, StringView rel, Text* out, Text* error)
{
    List<vse::u8> bytes;
    const vse::io::Status status = vse::io::ReadFile(root.Join(rel), &bytes, kMaxScanFileBytes);
    if (!status.Ok())
    {
        *error = Concat({"cannot read ", rel, ": ", vse::io::ErrorName(status.error)});
        return false;
    }
    *out = MakeText(StringView(reinterpret_cast<const char*>(bytes.Data()), bytes.Size()));
    return true;
}

// What reading one file of the scan gives, made by a job: the text, whether it has an entry point, its includes.
struct ReadSlot
{
    Text text = MakeText("");
    Text error = MakeText("");
    bool ok = false;
    bool entry = false;
    bool compiled = false;
    bool parse_build_file = false;  // a build file: parsed here as well
    List<IncludeLine> includes;
    BuildFile build_file;
    List<BuildFileProblem> problems;
};

struct ReadAllContext
{
    const vse::io::Path* root;
    const List<Text>* rels;
    List<ReadSlot>* slots;
};

void ReadRange(void* user, usize begin, usize end)
{
    ReadAllContext& ctx = *static_cast<ReadAllContext*>(user);
    for (usize i = begin; i < end; ++i)
    {
        ReadSlot& slot = (*ctx.slots)[i];
        const StringView rel = (*ctx.rels)[i].View();
        slot.ok = ReadWhole(*ctx.root, rel, &slot.text, &slot.error);
        if (!slot.ok)
        {
            continue;
        }
        if (slot.parse_build_file)
        {
            ParseBuildFile(rel, slot.text.View(), &slot.build_file, &slot.problems);
            continue;
        }
        slot.entry = slot.compiled && HasEntryPoint(slot.text.View());
        ScanIncludes(slot.text.View(), &slot.includes);
    }
}

// Reads the files in `rels` (and parses each: the includes of a source, the build file of a build.conf) on the job
// scheduler; the results are in the order of `rels`, whatever order the jobs finished in. `slots` holds one slot per
// file, with `compiled` and `parse_build_file` set by the caller.
void ReadAll(const vse::io::Path& root, const List<Text>& rels, List<ReadSlot>* slots)
{
    ReadAllContext ctx{&root, &rels, slots};
    usize participants = vse::jobs::DefaultParticipantCount();
    participants = participants < vse::jobs::kMaxParticipants ? participants : vse::jobs::kMaxParticipants;
    if (participants < 2 || rels.Size() < 64)
    {
        ReadRange(&ctx, 0, rels.Size());
        return;
    }
    vse::jobs::Scheduler::Config config;
    config.participants = participants;
    config.pin = false;
    vse::jobs::Scheduler scheduler(config);
    vse::jobs::ParallelForBlocking(scheduler, rels.Size(), 16, &ReadRange, &ctx);
}

// The module a file belongs to: tests/<dir> under tests/, else the map's.
Text ModuleOfFile(const ModuleMap& map, StringView path)
{
    if (path.StartsWith("tests/"))
    {
        const StringView rest = path.Substring(6);
        const usize slash = rest.Find("/");
        if (slash == rest.Length())
        {
            return Text(vse::HeapAllocator::Default());  // a file directly under tests/ (CMakeLists.txt, phases.txt)
        }
        return Concat({"tests/", rest.Substring(0, slash)});
    }
    const ModuleRule* rule = map.MapPath(path);
    return rule != nullptr ? MakeText(rule->module.View()) : Text(vse::HeapAllocator::Default());
}

Text LibraryName(StringView module)
{
    if (module == "tests/support")
    {
        return MakeText("test_support");
    }
    Text out(vse::HeapAllocator::Default());
    for (usize i = 0; i < module.Length(); ++i)
    {
        out.Append(module[i] == '/' ? '_' : module[i]);
    }
    return out;
}

// The directory a module's target belongs to, the same on every platform: tests/<dir> for a test module; else the
// shortest directory the map's `module` lines give the module; else the longest directory common to the files its lines
// name.
Text ModuleDir(const ModuleMap& map, StringView module)
{
    if (module.StartsWith("tests/"))
    {
        return MakeText(module);
    }
    const ModuleRule* shortest = nullptr;
    for (const ModuleRule& rule : map.modules)
    {
        if (rule.module == module && rule.path.View().EndsWith("/") &&
            (shortest == nullptr || rule.path.Length() < shortest->path.Length()))
        {
            shortest = &rule;
        }
    }
    if (shortest != nullptr)
    {
        return MakeText(shortest->path.View().Substring(0, shortest->path.Length() - 1));
    }
    Text common(vse::HeapAllocator::Default());
    bool first = true;
    for (const ModuleRule& rule : map.modules)
    {
        if (!(rule.module == module))
        {
            continue;
        }
        const StringView dir = DirectoryOf(rule.path.View());
        if (first)
        {
            common = MakeText(dir);
            first = false;
            continue;
        }
        // Shorten `common` to the leading directories it shares with `dir`, segment by segment.
        const StringView c = common.View();
        usize keep = 0;  // the length of the shared prefix that ends at a segment boundary
        usize k = 0;
        while (k <= c.Length() && k <= dir.Length())
        {
            const bool c_end = k == c.Length() || c[k] == '/';
            const bool d_end = k == dir.Length() || dir[k] == '/';
            if (c_end && d_end)
            {
                keep = k;
            }
            if (k == c.Length() || k == dir.Length() || c[k] != dir[k])
            {
                break;
            }
            ++k;
        }
        common = MakeText(c.Substring(0, keep));
    }
    return common;
}

Zone ZoneOf(StringView path)
{
    if (path.StartsWith("tests/"))
    {
        return Zone::Test;
    }
    if (path.StartsWith("third_party/"))
    {
        return Zone::Vendored;
    }
    return Zone::Production;
}

void DefaultFlavors(Platform platform, Zone zone, List<Text>* out)
{
    out->Clear();
    out->Push(MakeText("plain"));
    if (zone == Zone::Vendored)
    {
        return;
    }
    out->Push(MakeText("asan"));
    if (platform != Platform::Windows)
    {
        out->Push(MakeText("tsan"));
    }
}

Text ProgramName(StringView dir, StringView entry_file, bool tests)
{
    const StringView base = FileNameOf(dir);
    const StringView stem = StemOf(entry_file);
    if (tests)
    {
        return stem == "main" ? Concat({base, "_main"}) : MakeText(stem);
    }
    if (stem == "main" || stem == base)
    {
        return MakeText(base);
    }
    if (stem.StartsWith(base))
    {
        return MakeText(stem);
    }
    return Concat({base, "_", stem});
}

// --- build files -----------------------------------------------------------------------------------------------------

void Report(TargetSet* set, bool error, Text message)
{
    set->problems.Push(ScanProblem{error, vse::Move(message)});
}

Text Where(const BuildFile& file, vse::u32 line)
{
    return Concat({file.path.View(), ":", NumberText(line).View(), ":1: "});
}

// A path or glob of a build file: `${source}/...` is from the root, anything else from the build file's directory.
Text ResolveBuildPath(StringView dir, StringView item)
{
    const StringView source("${source}/");
    if (item.StartsWith("${build}"))
    {
        return MakeText(item);  // the build tree's, resolved by the plan
    }
    if (item.StartsWith(source))
    {
        return MakeText(item.Substring(source.Length()));
    }
    return JoinNormalized(dir, item);
}

// A build file's glob: `*` and `?` stay within one directory (io::MatchesWildcard on a segment), `**` matches any
// number of directories (none included).
bool GlobMatch(StringView pattern, StringView path)
{
    if (pattern.Length() == 0)
    {
        return path.Length() == 0;
    }
    const usize slash = pattern.Find("/");
    const StringView head = pattern.Substring(0, slash);
    const StringView rest = slash == pattern.Length() ? StringView("") : pattern.Substring(slash + 1);
    if (head == "**")
    {
        // Zero directories, or one more and try again.
        if (GlobMatch(rest, path))
        {
            return true;
        }
        const usize next = path.Find("/");
        return next != path.Length() && GlobMatch(pattern, path.Substring(next + 1));
    }
    const usize path_slash = path.Find("/");
    const StringView segment = path.Substring(0, path_slash);
    if (!vse::io::MatchesWildcard(head, segment))
    {
        return false;
    }
    if (slash == pattern.Length())
    {
        return path_slash == path.Length();
    }
    return path_slash != path.Length() && GlobMatch(rest, path.Substring(path_slash + 1));
}

bool PlatformListed(const List<Text>& items, Platform platform)
{
    return InList(items, StringView(PlatformName(platform)));
}

const char* ArchText(TargetArch arch)
{
    return arch == TargetArch::Arm64 ? "arm64" : "x64";
}

// Whether a section's `architectures` list (when it has one) names this processor.
bool ArchitectureListed(const BuildSection& section, TargetArch arch)
{
    const BuildSection::Value* architectures = section.Find("architectures");
    return architectures == nullptr || InList(architectures->items, StringView(ArchText(arch)));
}

struct ApplyContext
{
    const vse::io::Path* root;
    Platform platform;
    TargetSet* set;
    const BuildFile* file;
    bool* removed;
    Text* error;
};

// The files a glob of the build file names (the files under the build file's directory or, for `${source}/`, the
// root's directory part of the glob), sorted.
bool ExpandGlob(const ApplyContext& ctx, StringView item, List<Text>* out)
{
    const Text pattern = ResolveBuildPath(ctx.file->dir.View(), item);
    // List from the longest directory without a wildcard.
    usize cut = 0;
    for (usize i = 0; i < pattern.Length(); ++i)
    {
        const char c = pattern.View()[i];
        if (c == '*' || c == '?')
        {
            break;
        }
        if (c == '/')
        {
            cut = i;
        }
    }
    List<Text> files;
    if (!ListFiles(*ctx.root, pattern.View().Substring(0, cut), &files, ctx.error))
    {
        return false;
    }
    for (const Text& f : files)
    {
        if (GlobMatch(pattern.View(), f.View()) && IsForPlatform(f.View(), ctx.platform))
        {
            out->Push(MakeText(f.View()));
        }
    }
    return true;
}

bool SetSources(const ApplyContext& ctx, Target* target, const List<Text>& items, bool add)
{
    if (!add)
    {
        target->sources.Clear();
    }
    for (const Text& item : items)
    {
        List<Text> files;
        if (!ExpandGlob(ctx, item.View(), &files))
        {
            return false;
        }
        if (files.Size() == 0)
        {
            Report(ctx.set, true, Concat({ctx.file->path.View(), ": no file matches '", item.View(), "'"}));
        }
        for (const Text& f : files)
        {
            Language language = Language::Cxx;
            if (!IsCompiled(f.View(), &language))
            {
                continue;
            }
            bool present = false;
            for (const Source& s : target->sources)
            {
                present = present || s.path == f.View();
            }
            if (!present)
            {
                target->sources.Push(Source{MakeText(f.View()), language, false});
            }
        }
    }
    return true;
}

// The phase a key is applied in, whatever its place in the file: the source lists first, then `exclude`, then
// `language`, then everything else.
int KeyPhase(StringView key)
{
    if (key == "sources" || key == "more_sources" || key == "linux_sources" || key == "windows_sources" ||
        key == "macos_sources")
    {
        return 0;
    }
    if (key == "exclude" || key == "linux_exclude" || key == "windows_exclude" || key == "macos_exclude")
    {
        return 1;  // a platform's own `exclude` (`linux_exclude = dx12_*`) runs with the shared one
    }
    return key == "language" ? 2 : 3;
}

struct PlatformPrefix
{
    const char* prefix;
    bool any_platform;  // `x64_defines`: every platform of that processor
    Platform platform;
    bool any_arch;  // `linux_defines`: every processor of that platform
    TargetArch arch;
};
// The compound prefixes come first: `macos_arm64_` also starts with `macos_`.
constexpr PlatformPrefix kPlatformPrefixes[] = {{"macos_x64_", false, Platform::Macos, false, TargetArch::X64},
                                                {"macos_arm64_", false, Platform::Macos, false, TargetArch::Arm64},
                                                {"x64_", true, Platform::Linux, false, TargetArch::X64},
                                                {"arm64_", true, Platform::Linux, false, TargetArch::Arm64},
                                                {"linux_", false, Platform::Linux, true, TargetArch::X64},
                                                {"windows_", false, Platform::Windows, true, TargetArch::X64},
                                                {"macos_", false, Platform::Macos, true, TargetArch::X64}};

bool ApplyValues(const ApplyContext& ctx, const BuildSection& section, Target* target)
{
    // A section for other platforms is dropped before anything in it is read: its sources (a `*_linux_test.cpp`) may be
    // ones this platform's scan never lists.
    if (const BuildSection::Value* platforms = section.Find("platforms"))
    {
        if (!PlatformListed(platforms->items, ctx.platform))
        {
            *ctx.removed = true;
            return true;
        }
    }
    if (!ArchitectureListed(section, ctx.set->arch))
    {
        *ctx.removed = true;
        return true;
    }
    for (int phase = 0; phase < 4; ++phase)
    {
        for (const BuildSection::Value& v : section.values)
        {
            StringView key = v.key.View();
            if (KeyPhase(key) != phase)
            {
                continue;
            }
            // `linux_defines`, `windows_options`, `macos_system_libs`, ...: the list for one platform only.
            bool platform_key = false;
            for (const PlatformPrefix& p : kPlatformPrefixes)
            {
                if (key.StartsWith(p.prefix) && !(key.EndsWith("sources") && !key.EndsWith("generated_sources")))
                {
                    if ((!p.any_platform && ctx.platform != p.platform) || (!p.any_arch && ctx.set->arch != p.arch))
                    {
                        platform_key = true;
                        break;
                    }
                    key = key.Substring(StringView(p.prefix).Length());
                    break;
                }
            }
            if (platform_key)
            {
                continue;
            }
            // `plain_defines`, `asan_options`, ...: the list for one flavor of this target only (a `[flavor.x]` section
            // reaches every target of the file, variants included).
            bool flavor_key = false;
            for (const char* flavor : {"plain", "asan", "tsan"})
            {
                Text prefix = MakeText(flavor);
                prefix.Append('_');
                if (key.StartsWith(prefix.View()) &&
                    (key.EndsWith("_defines") || key.EndsWith("_options") || key.EndsWith("_uses")))
                {
                    FlavorValues* values = nullptr;
                    for (FlavorValues& fv : target->flavor_values)
                    {
                        values = fv.flavor == StringView(flavor) ? &fv : values;
                    }
                    if (values == nullptr)
                    {
                        target->flavor_values.Push(FlavorValues{MakeText(flavor), {}, {}, {}, {}});
                        values = &target->flavor_values[target->flavor_values.Size() - 1];
                    }
                    if (key.EndsWith("_options") && target->zone == Zone::Production)
                    {
                        Report(
                            ctx.set, true,
                            Concat({Where(*ctx.file, v.line).View(),
                                    "`options` is for vendored code and test probes, not engine, game or tool code"}));
                        flavor_key = true;
                        break;
                    }
                    for (const Text& item : v.items)
                    {
                        AddUnique(key.EndsWith("_defines") ? &values->defines
                                  : key.EndsWith("_uses")  ? &values->uses
                                                           : &values->options,
                                  item.View());
                    }
                    flavor_key = true;
                    break;
                }
            }
            if (flavor_key)
            {
                continue;
            }
            if (key == "kind")
            {
                const StringView k = v.items[0].View();
                target->kind = k == "program"        ? TargetKind::Program
                               : k == "test"         ? TargetKind::Test
                               : k == "module"       ? TargetKind::Module
                               : k == "compile_fail" ? TargetKind::CompileFail
                                                     : TargetKind::Library;
                if (k == "none")
                {
                    *ctx.removed = true;
                }
            }
            else if (key == "name")
            {
                target->name = MakeText(v.items[0].View());
            }
            else if (key == "sources")
            {
                if (!SetSources(ctx, target, v.items, false))
                {
                    return false;
                }
            }
            else if (key == "more_sources" || (key == "linux_sources" && ctx.platform == Platform::Linux) ||
                     (key == "windows_sources" && ctx.platform == Platform::Windows) ||
                     (key == "macos_sources" && ctx.platform == Platform::Macos))
            {
                if (!SetSources(ctx, target, v.items, true))
                {
                    return false;
                }
            }
            else if (key == "exclude")
            {
                for (const Text& item : v.items)
                {
                    const Text pattern = ResolveBuildPath(ctx.file->dir.View(), item.View());
                    for (usize i = target->sources.Size(); i > 0; --i)
                    {
                        if (GlobMatch(pattern.View(), target->sources[i - 1].path.View()))
                        {
                            target->sources.Remove(i - 1);
                        }
                    }
                }
            }
            else if (key == "platforms")
            {
                if (!PlatformListed(v.items, ctx.platform))
                {
                    *ctx.removed = true;
                }
            }
            else if (key == "architectures")
            {
                // Read before the loop (ArchitectureListed): a section for another processor never gets here.
            }
            else if (key == "flavors")
            {
                List<Text> available;
                DefaultFlavors(ctx.platform, Zone::Production, &available);
                target->flavors.Clear();
                for (const Text& item : v.items)
                {
                    if (InList(available, item.View()))
                    {
                        target->flavors.Push(MakeText(item.View()));
                    }
                }
            }
            else if (key == "language")
            {
                const StringView l = v.items[0].View();
                const Language language = l == "c"        ? Language::C
                                          : l == "objc"   ? Language::ObjC
                                          : l == "objc++" ? Language::ObjCxx
                                          : l == "asm"    ? Language::Asm
                                                          : Language::Cxx;
                for (Source& s : target->sources)
                {
                    s.language = language;
                }
            }
            else if (key == "unity")
            {
                target->unity = v.items[0] == "on";
            }
            else if (key == "dsym")
            {
                target->dsym = v.items[0] == "on" ? 1 : 0;
            }
            else if (key == "universal")
            {
                target->universal = v.items[0] == "on";
            }
            else if (key == "host")
            {
                target->host = v.items[0] == "on";
            }
            else if (key == "zone")
            {
                target->zone = v.items[0] == "test" ? Zone::Test : Zone::Production;
            }
            else if (key == "shared_only")
            {
                target->shared_only = v.items[0] == "on";
            }
            else if (key == "whole_archive")
            {
                target->whole_archive = v.items[0] == "on";
            }
            else if (key == "exports")
            {
                target->exports = MakeText(v.items[0].View());
            }
            else if (key == "sanitize")
            {
                target->sanitize = MakeText(v.items[0].View());
            }
            else if (key == "test_label")
            {
                target->test_label = MakeText(v.items[0].View());
            }
            else if (key == "test_suffix")
            {
                // `[alloc count]` is two items: the words of the suffix, joined by blanks.
                target->test_suffix = MakeText("");
                for (vse::usize w = 0; w < v.items.Size(); ++w)
                {
                    target->test_suffix.Append(w > 0 ? " " : "");
                    target->test_suffix.Append(v.items[w].View());
                }
            }
            else if (key == "options" && target->zone == Zone::Production)
            {
                Report(ctx.set, true,
                       Concat({Where(*ctx.file, v.line).View(),
                               "`options` is for vendored code and test probes, not engine, game or tool code"}));
            }
            else if (key == "links" || key == "private_links")
            {
                for (const Text& item : v.items)
                {
                    target->links.Push(Link{MakeText(item.View()), Concat({ctx.file->path.View(), ": ", key}),
                                            key == "private_links"});
                }
            }
            else
            {
                struct ListKey
                {
                    const char* name;
                    List<Text> Target::* member;
                    bool is_path;
                };
                const ListKey kLists[] = {
                    {"defines", &Target::defines, false},
                    {"public_defines", &Target::public_defines, false},
                    {"include_dirs", &Target::include_dirs, true},
                    {"public_include_dirs", &Target::public_include_dirs, true},
                    {"system_libs", &Target::system_libs, false},
                    {"options", &Target::options, false},
                    {"link_options", &Target::link_options, false},
                    {"unity_exclude", &Target::unity_exclude, true},
                    {"uses", &Target::uses, false},
                    {"test_exclude_tags", &Target::test_exclude_tags, false},
                    {"display_tags", &Target::display_tags, false},
                    {"drop_links", &Target::drop_links, false},
                    {"shared_links", &Target::shared_links, false},
                    {"private_system_libs", &Target::private_system_libs, false},
                    {"test_env", &Target::test_env, false},
                    {"test_labels", &Target::test_labels, false},
                    {"header_check", &Target::header_check, true},
                    {"cases", &Target::cases, false},
                    {"nojit_defines", &Target::nojit_defines, false},
                    {"nojit_public_defines", &Target::nojit_public_defines, false},
                    {"generated_sources", &Target::generated_sources, true},
                };
                for (const ListKey& lk : kLists)
                {
                    if (key != StringView(lk.name))
                    {
                        continue;
                    }
                    for (const Text& item : v.items)
                    {
                        if (lk.is_path)
                        {
                            AddUnique(&(target->*lk.member),
                                      ResolveBuildPath(ctx.file->dir.View(), item.View()).View());
                        }
                        else
                        {
                            AddUnique(&(target->*lk.member), item.View());
                        }
                        if (key == "header_check")
                        {
                            List<Text> headers;
                            if (!ExpandGlob(ctx, item.View(), &headers))
                            {
                                return false;
                            }
                            if (headers.Size() == 0)
                            {
                                Report(ctx.set, true,
                                       Concat({ctx.file->path.View(), ": no header matches '", item.View(), "'"}));
                            }
                            for (const Text& h : headers)
                            {
                                AddUnique(&target->header_check_files, h.View());
                            }
                        }
                    }
                }
            }
        }
    }
    return true;
}

const Target* FindTarget(const TargetSet& set, StringView name)
{
    for (const Target& t : set.targets)
    {
        if (t.name.View() == name)
        {
            return &t;
        }
    }
    return nullptr;
}

// A `[step.<name>]` section of this platform's, kept for the plan.
void AddStep(const BuildFile& file, const BuildSection& section, Platform platform, TargetSet* out)
{
    if (!ArchitectureListed(section, out->arch))
    {
        return;
    }
    if (const BuildSection::Value* platforms = section.Find("platforms"))
    {
        bool here = false;
        for (const Text& p : platforms->items)
        {
            here = here || p.View() == StringView(platform == Platform::Linux     ? "linux"
                                                  : platform == Platform::Windows ? "windows"
                                                                                  : "macos");
        }
        if (!here)
        {
            return;
        }
    }
    Step step;
    step.name = MakeText(section.name.View());
    step.dir = MakeText(file.dir.View());
    auto text = [&](const char* key)
    {
        const BuildSection::Value* v = section.Find(key);
        return v == nullptr || v->items.Size() == 0 ? MakeText("") : MakeText(v->items[0].View());
    };
    step.program = text("program");
    step.target = text("target");
    step.group = text("group");
    auto list = [&](const char* key, List<Text>* dest, bool path)
    {
        if (const BuildSection::Value* v = section.Find(key))
        {
            for (const Text& item : v->items)
            {
                dest->Push(path ? ResolveBuildPath(file.dir.View(), item.View()) : MakeText(item.View()));
            }
        }
    };
    list("arguments", &step.arguments, false);
    list("jit_arguments", &step.jit_arguments, false);
    list("inputs", &step.inputs, true);
    list("outputs", &step.outputs, true);
    out->steps.Push(vse::Move(step));
}

void AddTest(const BuildFile& file, const BuildSection& section, Platform platform, TargetSet* out)
{
    if (!ArchitectureListed(section, out->arch))
    {
        return;
    }
    if (const BuildSection::Value* platforms = section.Find("platforms"))
    {
        bool here = false;
        for (const Text& p : platforms->items)
        {
            here = here || p.View() == StringView(platform == Platform::Linux     ? "linux"
                                                  : platform == Platform::Windows ? "windows"
                                                                                  : "macos");
        }
        if (!here)
        {
            return;
        }
    }
    TestSpec test;
    test.name = MakeText(section.name.View());
    test.dir = MakeText(file.dir.View());
    if (const BuildSection::Value* v = section.Find("program"))
    {
        test.program = v->items.Size() == 0 ? MakeText("") : MakeText(v->items[0].View());
    }
    // `script = x.sh`: bash runs the script of the build file's directory (or `${source}/...`) with the arguments; no
    // program target is involved (the tests of the build tool's bootstrap, the stripped copy of a test program).
    if (const BuildSection::Value* v = section.Find("script"))
    {
        if (v->items.Size() != 1 || test.program.Length() > 0)
        {
            Report(out, true,
                   Concat({file.dir.View(), "/build.conf: [test.", section.name.View(),
                           "]: `script` takes one file and replaces `program`"}));
        }
        else
        {
            test.program = MakeText(v->items[0].View());
            test.program_path = MakeText("/bin/bash");
            test.arguments.Push(v->items[0].View().StartsWith("${source}") ? MakeText(v->items[0].View())
                                                                           : Concat({"${dir}/", v->items[0].View()}));
        }
    }
    auto list = [&](const char* key, List<Text>* dest)
    {
        if (const BuildSection::Value* v = section.Find(key))
        {
            for (const Text& item : v->items)
            {
                dest->Push(MakeText(item.View()));
            }
        }
    };
    list("arguments", &test.arguments);
    list("labels", &test.labels);
    list("items", &test.items);
    // The items of one platform (`windows_items = env=APPDATA=...`: the profile a program writes to is named per
    // system).
    list(platform == Platform::Linux     ? "linux_items"
         : platform == Platform::Windows ? "windows_items"
                                         : "macos_items",
         &test.items);
    out->tests.Push(vse::Move(test));
}

Target CloneTarget(const Target& from)
{
    Target t;
    t.name = MakeText(from.name.View());
    t.kind = from.kind;
    t.dir = MakeText(from.dir.View());
    t.module = MakeText(from.module.View());
    t.zone = from.zone;
    t.why = MakeText(from.why.View());
    for (const Source& s : from.sources)
    {
        t.sources.Push(Source{MakeText(s.path.View()), s.language, s.entry});
    }
    for (const Link& l : from.links)
    {
        t.links.Push(Link{MakeText(l.target.View()), MakeText(l.because.View()), l.is_private});
    }
    t.system_libs = CopyTexts(from.system_libs);
    t.uses = CopyTexts(from.uses);
    t.flavors = CopyTexts(from.flavors);
    t.defines = CopyTexts(from.defines);
    t.public_defines = CopyTexts(from.public_defines);
    t.include_dirs = CopyTexts(from.include_dirs);
    t.public_include_dirs = CopyTexts(from.public_include_dirs);
    t.compile_include_dirs = CopyTexts(from.compile_include_dirs);
    t.options = CopyTexts(from.options);
    t.link_options = CopyTexts(from.link_options);
    t.nojit_defines = CopyTexts(from.nojit_defines);
    t.nojit_public_defines = CopyTexts(from.nojit_public_defines);
    t.generated_sources = CopyTexts(from.generated_sources);
    t.host = from.host;
    t.universal = from.universal;
    t.dsym = from.dsym;
    t.shared_only = from.shared_only;
    t.whole_archive = from.whole_archive;
    t.exports = MakeText(from.exports.View());
    t.unity_exclude = CopyTexts(from.unity_exclude);
    t.unity = from.unity;
    t.sanitize = MakeText(from.sanitize.View());
    t.header_check = CopyTexts(from.header_check);
    t.header_check_files = CopyTexts(from.header_check_files);
    t.cases = CopyTexts(from.cases);
    t.test_exclude_tags = CopyTexts(from.test_exclude_tags);
    t.display_tags = CopyTexts(from.display_tags);
    t.drop_links = CopyTexts(from.drop_links);
    t.shared_links = CopyTexts(from.shared_links);
    t.private_system_libs = CopyTexts(from.private_system_libs);
    t.test_env = CopyTexts(from.test_env);
    t.test_labels = CopyTexts(from.test_labels);
    t.test_label = MakeText(from.test_label.View());
    t.test_suffix = MakeText(from.test_suffix.View());
    for (const Marker& m : from.markers)
    {
        t.markers.Push(Marker{MakeText(m.file.View()), m.line, CopyTexts(m.items)});
    }
    for (const FlavorValues& fv : from.flavor_values)
    {
        t.flavor_values.Push(FlavorValues{MakeText(fv.flavor.View()), CopyTexts(fv.defines), CopyTexts(fv.options),
                                          CopyTexts(fv.test_exclude_tags), CopyTexts(fv.uses)});
    }
    t.variant = from.variant;
    return t;
}

}  // namespace

// --- the public rules ------------------------------------------------------------------------------------------------

const char* PlatformName(Platform platform)
{
    switch (platform)
    {
    case Platform::Linux: return "linux";
    case Platform::Windows: return "windows";
    case Platform::Macos: return "macos";
    }
    return "linux";
}

bool ParsePlatform(StringView name, Platform* out)
{
    for (Platform p : {Platform::Linux, Platform::Windows, Platform::Macos})
    {
        if (name == StringView(PlatformName(p)))
        {
            *out = p;
            return true;
        }
    }
    return false;
}

const char* TargetKindName(TargetKind kind)
{
    switch (kind)
    {
    case TargetKind::Library: return "library";
    case TargetKind::Program: return "program";
    case TargetKind::Test: return "test";
    case TargetKind::Module: return "module";
    case TargetKind::CompileFail: return "compile_fail";
    }
    return "library";
}

const char* ZoneName(Zone zone)
{
    switch (zone)
    {
    case Zone::Production: return "production";
    case Zone::Test: return "test";
    case Zone::Vendored: return "vendored";
    }
    return "production";
}

const Target* TargetSet::Find(StringView name) const
{
    for (const Target& t : targets)
    {
        if (t.name == name)
        {
            return &t;
        }
    }
    return nullptr;
}

bool IsForPlatform(StringView path, Platform platform)
{
    const bool linux = platform == Platform::Linux;
    const bool windows = platform == Platform::Windows;
    const bool macos = platform == Platform::Macos;
    // Directories of the path (not the file name).
    usize start = 0;
    for (usize i = 0; i < path.Length(); ++i)
    {
        if (path[i] != '/')
        {
            continue;
        }
        const StringView part = path.Substring(start, i - start);
        start = i + 1;
        if ((part == "linux" && !linux) || (part == "windows" && !windows) || (part == "macos" && !macos) ||
            (part == "posix" && windows) || (part == "dx12" && !windows) || (part == "metal" && !macos) ||
            (part == "vulkan" && macos) || part == "android" || part == "ios")
        {
            return false;
        }
    }
    StringView stem = StemOf(path);
    if (stem.EndsWith("_test"))
    {
        stem = stem.Substring(0, stem.Length() - 5);
    }
    if ((stem.EndsWith("_linux") && !linux) || (stem.EndsWith("_windows") && !windows) ||
        (stem.EndsWith("_macos") && !macos) || (stem.EndsWith("_posix") && windows))
    {
        return false;
    }
    return true;
}

bool HasEntryPoint(StringView text)
{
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
        while (line.Length() > 0 && (line[0] == ' ' || line[0] == '\t'))
        {
            line = line.Substring(1);
        }
        if (line.StartsWith("int main(") || line.StartsWith("int wmain(") || line.StartsWith("int WINAPI wWinMain(") ||
            line.StartsWith("ENGINE_WINDOWED_PROGRAM("))
        {
            return true;
        }
    }
    return false;
}

void ParseMarkers(StringView file, StringView text, List<Marker>* out, List<ScanProblem>* problems)
{
    constexpr const char* kFlags[] = {"soak",      "display", "crash",     "docs",
                                      "will_fail", "serial",  "soak_form", "soak_form_all"};
    constexpr const char* kValued[] = {"timeout",    "env",        "skip_return_code", "lock", "pass_regex",
                                       "fail_regex", "skip_regex", "build_types",      "stub", "soak_label"};
    const StringView prefix("// vsebuild:");
    usize start = 0;
    vse::u32 number = 0;
    while (start < text.Length())
    {
        usize end = start;
        while (end < text.Length() && text[end] != '\n')
        {
            ++end;
        }
        ++number;
        StringView line = text.Substring(start, end - start);
        start = end + 1;
        while (line.Length() > 0 && (line[0] == ' ' || line[0] == '\t'))
        {
            line = line.Substring(1);
        }
        if (!line.StartsWith(prefix))
        {
            continue;
        }
        Marker marker{MakeText(file), number, List<Text>()};
        // Items are blank-separated; a quoted value (`pass_regex="a b"`) keeps its blanks.
        StringView rest = line.Substring(prefix.Length());
        usize i = 0;
        while (i < rest.Length())
        {
            while (i < rest.Length() && (rest[i] == ' ' || rest[i] == '\t' || rest[i] == '\r'))
            {
                ++i;
            }
            if (i >= rest.Length())
            {
                break;
            }
            const usize item_start = i;
            bool quoted = false;
            while (i < rest.Length() && (quoted || (rest[i] != ' ' && rest[i] != '\t' && rest[i] != '\r')))
            {
                if (rest[i] == '"')
                {
                    quoted = !quoted;
                }
                ++i;
            }
            const StringView item = rest.Substring(item_start, i - item_start);
            const usize eq = item.Find("=");
            const StringView name = item.Substring(0, eq);
            bool known = false;
            if (eq == item.Length())
            {
                for (const char* flag : kFlags)
                {
                    known = known || name == StringView(flag);
                }
            }
            else
            {
                for (const char* valued : kValued)
                {
                    known = known || name == StringView(valued);
                }
            }
            if (!known)
            {
                problems->Push(ScanProblem{
                    true, Concat({file, ":", NumberText(number).View(), ":1: unknown marker item '", item, "'"})});
                continue;
            }
            marker.items.Push(MakeText(item));
        }
        out->Push(vse::Move(marker));
    }
}

bool ScanTree(const vse::io::Path& root, const ModuleMap& map, Platform platform, TargetSet* out, Text* error,
              TargetArch arch)
{
    out->platform = platform;
    out->arch = arch;
    vse::io::FileInfo root_info;
    if (!vse::io::Stat(root, &root_info).Ok() || root_info.type != vse::io::FileType::Directory)
    {
        *error = Concat({"the root ", root.View(), " is not a directory"});
        return false;
    }

    // Every source and header of ours for this platform.
    List<Text> paths;
    for (const char* dir : kScanRoots)
    {
        if (!ListFiles(root, StringView(dir), &paths, error))
        {
            return false;
        }
    }
    // The files that are sources or headers of this platform, read and scanned for includes by jobs.
    List<Text> chosen;
    List<ReadSlot> slots;
    for (const Text& path : paths)
    {
        Language language = Language::Cxx;
        const bool compiled = IsCompiled(path.View(), &language);
        if ((!compiled && !IsHeader(path.View())) || !IsForPlatform(path.View(), platform))
        {
            continue;
        }
        chosen.Push(MakeText(path.View()));
        ReadSlot slot;
        slot.compiled = compiled;
        slots.Push(vse::Move(slot));
    }
    ReadAll(root, chosen, &slots);
    List<ScannedFile> files;
    vse::HashMap<Text, usize, vse::HeapAllocator> file_index(vse::HeapAllocator::Default());
    for (usize k = 0; k < chosen.Size(); ++k)
    {
        const Text& path = chosen[k];
        Language language = Language::Cxx;
        const bool compiled = IsCompiled(path.View(), &language);
        ReadSlot& slot = slots[k];
        if (!slot.ok)
        {
            *error = vse::Move(slot.error);
            return false;
        }
        ScannedFile file;
        file.path = MakeText(path.View());
        file.module = ModuleOfFile(map, path.View());
        file.compiled = compiled;
        file.language = language;
        file.text = vse::Move(slot.text);
        file.includes = vse::Move(slot.includes);
        file.entry = slot.entry;
        if (file.module.Length() == 0)
        {
            if (compiled && !path.View().StartsWith("tests/"))
            {
                Report(out, false, Concat({"no module for ", path.View(), " (add a `module` line to modules.txt)"}));
            }
            continue;
        }
        file_index.Insert(MakeText(path.View()), files.Size());
        files.Push(vse::Move(file));
    }

    // Each file's quoted includes, resolved to the files of the tree (a test file also looks in its own test directory
    // and in tests/support).
    // What is there: the files just listed, and then whatever else is asked about.
    IncludeAnswers answers(vse::HeapAllocator::Default());
    ListedTrees listed(ENGINE_PLATFORM_WINDOWS || ENGINE_PLATFORM_MACOS);
    for (const char* dir : kScanRoots)
    {
        listed.AddRoot(dir);
    }
    for (const Text& path : paths)
    {
        answers.Insert(MakeText(path.View()), true);
        listed.AddFile(path.View());
    }
    for (ScannedFile& file : files)
    {
        List<Text> dirs;
        if (file.path.View().StartsWith("tests/"))
        {
            dirs.Push(MakeText(file.module.View()));
            dirs.Push(MakeText("tests/support"));
        }
        for (const Text& d : map.include_dirs)
        {
            dirs.Push(MakeText(d.View()));
        }
        for (const IncludeLine& inc : file.includes)
        {
            Text target(vse::HeapAllocator::Default());
            if (inc.angled ||
                !ResolveInclude(root, file.path.View(), inc.path.View(), dirs, &target, &answers, &listed))
            {
                continue;
            }
            // The directory the compiler finds it through, as ResolveInclude tried them: the file's own first.
            Text through = MakeText("");
            if (!(JoinNormalized(DirectoryOf(file.path.View()), inc.path.View()) == target.View()))
            {
                for (const Text& d : dirs)
                {
                    if (JoinNormalized(d.View(), inc.path.View()) == target.View())
                    {
                        through = MakeText(d.View());
                        break;
                    }
                }
            }
            const usize* hit = file_index.Find(target);
            if (hit != nullptr)
            {
                file.uses.Push(FileUse{
                    *hit,
                    Concat({file.path.View(), ":", NumberText(inc.line).View(), " includes \"", inc.path.View(), "\""}),
                    vse::Move(through)});
            }
            else if (through.Length() > 0)
            {
                // A file outside the scanned trees (shaders/, include/, third_party/): no link, but its directory.
                AddUnique(&file.outside_dirs, through.View());
            }
        }
    }

    // The targets of each module, in module order.
    List<Text> modules;
    for (const ScannedFile& file : files)
    {
        AddUnique(&modules, file.module.View());
    }
    vse::Sort(vse::Span<Text>(modules.Data(), modules.Size()),
              [](const Text& a, const Text& b) { return a.View() < b.View(); });
    List<Target>& targets = out->targets;
    for (const Text& module : modules)
    {
        List<const ScannedFile*> entries;
        List<const ScannedFile*> others;
        const ScannedFile* any = nullptr;
        for (const ScannedFile& file : files)
        {
            if (!(file.module == module.View()) || !file.compiled)
            {
                continue;
            }
            any = &file;
            (file.entry ? entries : others).Push(&file);
        }
        if (any == nullptr)
        {
            continue;  // headers only: nothing to build
        }
        const bool tests = module.View().StartsWith("tests/");
        const Text dir = ModuleDir(map, module.View());
        const Zone zone = ZoneOf(any->path.View());
        auto make = [&](Text name, TargetKind kind, Text why)
        {
            Target t;
            t.name = vse::Move(name);
            t.kind = kind;
            t.dir = MakeText(dir.View());
            t.module = MakeText(module.View());
            t.zone = zone;
            t.why = vse::Move(why);
            DefaultFlavors(platform, zone, &t.flavors);
            if (!tests && kind == TargetKind::Program)
            {
                // A program of game/ or tools/ is built plain, as CMake builds it (a build file asks for more).
                t.flavors.Clear();
                t.flavors.Push(MakeText("plain"));
            }
            if (tests)
            {
                AddUnique(&t.include_dirs, module.View());
                AddUnique(&t.include_dirs, "tests/support");
            }
            return t;
        };
        auto add_sources = [](Target* t, const List<const ScannedFile*>& from)
        {
            for (const ScannedFile* f : from)
            {
                t->sources.Push(Source{MakeText(f->path.View()), f->language, f->entry});
            }
        };
        if (tests && module == "tests/support")
        {
            Target t = make(LibraryName(module.View()), TargetKind::Library,
                            MakeText("tests/support: the tests' shared helpers"));
            add_sources(&t, others);
            targets.Push(vse::Move(t));
            continue;
        }
        if (tests)
        {
            if (others.Size() > 0)
            {
                Target t = make(
                    Concat({FileNameOf(dir.View()), "_tests"}), TargetKind::Test,
                    Concat({dir.View(), ": the test directory's files without an entry point (Catch2's main)"}));
                add_sources(&t, others);
                targets.Push(vse::Move(t));
            }
            for (const ScannedFile* e : entries)
            {
                Target t = make(ProgramName(dir.View(), e->path.View(), true), TargetKind::Program,
                                Concat({e->path.View(), " defines an entry point"}));
                List<const ScannedFile*> one;
                one.Push(e);
                add_sources(&t, one);
                targets.Push(vse::Move(t));
            }
            continue;
        }
        if (entries.Size() == 0)
        {
            Target t = make(LibraryName(module.View()), TargetKind::Library,
                            Concat({"the map's module '", module.View(), "' has no entry point"}));
            add_sources(&t, others);
            targets.Push(vse::Move(t));
            continue;
        }
        Text lib_name = Concat({FileNameOf(dir.View()), "_lib"});
        if (others.Size() > 0)
        {
            Target t = make(MakeText(lib_name.View()), TargetKind::Library,
                            Concat({"the files the ", NumberText(entries.Size()).View(),
                                    " entry points of the map's module '", module.View(), "' share"}));
            add_sources(&t, others);
            targets.Push(vse::Move(t));
        }
        for (const ScannedFile* e : entries)
        {
            Target t = make(ProgramName(dir.View(), e->path.View(), false), TargetKind::Program,
                            Concat({e->path.View(), " defines an entry point (one of ",
                                    NumberText(entries.Size()).View(), " in the map's module '", module.View(), "')"}));
            List<const ScannedFile*> one;
            one.Push(e);
            add_sources(&t, one);
            if (others.Size() > 0)
            {
                t.links.Push(Link{MakeText(lib_name.View()), Concat({"rule: a program of ", dir.View(), " links ",
                                                                     lib_name.View(), ", the module's other files"})});
            }
            targets.Push(vse::Move(t));
        }
    }

    // Build files.
    List<Text> all;
    for (const char* dir : {"engine", "game", "include", "tools", "tests", "third_party", "shaders", "docs"})
    {
        if (!ListFiles(root, StringView(dir), &all, error))
        {
            return false;
        }
    }
    List<Text> build_paths;
    List<ReadSlot> build_slots;
    for (const Text& path : all)
    {
        if (FileNameOf(path.View()) == "build.conf")
        {
            build_paths.Push(MakeText(path.View()));
            ReadSlot slot;
            slot.parse_build_file = true;
            build_slots.Push(vse::Move(slot));
        }
    }
    ReadAll(root, build_paths, &build_slots);
    for (usize b = 0; b < build_paths.Size(); ++b)
    {
        const Text& path = build_paths[b];
        ReadSlot& read = build_slots[b];
        if (!read.ok)
        {
            *error = vse::Move(read.error);
            return false;
        }
        BuildFile& file = read.build_file;
        for (const BuildFileProblem& p : read.problems)
        {
            Report(out, !p.warning, FormatProblem(p));
        }
        if (!file.dir.View().StartsWith("third_party/") && !file.starts_with_comment)
        {
            Report(out, false,
                   Concat({path.View(), ":1:1: a build file outside third_party/ starts with a comment saying "
                                        "what the scan got wrong and why the layout was not changed"}));
        }
        // A build file in another platform's directory (tests/windows, engine/rhi/dx12) has no target here to describe;
        // it is checked for form above and read on its own platform. (A top-level `platforms` or `architectures` key is
        // another matter: it removes the scan's target of the directory, which ApplyValues does.)
        if (!IsForPlatform(path.View(), platform))
        {
            continue;
        }
        bool removed = false;
        ApplyContext ctx{&root, platform, out, &file, &removed, error};
        List<usize> home;
        for (usize i = 0; i < targets.Size(); ++i)
        {
            if (targets[i].dir == file.dir.View())
            {
                home.Push(i);
            }
        }
        if (home.Size() == 0)
        {
            // A build file for another platform or processor (`platforms = macos`) in a directory the scan made nothing
            // of here describes nothing of this tree.
            const BuildSection::Value* listed = file.top.Find("platforms");
            if ((listed != nullptr && !PlatformListed(listed->items, platform)) || !ArchitectureListed(file.top, arch))
            {
                continue;
            }
            if (file.top.Find("sources") == nullptr)
            {
                if (file.top.values.Size() > 0)
                {
                    Report(out, true,
                           Concat({path.View(), ": the scan made no target in ", file.dir.View(),
                                   ", so the build file needs `sources`"}));
                }
            }
            else
            {
                Target t;
                t.name = MakeText(FileNameOf(file.dir.View()));
                t.dir = MakeText(file.dir.View());
                t.zone = ZoneOf(file.dir.View());
                t.why = Concat({path.View(), " makes it (the scan made no target in ", file.dir.View(), ")"});
                DefaultFlavors(platform, t.zone, &t.flavors);
                targets.Push(vse::Move(t));
                home.Push(targets.Size() - 1);
            }
        }
        // With several targets in the directory, the keys that name one target's sources, kind or name are ambiguous;
        // the shared keys (defines, include directories, exclude, flavors, ...) apply to every one of them.
        BuildSection top;  // the top level, without the keys that are ambiguous here
        for (const BuildSection::Value& v : file.top.values)
        {
            if (home.Size() > 1 && (v.key == "sources" || v.key == "kind" || v.key == "name"))
            {
                Text names(vse::HeapAllocator::Default());
                for (usize i : home)
                {
                    if (names.Length() > 0)
                    {
                        names.Append(", ");
                    }
                    names.Append(targets[i].name.View());
                }
                Report(out, true,
                       Concat({Where(file, v.line).View(), "`", v.key.View(), "` is ambiguous: ", file.dir.View(),
                               " has ", NumberText(home.Size()).View(), " targets (", names.View(),
                               "); give the target its own directory or a [variant] section"}));
                continue;
            }
            top.values.Push(BuildSection::Value{MakeText(v.key.View()), CopyTexts(v.items), v.line});
        }
        for (usize i : home)
        {
            removed = false;
            if (!ApplyValues(ctx, top, &targets[i]))
            {
                return false;
            }
            if (top.values.Size() > 0)
            {
                targets[i].why.Append("; adjusted by ");
                targets[i].why.Append(path.View());
            }
            if (removed)
            {
                targets[i].name = MakeText("");  // dropped below
            }
        }
        // Flavor sections first, so a variant declared anywhere in the file inherits them.
        for (const BuildSection& section : file.sections)
        {
            if (!(section.kind == "flavor"))
            {
                continue;
            }
            for (usize i : home)
            {
                FlavorValues* values = nullptr;
                for (FlavorValues& fv : targets[i].flavor_values)
                {
                    values = fv.flavor == section.name.View() ? &fv : values;
                }
                if (values == nullptr)
                {
                    targets[i].flavor_values.Push(FlavorValues{MakeText(section.name.View()), {}, {}, {}, {}});
                    values = &targets[i].flavor_values[targets[i].flavor_values.Size() - 1];
                }
                for (const BuildSection::Value& v : section.values)
                {
                    // `linux_test_exclude_tags` and the like: the tags left out on that platform only.
                    if ((v.key == "linux_test_exclude_tags" && platform != Platform::Linux) ||
                        (v.key == "windows_test_exclude_tags" && platform != Platform::Windows) ||
                        (v.key == "macos_test_exclude_tags" && platform != Platform::Macos))
                    {
                        continue;
                    }
                    for (const Text& item : v.items)
                    {
                        AddUnique(v.key == "defines"   ? &values->defines
                                  : v.key == "options" ? &values->options
                                                       : &values->test_exclude_tags,
                                  item.View());
                    }
                }
            }
        }
        const Text home_name = MakeText(home.Size() > 0 ? targets[home[0]].name.View() : StringView(""));
        for (const BuildSection& section : file.sections)
        {
            if (section.kind == "variant")
            {
                if (home.Size() == 0)
                {
                    Report(out, true, Concat({Where(file, section.line).View(), "a variant needs a target to vary"}));
                    continue;
                }
                Target t = CloneTarget(targets[home[0]]);
                t.name = MakeText(section.name.View());
                t.variant = true;
                t.why = Concat({path.View(), " [variant.", section.name.View(), "] of ", home_name.View()});
                removed = false;
                if (!ApplyValues(ctx, section, &t))
                {
                    return false;
                }
                // A variant named like a target the scan made of this directory (a program of an entry file) takes
                // its place, also when it renames itself or is `kind = none`: the scan's own is dropped (a target
                // without a name is removed below).
                for (const usize h : home)
                {
                    if (!targets[h].variant && (targets[h].name.View() == section.name.View() ||
                                                (!removed && targets[h].name.View() == t.name.View())))
                    {
                        targets[h].name = MakeText("");
                    }
                }
                if (!removed)
                {
                    if (t.kind == TargetKind::Program && t.zone == Zone::Production &&
                        section.Find("flavors") == nullptr)
                    {
                        t.flavors.Clear();  // a program of game/ or tools/ is plain, as CMake builds it
                        t.flavors.Push(MakeText("plain"));
                    }
                    targets.Push(vse::Move(t));
                }
            }
            else if (section.kind == "step" || section.kind == "test")
            {
                if (section.kind == "step")
                {
                    AddStep(file, section, platform, out);
                }
                else
                {
                    AddTest(file, section, platform, out);
                }
                out->sections.Push(DeclaredSection{MakeText(file.dir.View()), MakeText(section.kind.View()),
                                                   MakeText(section.name.View())});
            }
        }
    }
    for (usize i = targets.Size(); i > 0; --i)
    {
        if (targets[i - 1].name.Length() == 0)
        {
            targets.Remove(i - 1);
        }
    }

    // A step names a program and the target that waits for it, both targets of this platform, and writes something.
    for (const Step& step : out->steps)
    {
        const Target* program = FindTarget(*out, step.program.View());
        const Target* target = FindTarget(*out, step.target.View());
        // A step waits for a target, or belongs to a group a build names (and then waits for nothing).
        const bool placed = step.group.Length() > 0
                                ? step.target.Length() == 0 && FindTarget(*out, step.group.View()) == nullptr
                                : target != nullptr;  // a group named like a target would be shadowed
        if (program == nullptr || program->kind != TargetKind::Program || !placed || step.outputs.Size() == 0)
        {
            Report(
                out, true,
                Concat(
                    {step.dir.View(), "/build.conf: [step.", step.name.View(),
                     "] needs `program` (a program target), `target` (a target) or `group` (not both) and `outputs`; "
                     "program '",
                     step.program.View(), "', target '", step.target.View(), "', group '", step.group.View(), "'"}));
        }
    }

    // A test of a flavor this platform never builds (`host_c_tsan` on Windows, which has no ThreadSanitizer) is not
    // registered here, as CMake leaves it out where ENGINE_HAVE_TSAN is off.
    {
        List<Text> platform_flavors;
        DefaultFlavors(platform, Zone::Production, &platform_flavors);
        for (usize i = out->tests.Size(); i > 0; --i)
        {
            const vse::StringView p = out->tests[i - 1].program.View();
            const bool asan = p.EndsWith("_asan");
            const bool tsan = p.EndsWith("_tsan");
            if ((asan && !InList(platform_flavors, "asan")) || (tsan && !InList(platform_flavors, "tsan")))
            {
                out->tests.Remove(i - 1);
            }
        }
    }

    // A test names a program target of this platform.
    for (const TestSpec& test : out->tests)
    {
        // A program named with its flavor's suffix (`host_c_asan`) is that flavor's executable.
        vse::StringView program_name = test.program.View();
        if (program_name.EndsWith("_asan") || program_name.EndsWith("_tsan"))
        {
            program_name = program_name.Substring(0, program_name.Length() - 5);
        }
        const Target* program = FindTarget(*out, program_name);
        const bool flavored = program_name.Length() != test.program.Length();
        if (flavored && program != nullptr)
        {
            const vse::StringView want = test.program.View().EndsWith("_asan") ? "asan" : "tsan";
            bool has = false;
            for (const Text& f : program->flavors)
            {
                has = has || f.View() == want;
            }
            if (!has)
            {
                Report(out, true,
                       Concat({test.dir.View(), "/build.conf: [test.", test.name.View(), "]: '", program_name,
                               "' is not built in the ", want, " flavor"}));
            }
        }
        bool stubbed = false;
        for (const Text& item : test.items)
        {
            stubbed = stubbed || item.View().StartsWith("stub=") || item.View().StartsWith("stub_unbuilt=");
        }
        for (const TestSpec& other : out->tests)
        {
            if (&other != &test && other.name == test.name)
            {
                Report(out, true,
                       Concat({test.dir.View(), "/build.conf: the test '", test.name.View(), "' is declared twice"}));
                break;
            }
        }
        if (!stubbed && test.program_path.Length() == 0 && (program == nullptr || program->kind != TargetKind::Program))
        {
            Report(out, true,
                   Concat({test.dir.View(), "/build.conf: [test.", test.name.View(),
                           "] needs `program` (a program target); '", test.program.View(), "' is not one"}));
        }
    }

    // The library of each module, after the build files (a library may be renamed or removed there; a variant is never
    // a module's library).
    vse::HashMap<Text, usize, vse::HeapAllocator> library_of(vse::HeapAllocator::Default());  // module -> target index
    for (usize i = 0; i < targets.Size(); ++i)
    {
        const Target& t = targets[i];
        if (t.kind == TargetKind::Library && !t.variant && t.module.Length() > 0)
        {
            library_of.Insert(MakeText(t.module.View()), i);
        }
    }
    vse::HashMap<Text, usize, vse::HeapAllocator> target_index(vse::HeapAllocator::Default());
    for (usize i = 0; i < targets.Size(); ++i)
    {
        target_index.Insert(MakeText(targets[i].name.View()), i);
    }

    // Links follow the includes from each target's final sources: every file they include, and what those include in
    // turn; reaching a file of another module links that module's library and goes on through the library's own
    // sources. A target that reaches `rhi` also reaches `rhi/backends`.
    for (usize ti = 0; ti < targets.Size(); ++ti)
    {
        Target& t = targets[ti];
        List<usize> queue;
        List<bool> queued;
        queued.Resize(files.Size());
        for (usize i = 0; i < queued.Size(); ++i)
        {
            queued[i] = false;
        }
        auto enqueue_target = [&](usize index)
        {
            for (const Source& src : targets[index].sources)
            {
                const usize* at = file_index.Find(src.path);
                if (at != nullptr && !queued[*at])
                {
                    queued[*at] = true;
                    queue.Push(*at);
                }
            }
        };
        if (t.drop_links.Size() > 0)  // a dropped library is not linked, whoever named it (the directory's `links` too)
        {
            List<Link> kept;
            for (Link& l : t.links)
            {
                if (!InList(t.drop_links, l.target.View()))
                {
                    kept.Push(vse::Move(l));
                }
            }
            t.links = vse::Move(kept);
        }
        enqueue_target(ti);
        for (const Link& l : t.links)  // the build file's and the rule's links come first, and are followed too
        {
            if (const usize* at = target_index.Find(l.target))
            {
                enqueue_target(*at);
            }
        }
        List<Text> reached;
        reached.Push(MakeText(t.module.View()));
        auto reach = [&](StringView module, StringView because)
        {
            if (InList(reached, module))
            {
                return;
            }
            reached.Push(MakeText(module));
            const usize* lib = library_of.Find(MakeText(module));
            if (lib == nullptr || *lib == ti)
            {
                return;
            }
            bool present = false;
            for (const Link& l : t.links)
            {
                present = present || l.target == targets[*lib].name.View();
            }
            for (const Text& dropped : t.drop_links)
            {
                present = present || dropped.View() == targets[*lib].name.View();
            }
            if (!present)
            {
                t.links.Push(Link{MakeText(targets[*lib].name.View()), MakeText(because)});
            }
            enqueue_target(*lib);
        };
        for (usize head = 0; head < queue.Size(); ++head)
        {
            const ScannedFile& file = files[queue[head]];
            for (const FileUse& use : file.uses)
            {
                const StringView module = files[use.file].module.View();
                if (!(module == t.module.View()))
                {
                    reach(module, use.because.View());
                    if (module == "rhi" && !t.module.View().StartsWith("rhi"))
                    {
                        reach("rhi/backends", "rule: a target that links rhi links rhi/backends");
                    }
                }
                if (!queued[use.file])
                {
                    queued[use.file] = true;
                    queue.Push(use.file);
                }
            }
        }
        // A module's syslib lines are its library's system libraries, under their probe names (a name the table does
        // not know stays as written, and configure reports it).
        if (t.kind == TargetKind::Library)
        {
            for (const OwnedName& lib : map.syslibs)
            {
                if (lib.module == t.module.View())
                {
                    const char* probe = ProbeNameOfSyslib(lib.name);
                    if (probe != nullptr && platform != Platform::Linux)
                    {
                        continue;  // the table's libraries are the Linux packages (Wayland, X11): not linked elsewhere
                    }
                    AddUnique(&t.system_libs, probe != nullptr ? vse::StringView(probe) : lib.name.View());
                }
            }
        }
    }

    // The include directories each target's compiles use: those its own sources' includes, and what those include in
    // turn, were found through, in the map's order (a test directory's own directories first).
    for (Target& t : targets)
    {
        List<usize> queue;
        List<bool> queued;
        queued.Resize(files.Size());
        for (usize i = 0; i < queued.Size(); ++i)
        {
            queued[i] = false;
        }
        for (const Source& src : t.sources)
        {
            const usize* at = file_index.Find(src.path);
            if (at != nullptr && !queued[*at])
            {
                queued[*at] = true;
                queue.Push(*at);
            }
        }
        List<Text> used;
        for (usize head = 0; head < queue.Size(); ++head)
        {
            for (const Text& d : files[queue[head]].outside_dirs)
            {
                AddUnique(&used, d.View());
            }
            for (const FileUse& use : files[queue[head]].uses)
            {
                if (use.dir.Length() > 0)
                {
                    AddUnique(&used, use.dir.View());
                }
                if (!queued[use.file])
                {
                    queued[use.file] = true;
                    queue.Push(use.file);
                }
            }
        }
        for (const Text& d : t.include_dirs)
        {
            AddUnique(&t.compile_include_dirs, d.View());
        }
        for (const Text& d : map.include_dirs)
        {
            if (InList(used, d.View()))
            {
                AddUnique(&t.compile_include_dirs, d.View());
            }
        }
    }

    // A test executable links Catch2's main where a build file made Catch2's targets. (CMake's `Threads::Threads`,
    // which every Catch2 executable also links, adds nothing where the C library holds the thread functions.)
    bool have_catch_main = false;
    for (const Target& t : targets)
    {
        have_catch_main = have_catch_main || t.name == StringView("Catch2WithMain");
    }
    if (have_catch_main)
    {
        for (Target& t : targets)
        {
            if (t.kind == TargetKind::Test)
            {
                bool linked = false;
                for (const Link& l : t.links)
                {
                    linked = linked || l.target == StringView("Catch2WithMain");
                }
                if (!linked)
                {
                    t.links.Push(
                        Link{MakeText("Catch2WithMain"), MakeText("rule: a test executable links Catch2's main")});
                }
            }
        }
    }

    // Test targets, from their final sources: the death-test child, and the marker lines (each file's parsed once, so a
    // file two targets compile reports its problems once).
    vse::HashMap<Text, List<Marker>, vse::HeapAllocator> markers_of(vse::HeapAllocator::Default());
    for (Target& t : targets)
    {
        if (t.zone != Zone::Test)
        {
            continue;
        }
        bool wants_child = false;
        bool has_child = false;
        for (const Source& src : t.sources)
        {
            has_child = has_child || src.path == StringView(kDeathTestChild);
            const usize* at = file_index.Find(src.path);
            if (at == nullptr)
            {
                continue;
            }
            const StringView text = files[*at].text.View();
            wants_child = wants_child ||
                          (ContainsText(text, "\"debug/death_test.h\"") && ContainsText(text, "RunInChild("));
            const List<Marker>* parsed = markers_of.Find(src.path);
            if (parsed == nullptr)
            {
                List<Marker> fresh;
                ParseMarkers(src.path.View(), text, &fresh, &out->problems);
                markers_of.Insert(MakeText(src.path.View()), vse::Move(fresh));
                parsed = markers_of.Find(src.path);
            }
            for (const Marker& m : *parsed)
            {
                t.markers.Push(Marker{MakeText(m.file.View()), m.line, CopyTexts(m.items)});
            }
        }
        if (t.kind == TargetKind::Test && wants_child && !has_child)
        {
            t.sources.Push(Source{MakeText(kDeathTestChild), Language::Cxx, false});
            t.why.Append("; rule: it runs death tests, so it gets ");
            t.why.Append(kDeathTestChild);
        }
    }

    // Sorted by name; sources sorted by path; a name used twice is an error.
    vse::Sort(vse::Span<Target>(targets.Data(), targets.Size()),
              [](const Target& a, const Target& b) { return a.name.View() < b.name.View(); });
    for (usize i = 0; i < targets.Size(); ++i)
    {
        vse::Sort(vse::Span<Source>(targets[i].sources.Data(), targets[i].sources.Size()),
                  [](const Source& a, const Source& b) { return a.path.View() < b.path.View(); });
        if (i > 0 && targets[i].name == targets[i - 1].name.View())
        {
            Report(out, true,
                   Concat({"two targets are named ", targets[i].name.View(), " (", targets[i - 1].dir.View(), " and ",
                           targets[i].dir.View(), "); a build file's `name` tells them apart"}));
        }
    }
    return true;
}

namespace
{

const char* LanguageName(Language language)
{
    switch (language)
    {
    case Language::C: return "c";
    case Language::Cxx: return "c++";
    case Language::ObjC: return "objc";
    case Language::ObjCxx: return "objc++";
    case Language::Asm: return "asm";
    }
    return "c++";
}

void AppendList(Text* out, StringView label, const List<Text>& items)
{
    if (items.Size() == 0)
    {
        return;
    }
    out->Append("  ");
    out->Append(label);
    out->Append(':');
    for (const Text& item : items)
    {
        out->Append(' ');
        out->Append(item.View());
    }
    out->Append('\n');
}

void DescribeOne(const Target& t, bool reasons, Text* out)
{
    out->Append(Concat({TargetKindName(t.kind), " ", t.name.View(), "\n"}).View());
    out->Append(Concat({"  dir: ", t.dir.View(), "\n"}).View());
    if (t.module.Length() > 0)
    {
        out->Append(Concat({"  module: ", t.module.View(), "\n"}).View());
    }
    out->Append(Concat({"  zone: ", ZoneName(t.zone), "\n"}).View());
    if (reasons)
    {
        out->Append(Concat({"  why: ", t.why.View(), "\n"}).View());
    }
    AppendList(out, "flavors", t.flavors);
    for (const Source& s : t.sources)
    {
        out->Append(Concat({"  source: ", s.path.View()}).View());
        if (s.language != Language::Cxx)
        {
            out->Append(Concat({" (", LanguageName(s.language), ")"}).View());
        }
        if (s.entry)
        {
            out->Append(" (entry point)");
        }
        out->Append('\n');
    }
    for (const Link& l : t.links)
    {
        out->Append(Concat({"  link: ", l.target.View()}).View());
        if (reasons)
        {
            out->Append(Concat({"  <- ", l.because.View()}).View());
        }
        out->Append('\n');
    }
    AppendList(out, "system libraries", t.system_libs);
    AppendList(out, "defines", t.defines);
    AppendList(out, "public defines", t.public_defines);
    AppendList(out, "include dirs", t.include_dirs);
    AppendList(out, "public include dirs", t.public_include_dirs);
    AppendList(out, "compile include dirs", t.compile_include_dirs);
    AppendList(out, "options", t.options);
    AppendList(out, "link options", t.link_options);
    if (!t.unity)
    {
        out->Append("  unity: off\n");
    }
    if (t.sanitize.Length() > 0)
    {
        out->Append(Concat({"  sanitize: ", t.sanitize.View(), "\n"}).View());
    }
    AppendList(out, "test exclude tags", t.test_exclude_tags);
    AppendList(out, "display tags", t.display_tags);
    AppendList(out, "dropped links", t.drop_links);
    AppendList(out, "shared links", t.shared_links);
    if (t.shared_only)
    {
        out->Append("  shared only: yes\n");
    }
    if (t.whole_archive)
    {
        out->Append("  whole archive: yes\n");
    }
    if (t.exports.Length() > 0)
    {
        out->Append(Concat({"  exports: ", t.exports.View(), "\n"}).View());
    }
    AppendList(out, "private system libs", t.private_system_libs);
    AppendList(out, "test labels", t.test_labels);
    if (t.test_label.Length() > 0)
    {
        out->Append(Concat({"  test label: ", t.test_label.View(), "\n"}).View());
    }
    if (t.test_suffix.Length() > 0)
    {
        out->Append(Concat({"  test suffix: ", t.test_suffix.View(), "\n"}).View());
    }
    for (const FlavorValues& fv : t.flavor_values)
    {
        AppendList(out, Concat({fv.flavor.View(), " defines"}).View(), fv.defines);
        AppendList(out, Concat({fv.flavor.View(), " options"}).View(), fv.options);
        AppendList(out, Concat({fv.flavor.View(), " test exclude tags"}).View(), fv.test_exclude_tags);
    }
    if (t.variant)
    {
        out->Append("  variant: yes\n");
    }
    if (t.universal)
    {
        out->Append("  universal: yes\n");
    }
    if (t.dsym >= 0)
    {
        out->Append(t.dsym == 1 ? "  dsym: on\n" : "  dsym: off\n");
    }
    for (const Marker& m : t.markers)
    {
        out->Append(Concat({"  marker: ", m.file.View(), ":", NumberText(m.line).View()}).View());
        for (const Text& item : m.items)
        {
            out->Append(' ');
            out->Append(item.View());
        }
        out->Append('\n');
    }
}

}  // namespace

Text DescribeTargets(const TargetSet& set)
{
    Text out(vse::HeapAllocator::Default());
    for (const Target& t : set.targets)
    {
        DescribeOne(t, false, &out);
    }
    for (const DeclaredSection& d : set.sections)
    {
        out.Append(Concat({"declared ", d.kind.View(), " ", d.name.View(), " in ", d.dir.View(), "\n"}).View());
    }
    for (const ScanProblem& p : set.problems)
    {
        out.Append(p.error ? "error: " : "warning: ");
        out.Append(p.message.View());
        out.Append('\n');
    }
    return out;
}

bool Explain(const TargetSet& set, StringView query, Text* out)
{
    if (const Target* t = set.Find(query))
    {
        DescribeOne(*t, true, out);
        return true;
    }
    bool found = false;
    for (const Target& t : set.targets)
    {
        for (const Source& s : t.sources)
        {
            if (s.path == query)
            {
                out->Append(Concat({query, " is compiled by ", TargetKindName(t.kind), " ", t.name.View(), " (",
                                    t.why.View(), ")\n"})
                                .View());
                found = true;
            }
        }
    }
    if (found)
    {
        return true;
    }
    Text prefix = MakeText(query);
    if (!query.EndsWith("/"))
    {
        prefix.Append('/');
    }
    for (const Target& t : set.targets)
    {
        if (t.dir == query || t.dir.View().StartsWith(prefix.View()))
        {
            DescribeOne(t, true, out);
            found = true;
        }
    }
    if (!found)
    {
        out->Append(Concat({"nothing matches '", query,
                            "': not a target, a compiled source or a directory with targets ", "for this platform\n"})
                        .View());
    }
    return found;
}

}  // namespace vsebuild
