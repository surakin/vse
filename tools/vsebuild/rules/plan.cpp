#include "rules/plan.h"

#include "rules/build_paths.h"
#include "text_fields.h"

#include "algorithm.h"
#include "containers/hash.h"
#include "containers/hash_map.h"
#include "io/directory.h"
#include "lang/initializer_list.h"
#include "string/string.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::usize;

bool IsExecutable(TargetKind kind);

// MSVC's ASan runtime is a DLL the program loads from its own directory, so a program built with it gets the runtime
// copied beside it.
const char* const kAsanRuntimes[] = {"clang_rt.asan_dynamic-x86_64.dll", "clang_rt.asan_dbg_dynamic-x86_64.dll"};

bool NeedsAsanRuntime(const Toolchain& tc, const Target& t, Flavor flavor)
{
    return tc.platform == Platform::Windows && tc.family == CompilerFamily::Msvc && IsExecutable(t.kind) &&
           (flavor == Flavor::Asan || t.sanitize.View() == StringView("address"));
}

// `name` in the directory of `path` (either slash).
Text Beside(StringView path, const char* name)
{
    usize slash = path.Length();
    for (usize i = 0; i < path.Length(); ++i)
    {
        slash = path[i] == '/' || path[i] == '\\' ? i : slash;
    }
    Text out = MakeText(path.Substring(0, slash));
    out.Append('/');
    out.Append(name);
    return out;
}

Text Join(StringView a, StringView b)
{
    Text t = MakeText(a);
    if (t.Length() > 0 && !t.View().EndsWith("/"))
    {
        t.Append('/');
    }
    t.Append(b);
    return t;
}

// A temporary text as the first part (its own conversion to a view is refused while it is a temporary).
Text Join(Text&& a, StringView b)
{
    if (a.Length() > 0 && !a.View().EndsWith("/"))
    {
        a.Append('/');
    }
    a.Append(b);
    return vse::Move(a);
}

bool HasFlavor(const Target& t, Flavor flavor)
{
    for (const Text& f : t.flavors)
    {
        if (f == StringView(FlavorName(flavor)))
        {
            return true;
        }
    }
    return false;
}

bool TreeHasFlavor(const ConfiguredTree& tree, Flavor flavor)
{
    for (const Flavor f : tree.flavors)
    {
        if (f == flavor)
        {
            return true;
        }
    }
    return false;
}

void AddUniqueText(List<Text>* list, StringView value)
{
    for (const Text& t : *list)
    {
        if (t == value)
        {
            return;
        }
    }
    list->Push(MakeText(value));
}

// A define or option of a build file with `${source}` (the root) and `${build}` (the target's build directory)
// replaced.
Text Substituted(const PlanRequest& request, const Target& t, StringView text)
{
    // With `/` separators: a define is often a C string, where a backslash would be an escape.
    const Text build = NormalizePath(View(Join(request.build_dir, t.dir)));
    const Text root = NormalizePath(request.root);
    Text out = MakeText("");
    usize i = 0;
    while (i < text.Length())
    {
        if (text.Substring(i).StartsWith("${source}"))
        {
            out.Append(root);
            i += 9;
        }
        else if (text.Substring(i).StartsWith("${build}"))
        {
            out.Append(build);
            i += 8;
        }
        else
        {
            out.Append(text[i]);
            ++i;
        }
    }
    return out;
}

// An include directory of a build file: from the root, or `${build}/...` under the target's build directory.
Text IncludeDir(const PlanRequest& request, const Target& t, StringView dir)
{
    if (dir.StartsWith("${build}"))
    {
        return Substituted(request, t, dir);
    }
    return Join(request.root, dir);
}

// Where build_paths.h of a flavor is written.
Text BuildPathsDir(const PlanRequest& request, Flavor flavor)
{
    return Join(Join(request.build_dir, "generated"), FlavorName(flavor));
}

// A path of a step: from the root, or `${build}/...` under the step's directory in the build tree.
Text StepPath(const PlanRequest& request, const Step& step, StringView path)
{
    if (path.StartsWith("${build}"))
    {
        Text out = Join(request.build_dir, step.dir);
        out.Append(path.Substring(8));
        return NormalizePath(View(out));
    }
    return Join(request.root, path);
}

// Whether a step belongs to the group `name`.
bool IsStepGroup(const TargetSet& set, StringView name)
{
    for (const Step& s : set.steps)
    {
        if (s.group == name)
        {
            return true;
        }
    }
    return false;
}

// The files the steps of a target write: its compiles wait for them.
void StepOutputs(const TargetSet& set, const PlanRequest& request, const Target& t, List<Text>* out)
{
    for (const Step& s : set.steps)
    {
        if (s.target == t.name.View())
        {
            for (const Text& o : s.outputs)
            {
                out->Push(StepPath(request, s, o.View()));
            }
        }
    }
}

Text FlavoredName(const Target& t, Flavor flavor)
{
    Text name = MakeText(t.name);
    name.Append(FlavorSuffix(flavor));
    return name;
}

Text ObjectDir(const PlanRequest& request, const Target& t, Flavor flavor)
{
    Text leaf = FlavoredName(t, flavor);
    leaf.Append(".dir");
    return Join(Join(request.build_dir, t.dir), leaf);
}

Text OutputPath(const PlanRequest& request, const ConfiguredTree& tree, const Target& t, Flavor flavor)
{
    const Text file = OutputFileName(tree.toolchain, t.kind, View(FlavoredName(t, flavor)));
    return Join(Join(request.build_dir, t.dir), file);
}

StringView ObjectExtension(const ConfiguredTree& tree)
{
    return tree.toolchain.platform == Platform::Windows ? StringView(".obj") : StringView(".o");
}

// The link closure of a target, each library before the libraries it uses; `cycle` when two need each other.
struct Closure
{
    List<const Target*> libraries;
    bool cycle = false;
};

bool CollectClosure(const TargetSet& set, const Target& root, Closure* out, Text* error)
{
    // Depth first, post order: a library is added after everything it links, then the list is reversed.
    struct Frame
    {
        const Target* target;
        usize next_link;
    };
    List<const Target*> done;
    List<const Target*> on_path;
    List<Frame> stack;
    stack.Push(Frame{&root, 0});
    on_path.Push(&root);
    while (stack.Size() > 0)
    {
        Frame& top = stack[stack.Size() - 1];
        if (top.next_link == top.target->links.Size())
        {
            if (top.target != &root)
            {
                done.Push(top.target);
            }
            stack.Pop();
            on_path.Pop();
            continue;
        }
        const Link& link = top.target->links[top.next_link++];
        const Target* dep = set.Find(link.target);
        if (dep == nullptr)
        {
            *error = Concat({"target ", root.name, " links ", link.target, " (", link.because,
                             "), which no directory or build file makes"});
            return false;
        }
        bool seen = false;
        for (const Target* d : done)
        {
            seen = seen || d == dep;
        }
        bool looping = false;
        for (const Target* p : on_path)
        {
            looping = looping || p == dep;
        }
        if (looping)
        {
            out->cycle = true;
            continue;
        }
        if (!seen)
        {
            stack.Push(Frame{dep, 0});
            on_path.Push(dep);
        }
    }
    for (usize i = done.Size(); i > 0; --i)
    {
        out->libraries.Push(done[i - 1]);
    }
    return true;
}

// The flavor a dependency is linked in: the same, else its plain build (vendored code built once for every flavor).
bool DependencyFlavor(const Target& dep, Flavor wanted, Flavor* out)
{
    if (HasFlavor(dep, wanted))
    {
        *out = wanted;
        return true;
    }
    if (HasFlavor(dep, Flavor::Plain))
    {
        *out = Flavor::Plain;
        return true;
    }
    return false;
}

const LibraryProbe* FindProbe(const ProbeResults& probes, StringView name)
{
    for (const LibraryProbe& p : probes.libraries)
    {
        if (p.name == name)
        {
            return &p;
        }
    }
    return nullptr;
}

// The libraries whose public defines and include directories reach a target's compiles: the ones it links itself and
// what those link, except that a `private_links` entry of a dependency  stops there: its headers and
// defines reach the library that names it, not that library's dependents.
List<const Target*> CompileClosure(const TargetSet& set, const Target& root, const List<const Target*>& closure)
{
    List<const Target*> reached;
    List<const Target*> queue;
    queue.Push(&root);
    for (usize i = 0; i < queue.Size(); ++i)
    {
        const Target* from = queue[i];
        for (const Link& l : from->links)
        {
            const Target* dep = set.Find(l.target);
            if (dep == nullptr || (from != &root && l.is_private))
            {
                continue;
            }
            bool seen = false;
            for (const Target* r : reached)
            {
                seen = seen || r == dep;
            }
            if (!seen)
            {
                reached.Push(dep);
                queue.Push(dep);
            }
        }
    }
    List<const Target*> out;
    for (const Target* c : closure)
    {
        for (const Target* r : reached)
        {
            if (r == c)
            {
                out.Push(c);
                break;
            }
        }
    }
    return out;
}

// `${file:<target>}` in a define: the absolute file the target links to in the flavor being compiled (a host names the
// shared library and the plugins it loads), and `${filename:<target>}`: its name alone; a target without that flavor
// gives its plain file. An unknown target leaves the text as it is, and the compile then fails on it.
Text WithTargetFiles(const ConfiguredTree& tree, const PlanRequest& request, const TargetSet& set, Flavor flavor,
                     const Text& text)
{
    Text out = MakeText("");
    usize i = 0;
    while (i < text.Length())
    {
        const StringView rest = text.View().Substring(i);
        const bool whole = rest.StartsWith("${file:");
        const bool leaf = rest.StartsWith("${filename:");
        usize end = 0;
        const usize open = whole ? 7 : 11;
        if (whole || leaf)
        {
            end = open;
            while (end < rest.Length() && rest[end] != '}')
            {
                ++end;
            }
        }
        const Target* target = end > 0 && end < rest.Length() ? set.Find(rest.Substring(open, end - open)) : nullptr;
        if (target != nullptr)
        {
            // A target that has no build in this flavor (a plugin built once) is the plain one.
            Flavor of = Flavor::Plain;
            for (const Text& f : target->flavors)
            {
                if (f.View() == StringView(FlavorName(flavor)))
                {
                    of = flavor;
                }
            }
            const Text file = leaf ? OutputFileName(tree.toolchain, target->kind, FlavoredName(*target, of).View())
                                   : NormalizePath(OutputPath(request, tree, *target, of).View());
            out.Append(file.View());
            i += end + 1;
        }
        else
        {
            out.Append(text.View()[i]);
            ++i;
        }
    }
    return out;
}

// The compile settings of a target in a flavor (those of every source; the source and object are set per compile).
void TargetCompileSpec(const ConfiguredTree& tree, const ProbeResults& probes, const PlanRequest& request,
                       const TargetSet& set, const Target& t, const List<const Target*>& closure, Flavor flavor,
                       CompileSpec* spec)
{
    const List<const Target*> visible = CompileClosure(set, t, closure);
    spec->zone = t.zone;
    spec->flavor = flavor;
    spec->sanitize = MakeText(t.sanitize);
    spec->pic = tree.choices.shared || t.kind == TargetKind::Module;
    spec->hidden = tree.choices.shared && (t.kind != TargetKind::Module || t.whole_archive);
    spec->universal = t.universal;
    spec->defines.Clear();
    spec->include_dirs.Clear();
    spec->options.Clear();
    spec->flavor_options.Clear();
    for (const Text& d : tree.defines)
    {
        AddUniqueText(&spec->defines, d);
    }
    for (const Text& d : t.defines)
    {
        AddUniqueText(&spec->defines, View(Substituted(request, t, d)));
    }
    for (const Text& d : t.public_defines)
    {
        AddUniqueText(&spec->defines, View(Substituted(request, t, d)));
    }
    if (!tree.choices.jit)
    {
        for (const Text& d : t.nojit_defines)
        {
            AddUniqueText(&spec->defines, View(Substituted(request, t, d)));
        }
        for (const Text& d : t.nojit_public_defines)
        {
            AddUniqueText(&spec->defines, View(Substituted(request, t, d)));
        }
    }
    for (const FlavorValues& fv : t.flavor_values)
    {
        if (fv.flavor == StringView(FlavorName(flavor)))
        {
            for (const Text& d : fv.defines)
            {
                AddUniqueText(&spec->defines, View(Substituted(request, t, d)));
            }
        }
    }
    for (const Target* dep : visible)
    {
        for (const Text& d : dep->public_defines)
        {
            AddUniqueText(&spec->defines, View(Substituted(request, *dep, d)));
        }
        if (!tree.choices.jit)
        {
            for (const Text& d : dep->nojit_public_defines)
            {
                AddUniqueText(&spec->defines, View(Substituted(request, *dep, d)));
            }
        }
    }
    for (Text& d : spec->defines)
    {
        if (d.View().Contains("${file"))
        {
            d = WithTargetFiles(tree, request, set, flavor, d);
        }
    }
    for (const FeatureDefine& fd : probes.defines)
    {
        bool applies = fd.target == t.name.View();
        for (const Target* dep : visible)
        {
            applies = applies || (fd.exported && fd.target == dep->name.View());
        }
        if (applies)
        {
            AddUniqueText(&spec->defines, fd.define);
        }
    }
    if (request.build_paths_table.Length() > 0 && t.zone != Zone::Vendored)
    {
        AddUniqueText(&spec->include_dirs, View(BuildPathsDir(request, flavor)));  // build_paths.h
    }
    for (const Text& d : t.compile_include_dirs)
    {
        AddUniqueText(&spec->include_dirs, View(IncludeDir(request, t, d)));
    }
    for (const Text& d : t.public_include_dirs)
    {
        AddUniqueText(&spec->include_dirs, View(IncludeDir(request, t, d)));
    }
    for (const Target* dep : visible)
    {
        for (const Text& d : dep->public_include_dirs)
        {
            AddUniqueText(&spec->include_dirs, View(IncludeDir(request, *dep, d)));
        }
    }
    auto probe_dirs = [&](const Target& from)
    {
        for (const Text& lib : from.system_libs)
        {
            if (const LibraryProbe* p = FindProbe(probes, lib))
            {
                for (const Text& d : p->include_dirs)
                {
                    AddUniqueText(&spec->include_dirs, d);
                }
            }
        }
    };
    probe_dirs(t);
    for (const Text& lib : t.private_system_libs)
    {
        if (const LibraryProbe* p = FindProbe(probes, lib))
        {
            for (const Text& d : p->include_dirs)
            {
                AddUniqueText(&spec->include_dirs, d);
            }
        }
    }
    for (const Target* dep : visible)
    {
        probe_dirs(*dep);
    }
    for (const Text& o : t.options)
    {
        spec->options.Push(Substituted(request, t, o));
    }
    for (const FlavorValues& fv : t.flavor_values)
    {
        if (fv.flavor == StringView(FlavorName(flavor)))
        {
            for (const Text& o : fv.options)
            {
                spec->flavor_options.Push(Substituted(request, t, o));
            }
        }
    }
}

StringView UnityExtension(Language language)
{
    switch (language)
    {
    case Language::C: return "c";
    case Language::Cxx: return "cxx";
    case Language::ObjC: return "m";
    case Language::ObjCxx: return "mm";
    case Language::Asm: return "S";
    }
    return "cxx";
}

bool UnityExcluded(const Target& t, StringView path)
{
    for (const Text& pattern : t.unity_exclude)
    {
        if (vse::io::MatchesWildcard(pattern, path))
        {
            return true;
        }
    }
    return false;
}

// One translation unit of a target: a source alone or a unity file of several.
struct Unit
{
    Language language = Language::Cxx;
    Text file = MakeText("");  // absolute: the source, or the unity file
    List<Text> sources;        // absolute
    Text object = MakeText("");
    bool unity = false;
    bool prebuilt = false;  // an object a step writes: linked as it is, compiled by no command
};

void TargetUnits(const ConfiguredTree& tree, const PlanRequest& request, const Target& t, Flavor flavor,
                 List<Unit>* units, List<GeneratedFile>* generated)
{
    const Text obj_dir = ObjectDir(request, t, flavor);
    // Vendored code is never merged: it is not ours to rename symbols in when two of its files clash.
    const bool unity = tree.choices.unity && t.unity && t.kind != TargetKind::Module && t.zone != Zone::Vendored;
    // What steps write and the target compiles (`.S`, `.c`) or links as it is (`.obj`, `.o`): never batched.
    for (const Text& g : t.generated_sources)
    {
        const StringView path = g.View();
        const StringView rel = path.StartsWith("${build}/") ? path.Substring(9) : path;
        Unit u;
        u.file = Substituted(request, t, path);
        u.sources.Push(MakeText(u.file));
        u.prebuilt = path.EndsWith(".obj") || path.EndsWith(".o");
        u.language = path.EndsWith(".S")                                                        ? Language::Asm
                     : (path.EndsWith(".cpp") || path.EndsWith(".cc") || path.EndsWith(".cxx")) ? Language::Cxx
                                                                                                : Language::C;
        u.object = u.prebuilt ? MakeText(u.file) : Join(obj_dir, rel);
        if (!u.prebuilt)
        {
            u.object.Append(ObjectExtension(tree));
        }
        units->Push(vse::Move(u));
    }
    // One translation unit for each public header named by `header_check`: it includes only that header, so a header
    // that does not stand alone fails to compile (the file is `<target's directory>/header_check_<name>.cpp` in the
    // build tree, the include path is the header's path under `engine/`).
    for (const Text& header : t.header_check_files)
    {
        const StringView path = header.View();
        // the file's name without its directory and extension, the name (two headers of one name in one
        // target would share a file: the globs of a target name one directory)
        usize start = 0;
        usize stop = path.Length();
        for (usize i = 0; i < path.Length(); ++i)
        {
            if (path[i] == '/')
            {
                start = i + 1;
            }
        }
        for (usize i = start; i < path.Length(); ++i)
        {
            if (path[i] == '.')
            {
                stop = i;
            }
        }
        Text name = MakeText("header_check_");
        name.Append(path.Substring(start, stop - start));
        name.Append(".cpp");
        const Text rel = Join(t.dir, name.View());
        GeneratedFile g;
        g.path = Join(request.build_dir, rel.View());
        g.text = MakeText("#include \"");
        g.text.Append(path.StartsWith("engine/") ? path.Substring(7) : path);
        g.text.Append("\"\n");
        Unit u;
        u.language = Language::Cxx;
        u.file = MakeText(g.path);
        u.sources.Push(MakeText(u.file));
        u.object = Join(obj_dir, rel.View());
        u.object.Append(ObjectExtension(tree));
        units->Push(vse::Move(u));
        if (generated != nullptr)  // a null list: only the objects are wanted
        {
            generated->Push(vse::Move(g));
        }
    }
    for (const Language language : {Language::C, Language::Cxx, Language::ObjC, Language::ObjCxx, Language::Asm})
    {
        List<Text> batched;
        for (const Source& s : t.sources)
        {
            if (s.language != language)
            {
                continue;
            }
            if (unity && !UnityExcluded(t, s.path))
            {
                batched.Push(MakeText(s.path));  // the scan keeps sources sorted by path
                continue;
            }
            Unit u;
            u.language = language;
            u.file = Join(request.root, s.path);
            u.sources.Push(MakeText(u.file));
            u.object = Join(obj_dir, s.path);
            u.object.Append(ObjectExtension(tree));
            units->Push(vse::Move(u));
        }
        List<List<Text>> batches;
        UnityBatches(batched, &batches);
        for (usize b = 0; b < batches.Size(); ++b)
        {
            vse::StringBuilder<vse::HeapAllocator> name(vse::HeapAllocator::Default());
            name.Append("unity_")
                .AppendUInt(b)
                .Append('_')
                .Append(UnityExtension(language))
                .Append('.')
                .Append(UnityExtension(language));
            Unit u;
            u.language = language;
            u.unity = true;
            u.file = Join(obj_dir, name.View());
            u.object = MakeText(u.file);
            u.object.Append(ObjectExtension(tree));
            Text text = MakeText("/* generated by vsebuild: one translation unit of ");
            text.Append(t.name);
            text.Append(" */\n");
            for (const Text& s : batches[b])
            {
                const Text abs = Join(request.root, s);
                text.Append("#include \"");
                text.Append(abs);
                text.Append("\"\n");
                u.sources.Push(MakeText(abs));
            }
            if (generated != nullptr)
            {
                generated->Push(GeneratedFile{MakeText(u.file), vse::Move(text)});
            }
            units->Push(vse::Move(u));
        }
    }
}

// Whether every source of a target is C or assembly (such a program links with the C compiler).
bool IsCOnly(const Target& t)
{
    for (const Source& s : t.sources)
    {
        if (s.language != Language::C && s.language != Language::Asm)
        {
            return false;
        }
    }
    for (const Text& g : t.generated_sources)
    {
        if (g.View().EndsWith(".cpp") || g.View().EndsWith(".cc") || g.View().EndsWith(".cxx"))
        {
            return false;
        }
    }
    return t.sources.Size() > 0 || t.generated_sources.Size() > 0;
}

bool IsExecutable(TargetKind kind)
{
    return kind == TargetKind::Program || kind == TargetKind::Test;
}

class Planner
{
public:
    Planner(const TargetSet& set, const ConfiguredTree& tree, const ProbeResults& probes, const PlanRequest& request,
            BuildPlan* out)
        : set_(set), tree_(tree), probes_(probes), request_(request), out_(out)
    {
    }

    // Plans a target in a flavor (and, first, what it links). Returns false with `error`.
    bool Plan(const Target& t, Flavor flavor, Text* error)
    {
        const bool outer_host = cur_host_;
        const bool ok = PlanOne(t, flavor, error);
        cur_host_ = outer_host;
        return ok;
    }

    bool PlanOne(const Target& t, Flavor flavor, Text* error)
    {
        const Text key = Concat({t.name, "|", FlavorName(flavor)});
        if (planned_.Find(key) != nullptr)
        {
            return true;
        }
        planned_.Insert(MakeText(key), true);
        Closure closure;
        if (!CollectClosure(set_, t, &closure, error))
        {
            return false;
        }
        List<Flavor> dep_flavors;
        for (const Target* dep : closure.libraries)
        {
            Flavor f = Flavor::Plain;
            if (!DependencyFlavor(*dep, flavor, &f))
            {
                *error = Concat({"target ", t.name, " links ", dep->name, ", which is not built in the ",
                                 FlavorName(flavor), " flavor"});
                return false;
            }
            dep_flavors.Push(f);
            if (dep->kind == TargetKind::Library && !Plan(*dep, f, error))
            {
                return false;
            }
        }
        if (tree_.toolchain.platform == Platform::Macos && t.kind == TargetKind::Library && !UniqueBaseNames(t, error))
        {
            return false;
        }
        CompileSpec spec;
        TargetCompileSpec(tree_, probes_, request_, set_, t, closure.libraries, flavor, &spec);
        List<Unit> units;
        TargetUnits(tree_, request_, t, flavor, &units, &out_->generated);
        List<Text> objects;
        cur_host_ = t.host;
        List<Text> used_names;
        List<Text> used_outputs;  // planned before cur_order_only_ is filled: planning a used target reuses that list
        for (const Text& used : t.uses)
        {
            used_names.Push(MakeText(used));
        }
        for (const FlavorValues& fv : t.flavor_values)
        {
            if (fv.flavor == StringView(FlavorName(flavor)))
            {
                for (const Text& used : fv.uses)
                {
                    used_names.Push(MakeText(used));
                }
            }
        }
        for (const Text& used : used_names)
        {
            const Target* u = set_.Find(used.View());
            if (u == nullptr)
            {
                *error = Concat({"target ", t.name, " uses ", used, ", which the scan does not know"});
                return false;
            }
            const Flavor uf = Flavor::Plain;  // build_paths.h names the plain build of a program
            if (!HasFlavor(*u, uf))
            {
                *error = Concat({"target ", t.name, " uses ", u->name, ", which has no plain build"});
                return false;
            }
            if (!Plan(*u, uf, error))
            {
                return false;
            }
            used_outputs.Push(OutputPath(request_, tree_, *u, uf));
        }
        // A file a define names (`${file:<target>}`: the shared library and the plugins a host loads) is built before
        // the host: the path is compiled in and the test runs the host alone.
        for (const Text& d : t.defines)
        {
            for (usize from = 0; from < d.Length();)
            {
                const usize hit = d.View().Substring(from).Find("${file");
                if (hit == d.View().Substring(from).Length())
                {
                    break;
                }
                const usize at = from + hit;
                from = at + 1;
                const usize open = d.View().Substring(at).StartsWith("${filename:") ? 11 : 7;
                usize end = at + open;
                while (end < d.Length() && d.View()[end] != '}')
                {
                    ++end;
                }
                const Target* named = end < d.Length() ? set_.Find(d.View().Substring(at + open, end - at - open))
                                                       : nullptr;
                if (named == nullptr)
                {
                    continue;
                }
                Flavor of = Flavor::Plain;
                for (const Text& f : named->flavors)
                {
                    if (f.View() == StringView(FlavorName(flavor)))
                    {
                        of = flavor;
                    }
                }
                if (!Plan(*named, of, error))
                {
                    return false;
                }
                used_outputs.Push(OutputPath(request_, tree_, *named, of));
            }
        }
        cur_host_ = t.host;
        cur_order_only_.Clear();
        StepOutputs(set_, request_, t, &cur_order_only_);
        List<Text> dep_outputs;
        for (const Target* dep : closure.libraries)
        {
            StepOutputs(set_, request_, *dep, &dep_outputs);  // a generated header of a library it includes
        }
        for (const Text& o : dep_outputs)
        {
            AddUniqueText(&cur_order_only_, o.View());
        }
        for (const Text& o : used_outputs)
        {
            cur_order_only_.Push(MakeText(o));
        }
        for (Unit& u : units)
        {
            if (!u.prebuilt)
            {
                AddCompile(spec, u);
            }
            objects.Push(MakeText(u.object));
        }
        if (!PlanSteps(t, error))
        {
            return false;
        }
        const Text output = OutputPath(request_, tree_, t, flavor);
        out_->outputs.Push(PlannedOutput{FlavoredName(t, flavor), t.kind, flavor, MakeText(output)});
        if (t.kind == TargetKind::Library)
        {
            AddArchive(t, flavor, objects, output);
            return true;
        }
        LinkSpec link;
        link.kind = t.kind;
        link.flavor = flavor;
        link.sanitize = MakeText(t.sanitize);
        link.objects = vse::Move(objects);
        link.group = closure.cycle;
        link.c_only = IsCOnly(t);
        link.universal = t.universal;
        for (const Target* dep : closure.libraries)
        {
            link.c_only = link.c_only && IsCOnly(*dep);
        }
        link.output = MakeText(output);
        for (const Text& o : t.link_options)
        {
            link.options.Push(Substituted(request_, t, o));
        }
        if (t.exports.Length() > 0 && !AddExports(t, flavor, &link, error))
        {
            return false;
        }
        List<Text> system_names;
        auto add_system = [&](const Target& from)
        {
            for (const Text& lib : from.system_libs)
            {
                system_names.Push(MakeText(lib));  // repeats stay: the last of each is the one that counts
            }
        };
        add_system(t);
        for (usize i = 0; i < closure.libraries.Size(); ++i)
        {
            const Target* dep = closure.libraries[i];
            if (dep->kind == TargetKind::Library)
            {
                link.libraries.Push(OutputPath(request_, tree_, *dep, dep_flavors[i]));
                if (t.whole_archive && dep->zone != Zone::Vendored)
                {
                    link.whole_libraries.Push(MakeText(link.libraries[link.libraries.Size() - 1]));
                }
            }
            add_system(*dep);
        }
        for (const Text& name : t.shared_links)
        {
            // A shared library of ours, linked by its file with the run-time search path of its directory (the
            // library goes with the program: no install step).
            const Target* lib = set_.Find(name.View());
            if (lib == nullptr || lib->kind != TargetKind::Module)
            {
                *error = Concat({"target ", t.name, " shared_links ", name, ", which is not a module target"});
                return false;
            }
            const Text file = OutputPath(request_, tree_, *lib, flavor);
            link.system_items.Push(MakeText(file));
            link.extra_inputs.Push(MakeText(file));
            if (tree_.toolchain.platform != Platform::Windows)
            {
                const Text dir = Join(request_.build_dir, lib->dir);
                link.system_items.Push(Concat({"-Wl,-rpath,", dir.View()}));
            }
        }
        for (const Text& name : system_names)
        {
            const LibraryProbe* p = FindProbe(probes_, name);
            if (p == nullptr)
            {
                *error = Concat({"target ", t.name, " needs the system library ", name,
                                 ", which configure did not probe (run vsebuild configure again)"});
                return false;
            }
            for (const Text& item : p->link_items)
            {
                link.system_items.Push(MakeText(item));
            }
        }
        // A system library is named after everything that uses it: of a repeated item, the
        // last one stays (a static library listed later may still need `-ldl`). `-framework NAME` is one item of two
        // words: the pair repeats or stays together, never the flag alone.
        List<Text> pieces;  // each item, or a `-framework` and its name joined by a blank
        for (usize i = 0; i < link.system_items.Size(); ++i)
        {
            if (link.system_items[i].View() == StringView("-framework") && i + 1 < link.system_items.Size())
            {
                pieces.Push(Concat({"-framework ", link.system_items[i + 1].View()}));
                ++i;
            }
            else
            {
                pieces.Push(MakeText(link.system_items[i].View()));
            }
        }
        List<Text> last_only;
        for (usize i = pieces.Size(); i > 0; --i)
        {
            AddUniqueText(&last_only, pieces[i - 1]);
        }
        link.system_items.Clear();
        for (usize i = last_only.Size(); i > 0; --i)
        {
            const StringView unit = last_only[i - 1].View();
            if (unit.StartsWith("-framework "))
            {
                link.system_items.Push(MakeText("-framework"));
                link.system_items.Push(MakeText(unit.Substring(11, unit.Length() - 11)));
            }
            else
            {
                link.system_items.Push(MakeText(unit));
            }
        }
        AddLink(t, flavor, link);
        return true;
    }

private:
    const Toolchain& Tc() const
    {
        return cur_host_ && tree_.has_host_toolchain ? tree_.host_toolchain : tree_.toolchain;
    }

    // The steps that write what `t` needs: each once, after the host program it runs is planned.
    bool PlanSteps(const Target& t, Text* error) { return PlanStepsOf(t.name.View(), false, error); }

public:
    // The steps of the group a build names (`vsebuild build shaders`): they wait for nothing and nothing waits for
    // them.
    bool PlanGroup(StringView group, Text* error) { return PlanStepsOf(group, true, error); }

private:
    bool PlanStepsOf(StringView owner, bool group, Text* error)
    {
        for (const Step& s : set_.steps)
        {
            if ((group ? s.group != owner : s.target != owner) ||
                planned_steps_.Find(Concat({s.dir, "|", s.name})) != nullptr)
            {
                continue;
            }
            planned_steps_.Insert(Concat({s.dir, "|", s.name}), true);
            const Target* program = set_.Find(s.program);
            if (program == nullptr || program->kind != TargetKind::Program)
            {
                *error = Concat(
                    {"step ", s.name, " (", s.dir, ") runs ", s.program, ", which is not a program target"});
                return false;
            }
            const bool saved_host = cur_host_;
            List<Text> saved_order = vse::Move(cur_order_only_);
            const bool ok = Plan(*program, Flavor::Plain, error);
            cur_host_ = saved_host;
            cur_order_only_ = vse::Move(saved_order);
            if (!ok)
            {
                return false;
            }
            const Text exe = OutputPath(request_, tree_, *program, Flavor::Plain);
            BuildNode n;
            n.command.Push(MakeText(exe));
            for (const Text& i : s.inputs)
            {
                n.inputs.Push(StepPath(request_, s, i.View()));
            }
            n.inputs.Push(MakeText(exe));
            for (const Text& o : s.outputs)
            {
                n.outputs.Push(StepPath(request_, s, o.View()));
            }
            const Text build = NormalizePath(View(Join(request_.build_dir, s.dir)));
            const Text dir = NormalizePath(View(Join(request_.root, s.dir)));
            const Text root = NormalizePath(request_.root);
            Text missing = MakeText("");  // a program the step names that the probes did not find
            auto expand = [&](StringView item, List<Text>* out)
            {
                if (item == StringView("${in}"))
                {
                    for (usize k = 0; k + 1 < n.inputs.Size(); ++k)
                    {
                        out->Push(MakeText(n.inputs[k]));
                    }
                    return;
                }
                if (item == StringView("${out}"))
                {
                    for (const Text& o : n.outputs)
                    {
                        out->Push(MakeText(o));
                    }
                    return;
                }
                Text text = MakeText("");
                for (usize i = 0; i < item.Length();)
                {
                    if (item.Substring(i).StartsWith("${source}"))
                    {
                        text.Append(root);
                        i += 9;
                    }
                    else if (item.Substring(i).StartsWith("${build}"))
                    {
                        text.Append(build);
                        i += 8;
                    }
                    else if (item.Substring(i).StartsWith("${dir}"))
                    {
                        text.Append(dir);
                        i += 6;
                    }
                    else if (item.Substring(i).StartsWith("${slangc_version}"))
                    {
                        // The record: "v<version>" on every platform.
                        StringView version;
                        for (const ProgramProbe& p : probes_.programs)
                        {
                            if (p.name == StringView("slangc"))
                            {
                                version = p.version.View();
                            }
                        }
                        if (version.Length() == 0)
                        {
                            missing = MakeText("slangc");
                        }
                        text.Append('v');
                        text.Append(version.StartsWith("v") ? version.Substring(1) : version);
                        i += 17;
                    }
                    else if (item.Substring(i).StartsWith("${slangc}") || item.Substring(i).StartsWith("${spirv_val}"))
                    {
                        const bool slang = item.Substring(i).StartsWith("${slangc}");
                        const char* const name = slang ? "slangc" : "spirv-val";
                        Text found = MakeText("");
                        for (const ProgramProbe& p : probes_.programs)
                        {
                            if (p.name == StringView(name))
                            {
                                found = MakeText(p.path.View());
                            }
                        }
                        if (slang && found.Length() == 0)
                        {
                            found = MakeText(probes_.slangc.View());
                        }
                        if (found.Length() == 0 && slang)
                        {
                            missing = MakeText(name);
                        }
                        text.Append(found);
                        i += slang ? 9 : 12;
                    }
                    else
                    {
                        text.Append(item[i]);
                        ++i;
                    }
                }
                out->Push(vse::Move(text));
            };
            // `${jit_arguments}` stands for the step's JIT arguments (nothing without the JIT), each expanded like the
            // others.
            for (const Text& a : s.arguments)
            {
                if (a.View() == StringView("${jit_arguments}"))
                {
                    for (usize k = 0; tree_.choices.jit && k < s.jit_arguments.Size(); ++k)
                    {
                        expand(s.jit_arguments[k].View(), &n.command);
                    }
                    continue;
                }
                expand(a.View(), &n.command);
            }
            if (missing.Length() > 0)
            {
                *error = Concat({"step ", s.name, " (", s.dir, ") needs ", missing,
                                 ", which configure did not find (set ENGINE_SLANGC to the slangc of BUILD.md)"});
                return false;
            }
            n.description = Concat({"generate ", s.dir, ": ", s.name});
            out_->graph.Add(vse::Move(n));
        }
        return true;
    }

    bool UniqueBaseNames(const Target& t, Text* error)
    {
        // libtool and dsymutil keep one member per file name: two sources with the same name in one library lose one.
        for (usize i = 0; i < t.sources.Size(); ++i)
        {
            for (usize k = i + 1; k < t.sources.Size(); ++k)
            {
                const StringView a = t.sources[i].path;
                const StringView b = t.sources[k].path;
                const StringView an = a.Substring(a.LastIndexOf('/') == a.Length() ? 0 : a.LastIndexOf('/') + 1);
                const StringView bn = b.Substring(b.LastIndexOf('/') == b.Length() ? 0 : b.LastIndexOf('/') + 1);
                if (an == bn)
                {
                    *error = Concat({"library ", t.name, " has two sources named ", an, " (", a, " and ", b,
                                     "): macOS archives keep one of them; rename one"});
                    return false;
                }
            }
        }
        return true;
    }

    void Rsp(StringView rsp_path, BuildNode* node)
    {
        Text text = MakeText("");
        if (UseResponseFile(Tc(), &node->command, rsp_path, &text))
        {
            node->hash_extra.Append(text);
            out_->generated.Push(GeneratedFile{MakeText(rsp_path), vse::Move(text)});
        }
    }

    void AddCompile(const CompileSpec& base, const Unit& u)
    {
        CompileSpec spec;
        spec.language = u.language;
        spec.zone = base.zone;
        spec.flavor = base.flavor;
        spec.sanitize = MakeText(base.sanitize);
        spec.pic = base.pic;
        spec.hidden = base.hidden;
        spec.universal = base.universal;
        for (const Text& d : base.defines)
        {
            spec.defines.Push(MakeText(d));
        }
        for (const Text& d : base.include_dirs)
        {
            spec.include_dirs.Push(MakeText(d));
        }
        for (const Text& o : base.options)
        {
            spec.options.Push(MakeText(o));
        }
        for (const Text& o : base.flavor_options)
        {
            spec.flavor_options.Push(MakeText(o));
        }
        spec.source = MakeText(u.file);
        spec.object = MakeText(u.object);
        spec.depfile = MakeText(u.object);
        spec.depfile.Append(".d");
        BuildNode n;
        CompileCommand(Tc(), tree_.choices, spec, &n.command, &n.deps);
        if (n.deps == DepsKind::Depfile)
        {
            n.depfile = MakeText(spec.depfile);
        }
        else
        {
            n.show_includes_prefix = MakeText("Note: including file:");
        }
        Text rsp = MakeText(u.object);
        rsp.Append(".rsp");
        Rsp(rsp, &n);
        const StringView shown = u.file.View().StartsWith(request_.root.View())
                                     ? u.file.View().Substring(request_.root.Length() + 1)
                                     : u.file.View();
        n.description = Concat({"compile ", shown});
        if (base.flavor != Flavor::Plain)
        {
            n.description.Append(View(Concat({" (", FlavorName(base.flavor), ")"})));
        }
        n.inputs.Push(MakeText(u.file));
        if (u.unity)
        {
            for (const Text& s : u.sources)
            {
                n.inputs.Push(MakeText(s));
            }
        }
        n.outputs.Push(MakeText(u.object));
        for (const Text& o : cur_order_only_)
        {
            n.order_only.Push(MakeText(o));
        }
        out_->graph.Add(vse::Move(n));
    }

    void AddArchive(const Target& t, Flavor flavor, const List<Text>& objects, const Text& output)
    {
        BuildNode n;
        Text temp = MakeText(output);
        temp.Append(".tmp");
        ArchiveCommand(Tc(), objects, temp, &n.command);
        Text rsp = ObjectDir(request_, t, flavor);
        rsp.Append("/archive.rsp");
        Rsp(rsp, &n);
        const Text file = OutputFileName(tree_.toolchain, t.kind, View(FlavoredName(t, flavor)));
        n.description = Concat({"archive ", file});
        for (const Text& o : objects)
        {
            n.inputs.Push(MakeText(o));
        }
        n.outputs.Push(MakeText(output));
        n.renames.Push(vse::Move(temp));
        n.renames.Push(MakeText(output));
        out_->graph.Add(vse::Move(n));
    }

    // The export list of a shared library: the version script (Linux), the symbol list (macOS) or the `.def` (Windows),
    // written from `abi/engine.exports` beside the library's objects, and the link option that names it.
    bool AddExports(const Target& t, Flavor flavor, LinkSpec* link, Text* error)
    {
        Text major = MakeText("");
        List<Text> symbols;
        const ExportList* list = nullptr;
        for (const ExportList& e : request_.exports)
        {
            if (e.path == t.exports)
            {
                list = &e;
            }
        }
        if (list == nullptr || list->text.Length() == 0)
        {
            *error = Concat({"target ", t.name, " exports ", t.exports, ", which cannot be read"});
            return false;
        }
        const StringView text = list->text.View();
        StringView rest = text;
        while (rest.Length() > 0)
        {
            const usize end = rest.IndexOf('\n');
            StringView line = end == rest.Length() ? rest : rest.Substring(0, end);
            rest = end == rest.Length() ? StringView("") : rest.Substring(end + 1);
            usize first = 0;
            while (first < line.Length() && (line[first] == ' ' || line[first] == '\t' || line[first] == '\r'))
            {
                ++first;
            }
            usize last = line.Length();
            while (last > first && (line[last - 1] == ' ' || line[last - 1] == '\t' || line[last - 1] == '\r'))
            {
                --last;
            }
            line = line.Substring(first, last - first);
            if (line.Length() == 0 || line[0] == '#' || line == StringView("status unreleased"))
            {
                continue;
            }
            if (line.StartsWith("version "))
            {
                const StringView number = line.Substring(8);
                const usize dot = number.IndexOf('.');
                major = MakeText(number.Substring(0, dot));
                continue;
            }
            symbols.Push(MakeText(line));
        }
        if (major.Length() == 0 || symbols.Size() == 0)
        {
            *error = Concat(
                {"target ", t.name, " exports ", t.exports, ", which has no `version MAJOR.MINOR` line or no symbol"});
            return false;
        }
        const Platform platform = Tc().platform;
        Text body = MakeText("");
        const char* extension = ".map";
        if (platform == Platform::Windows)
        {
            extension = ".def";
            body.Append("; Generated from abi/engine.exports by vsebuild: do not edit.\nEXPORTS\n");
            for (const Text& s : symbols)
            {
                body.Append(Concat({s.View(), "\n"}).View());
            }
        }
        else if (platform == Platform::Macos)
        {
            extension = ".exported_symbols";
            for (const Text& s : symbols)
            {
                body.Append(Concat({"_", s.View(), "\n"}).View());
            }
        }
        else
        {
            body.Append(Concat({"# Generated from abi/engine.exports by vsebuild: do not edit.\nENGINE_", major.View(),
                                " {\n  global:\n"})
                            .View());
            for (const Text& s : symbols)
            {
                body.Append(Concat({"    ", s.View(), ";\n"}).View());
            }
            body.Append("  local:\n    *;\n};\n");
        }
        Text path = ObjectDir(request_, t, flavor);
        path.Append("/exports");
        path.Append(extension);
        out_->generated.Push(GeneratedFile{MakeText(path), vse::Move(body)});
        if (platform == Platform::Windows)
        {
            link->options.Push(Concat({"/DEF:", path.View()}));
        }
        else if (platform == Platform::Macos)
        {
            link->options.Push(Concat({"-Wl,-exported_symbols_list,", path.View()}));
            // The name a host records for the library: the major version.
            link->options.Push(
                Concat({"-Wl,-install_name,@rpath/lib", FlavoredName(t, flavor).View(), ".", major.View(), ".dylib"}));
            link->alias = Concat({"lib", FlavoredName(t, flavor).View(), ".", major.View(), ".dylib"});
        }
        else
        {
            link->options.Push(MakeText("-Xlinker"));
            link->options.Push(Concat({"--version-script=", path.View()}));
            link->options.Push(Concat({"-Wl,-soname,lib", FlavoredName(t, flavor).View(), ".so.", major.View()}));
            link->alias = Concat({"lib", FlavoredName(t, flavor).View(), ".so.", major.View()});
        }
        link->extra_inputs.Push(MakeText(path));
        return true;
    }

    void AddLink(const Target& t, Flavor flavor, const LinkSpec& link)
    {
        BuildNode n;
        LinkCommand(Tc(), tree_.choices, link, &n.command);
        Text rsp = ObjectDir(request_, t, flavor);
        rsp.Append("/link.rsp");
        Rsp(rsp, &n);
        const Text name = FlavoredName(t, flavor);
        n.description = Concat({"link ", name});
        for (const Text& o : link.objects)
        {
            n.inputs.Push(MakeText(o));
        }
        for (const Text& l : link.libraries)
        {
            n.inputs.Push(MakeText(l));
        }
        for (const Text& e : link.extra_inputs)
        {
            n.inputs.Push(MakeText(e));
        }
        n.outputs.Push(MakeText(link.output));
        const Toolchain& tc = Tc();
        if (link.alias.Length() > 0)
        {
            // The name the library records for itself (a program linked against it asks the loader for that name):
            // a symlink beside the file, in the tree only (`vsebuild install` writes the versioned file).
            const Text leaf = OutputFileName(tc, t.kind, FlavoredName(t, flavor).View());
            const Text dir = Join(request_.build_dir, t.dir);
            List<Text> ln;
            ln.Push(MakeText("/bin/ln"));
            ln.Push(MakeText("-sfn"));
            ln.Push(MakeText(leaf));
            ln.Push(Join(dir, link.alias.View()));
            n.post_commands.Push(vse::Move(ln));
        }
        if (tc.platform == Platform::Windows && IsExecutable(t.kind) && tc.manifest_tool.Length() > 0)
        {
            // Every program carries engine/foundation/os/windows/engine.manifest (UTF-8 code page, long paths, DPI,
            // supported versions).
            const Text manifest = Join(request_.root, "engine/foundation/os/windows/engine.manifest");
            List<Text> mt;
            mt.Push(MakeText(tc.manifest_tool));
            mt.Push(MakeText("-nologo"));
            mt.Push(MakeText("-manifest"));
            mt.Push(MakeText(manifest));
            mt.Push(Concat({"-outputresource:", link.output, ";#1"}));
            n.post_commands.Push(vse::Move(mt));
            n.inputs.Push(MakeText(manifest));
        }
        if (NeedsAsanRuntime(tc, t, flavor))
        {
            // Once per directory , before anything runs the program (test discovery
            // does).
            for (const char* dll : kAsanRuntimes)
            {
                const Text from = Beside(tc.cxx.View(), dll);
                const Text to = Beside(link.output.View(), dll);
                if (planned_copies_.Find(to) != nullptr)
                {
                    continue;
                }
                planned_copies_.Insert(MakeText(to), true);
                BuildNode copy;
                copy.description = Concat({"copy ", dll});
                copy.command.Push(MakeText(kCopyCommand));
                copy.command.Push(MakeText(from));
                copy.command.Push(MakeText(to));
                copy.inputs.Push(MakeText(from));
                copy.outputs.Push(MakeText(to));
                out_->graph.Add(vse::Move(copy));
            }
        }
        if (tc.platform == Platform::Linux && tree_.choices.split_debug_info && IsExecutable(t.kind) &&
            IsProgramDirectory(t.dir.View()))
        {
            // The demos and benches: a stripped program and <program>.debug beside it, the build id kept.
            List<Text> split;
            const Text script = Join(request_.root, "scripts/split-debug.sh");
            n.inputs.Push(MakeText(script));  // an edited script splits again
            split.Push(MakeText(script));
            split.Push(MakeText(link.output));
            n.post_commands.Push(vse::Move(split));
            n.outputs.Push(Concat({link.output, ".debug"}));
        }
        if (tc.platform == Platform::Macos && tc.dsymutil.Length() > 0 && WantsDsym(t))
        {
            // The linker leaves the DWARF in the object files and only a debug map in the binary; libbacktrace reads
            // file and line from the dSYM beside it . An old bundle goes first so a stale one
            // never sits beside a rebuilt binary; with the choice off (or no debug information) nothing but that
            // removal runs.
            List<Text> remove;
            remove.Push(MakeText("/bin/rm"));
            remove.Push(MakeText("-rf"));
            remove.Push(Concat({link.output, ".dSYM"}));
            n.post_commands.Push(vse::Move(remove));
            if (tree_.choices.dsym &&
                (tree_.choices.build_type == BuildType::Debug || tree_.choices.build_type == BuildType::RelWithDebInfo))
            {
                List<Text> dsym;
                dsym.Push(MakeText(tc.dsymutil));
                dsym.Push(MakeText(link.output));
                dsym.Push(MakeText("-o"));
                dsym.Push(Concat({link.output, ".dSYM"}));
                n.post_commands.Push(vse::Move(dsym));
                n.outputs.Push(Concat({link.output, ".dSYM"}));  // a bundle removed by hand makes the link run again
            }
        }
        out_->graph.Add(vse::Move(n));
    }

    // The folders of the game, the demos and the benchmarks.
    static bool IsProgramDirectory(vse::StringView dir)
    {
        return dir.StartsWith("game/") || dir.StartsWith("demos/") || dir.StartsWith("benches/");
    }

    // The targets that get a dSYM: the demos and benches (engine_split_debug_info) by default, and what a build
    // file names (`dsym = on`: the crash tests' executables, plugin and universal program).
    static bool WantsDsym(const Target& t)
    {
        if (t.dsym >= 0)
        {
            return t.dsym == 1;  // the build file says (`dsym = on|off`)
        }
        return IsExecutable(t.kind) && IsProgramDirectory(t.dir.View());
    }

    const TargetSet& set_;
    const ConfiguredTree& tree_;
    const ProbeResults& probes_;
    const PlanRequest& request_;
    BuildPlan* out_;
    vse::HashMap<Text, bool, vse::HeapAllocator> planned_{vse::HeapAllocator::Default()};
    vse::HashMap<Text, bool, vse::HeapAllocator> planned_steps_{vse::HeapAllocator::Default()};
    vse::HashMap<Text, bool, vse::HeapAllocator> planned_copies_{vse::HeapAllocator::Default()};  // the DLLs copied
    bool cur_host_ = false;      // the target being planned is built with the host toolchain
    List<Text> cur_order_only_;  // what its compiles wait for: its steps' outputs
};

}  // namespace

void UnityBatches(const List<Text>& sorted_sources, List<List<Text>>* out)
{
    out->Clear();
    for (usize i = 0; i < sorted_sources.Size(); ++i)
    {
        if (i % kUnityBatchSize == 0)
        {
            out->Push(List<Text>());
        }
        (*out)[out->Size() - 1].Push(MakeText(sorted_sources[i]));
    }
}

bool PlanBuild(const TargetSet& set, const ConfiguredTree& tree, const ProbeResults& probes, const PlanRequest& request,
               BuildPlan* out, Text* error)
{
    Planner planner(set, tree, probes, request, out);
    if (request.build_paths_table.Length() > 0)
    {
        List<PathEntry> table;
        if (!ParsePathTable(View(request.build_paths_table), &table, error))
        {
            *error = Concat({"tools/vsebuild/build_paths.txt: ", View(*error)});
            return false;
        }
        List<Text> programs;
        PathTablePrograms(table, &programs);
        for (const Flavor f : tree.flavors)
        {
            PathValues v;
            v.root = NormalizePath(request.root);
            v.build = NormalizePath(request.build_dir);
            v.flavor = MakeText(FlavorName(f));
            v.suffix = MakeText(FlavorSuffix(f));
            v.compiler = MakeText(tree.toolchain.cxx);
            v.sdk = MakeText(tree.toolchain.sysroot);
            for (const Text& name : programs)
            {
                const Target* t = set.Find(name.View());
                if (t == nullptr || (t->kind != TargetKind::Program && t->kind != TargetKind::Test &&
                                     t->kind != TargetKind::Module && t->kind != TargetKind::Library))
                {
                    continue;
                }
                if (!HasFlavor(*t, Flavor::Plain))
                {
                    continue;
                }
                v.programs.Push(Concat({name.View(), "|", View(OutputPath(request, tree, *t, Flavor::Plain))}));
            }
            out->generated.Push(
                GeneratedFile{Join(BuildPathsDir(request, f), "build_paths.h"), RenderBuildPaths(table, v)});
        }
    }
    if (request.targets.Size() == 0)
    {
        for (const Target& t : set.targets)
        {
            if (t.kind == TargetKind::CompileFail || (t.shared_only && !tree.choices.shared))
            {
                continue;
            }
            for (const Flavor f : request.flavors)
            {
                if (HasFlavor(t, f) && TreeHasFlavor(tree, f) && !planner.Plan(t, f, error))
                {
                    return false;
                }
            }
        }
    }
    for (const Text& name : request.targets)
    {
        const Target* t = set.Find(name);
        List<Flavor> flavors;
        if (t == nullptr && IsStepGroup(set, name.View()))
        {
            if (!planner.PlanGroup(name.View(), error))
            {
                return false;
            }
            continue;
        }
        if (t != nullptr)
        {
            for (const Flavor f : request.flavors)
            {
                flavors.Push(f);
            }
        }
        else
        {
            for (const Flavor f : {Flavor::Asan, Flavor::Tsan})
            {
                if (name.View().EndsWith(FlavorSuffix(f)))
                {
                    t = set.Find(name.View().Substring(0, name.Length() - FlavorSuffix(f).Length()));
                    flavors.Push(f);
                }
            }
        }
        if (t == nullptr || t->kind == TargetKind::CompileFail)
        {
            *error = Concat({"no target named ", name, " (vsebuild explain ", name, " says what the scan made)"});
            return false;
        }
        if (t->shared_only && !tree.choices.shared)
        {
            *error = Concat({"target ", t->name, " is built only in a shared tree (vsebuild configure --shared)"});
            return false;
        }
        const bool by_suffix = set.Find(name) == nullptr;
        usize planned = 0;
        for (const Flavor f : flavors)
        {
            if (request.all_flavors && !by_suffix && !HasFlavor(*t, f))
            {
                continue;  // `all`: the flavors this target has
            }
            ++planned;
            if (!HasFlavor(*t, f) || !TreeHasFlavor(tree, f))
            {
                *error = Concat({"target ", t->name, " is not built in the ", FlavorName(f), " flavor here"});
                return false;
            }
            if (!planner.Plan(*t, f, error))
            {
                return false;
            }
        }
        if (planned == 0)
        {
            *error = Concat({"target ", t->name, " is built in none of the flavors asked"});
            return false;
        }
    }
    return out->graph.Finalize(error);
}

void CompdbEntries(const TargetSet& set, const ConfiguredTree& tree, const ProbeResults& probes,
                   const PlanRequest& request, List<CompdbEntry>* out)
{
    for (const Target& t : set.targets)
    {
        if (t.kind == TargetKind::CompileFail || (t.shared_only && !tree.choices.shared))
        {
            continue;
        }
        Closure closure;
        Text ignored = MakeText("");
        CollectClosure(set, t, &closure, &ignored);  // an unknown link leaves its flags out, not the entry
        CompileSpec base;
        TargetCompileSpec(tree, probes, request, set, t, closure.libraries, Flavor::Plain, &base);
        List<Unit> units;
        TargetUnits(tree, request, t, Flavor::Plain, &units, nullptr);
        for (const Unit& u : units)
        {
            if (u.prebuilt)
            {
                continue;  // an object a step writes: no compile
            }
            for (const Text& s : u.sources)
            {
                CompileSpec alone;
                alone.language = u.language;
                alone.zone = base.zone;
                alone.flavor = Flavor::Plain;
                alone.sanitize = MakeText(base.sanitize);
                alone.pic = base.pic;
                alone.hidden = base.hidden;
                alone.universal = base.universal;
                for (const Text& d : base.defines)
                {
                    alone.defines.Push(MakeText(d));
                }
                for (const Text& d : base.include_dirs)
                {
                    alone.include_dirs.Push(MakeText(d));
                }
                for (const Text& o : base.options)
                {
                    alone.options.Push(MakeText(o));
                }
                for (const Text& o : base.flavor_options)
                {
                    alone.flavor_options.Push(MakeText(o));
                }
                alone.source = MakeText(s);
                alone.object = MakeText(u.object);
                alone.depfile = Concat({u.object, ".d"});
                CompdbEntry e;
                e.file = MakeText(s);
                e.output = MakeText(u.object);
                DepsKind deps = DepsKind::None;
                CompileCommand(tree.toolchain, tree.choices, alone, &e.arguments, &deps);
                out->Push(vse::Move(e));
            }
        }
    }
}

bool ExpandPlanArguments(const ConfiguredTree& tree, const ProbeResults& probes, const PlanRequest& request,
                         TargetSet* set, Text* error)
{
    for (TestSpec& test : set->tests)
    {
        List<Text> expanded;
        bool changed = false;
        for (const Text& a : test.arguments)
        {
            const bool flags = a.View().StartsWith("${compile_flags:") && a.View().EndsWith("}");
            const bool links = a.View().StartsWith("${link_args:") && a.View().EndsWith("}");
            if (!flags && !links)
            {
                expanded.Push(MakeText(a.View()));
                continue;
            }
            changed = true;
            const usize open = flags ? 16 : 12;
            const StringView name = a.View().Substring(open, a.Length() - open - 1);
            const Target* target = set->Find(name);
            if (target == nullptr || target->kind != TargetKind::Program)
            {
                *error = Concat({"test ", test.name, ": ", a, " names no program target"});
                return false;
            }
            if (flags)
            {
                List<CompdbEntry> entries;
                CompdbEntries(*set, tree, probes, request, &entries);
                const CompdbEntry* found = nullptr;
                for (const CompdbEntry& e : entries)
                {
                    if (found == nullptr &&
                        e.output.View().Contains(Concat({"/", target->name.View(), ".dir/"}).View()))
                    {
                        found = &e;
                    }
                }
                if (found == nullptr)
                {
                    *error = Concat({"test ", test.name, ": ", name, " has no source to take compile flags from"});
                    return false;
                }
                for (usize i = 1; i < found->arguments.Size(); ++i)
                {
                    const StringView arg = found->arguments[i].View();
                    if (arg == StringView("-o") || arg == StringView("-MT") || arg == StringView("-MF"))
                    {
                        ++i;  // and its value
                    }
                    else if (arg != StringView("-c") && arg != StringView("-MD") && arg != found->file.View())
                    {
                        expanded.Push(MakeText("--flag"));
                        expanded.Push(MakeText(arg));
                    }
                }
            }
            else
            {
                PlanRequest one;
                one.root = MakeText(request.root.View());
                one.build_dir = MakeText(request.build_dir.View());
                one.targets.Push(MakeText(name));
                one.flavors.Push(Flavor::Plain);
                one.build_paths_table = MakeText(request.build_paths_table.View());
                for (const ExportList& e : request.exports)
                {
                    one.exports.Push(ExportList{MakeText(e.path.View()), MakeText(e.text.View())});
                }
                BuildPlan plan;
                if (!PlanBuild(*set, tree, probes, one, &plan, error))
                {
                    return false;
                }
                const Text file = OutputPath(request, tree, *target, Flavor::Plain);
                const BuildNode* link = nullptr;
                for (usize i = 0; i < plan.graph.Size(); ++i)
                {
                    const BuildNode& n = plan.graph.Node(i);
                    if (n.outputs.Size() > 0 && n.outputs[0].View() == file.View() && n.command.Size() > 0)
                    {
                        link = &n;
                    }
                }
                if (link == nullptr)
                {
                    *error = Concat({"test ", test.name, ": no link of ", name, " in the plan"});
                    return false;
                }
                bool in_group = false;
                for (usize i = 1; i < link->command.Size(); ++i)
                {
                    const StringView arg = link->command[i].View();
                    if (arg == StringView("-o"))
                    {
                        ++i;
                        continue;
                    }
                    bool object = false;
                    for (const Text& in : link->inputs)
                    {
                        object = object || (in.View() == arg && (arg.EndsWith(".o") || arg.EndsWith(".obj")));
                    }
                    if (!object)
                    {
                        // The libraries are one group (GNU ld takes an archive's members once, in order): the code
                        // of a sample reaches libraries the stub that gave the line does not.
                        const bool archive = arg.EndsWith(".a");
                        if (archive && !in_group && tree.toolchain.platform == Platform::Linux)
                        {
                            expanded.Push(MakeText("--link"));
                            expanded.Push(MakeText("-Wl,--start-group"));
                            in_group = true;
                        }
                        else if (!archive && in_group)
                        {
                            expanded.Push(MakeText("--link"));
                            expanded.Push(MakeText("-Wl,--end-group"));
                            in_group = false;
                        }
                        expanded.Push(MakeText("--link"));
                        expanded.Push(MakeText(arg));
                    }
                }
                if (in_group)
                {
                    expanded.Push(MakeText("--link"));
                    expanded.Push(MakeText("-Wl,--end-group"));
                }
            }
        }
        if (changed)
        {
            test.arguments.Clear();
            for (Text& a : expanded)
            {
                test.arguments.Push(vse::Move(a));
            }
        }
    }
    return true;
}

void CleanCandidates(const BuildPlan& plan, List<Text>* out)
{
    auto add = [out](StringView path) { out->Push(MakeText(path)); };
    for (const GeneratedFile& g : plan.generated)
    {
        add(g.path.View());
    }
    for (usize i = 0; i < plan.graph.Size(); ++i)
    {
        const BuildNode& n = plan.graph.Node(i);
        if (plan.graph.IsGroup(i))
        {
            continue;
        }
        for (const Text& o : n.outputs)
        {
            add(o.View());
            // A program or library leaves its debug files beside it: a dSYM (macOS); a .pdb and .ilk (Windows), and
            // the import library (.lib) and .exp of one that exports.
            const StringView path = o.View();
            Text sibling = MakeText(path);
            if (!path.EndsWith(".o") && !path.EndsWith(".obj") && !path.EndsWith(".d"))
            {
                sibling.Append(".dSYM");  // a program's or a library's (libengine.dylib.dSYM)
                add(sibling.View());
            }
            if (path.EndsWith(".obj"))
            {
                sibling = MakeText(path);
                sibling.Append(".pdb");  // MSVC and clang-cl write one per object (/Fd)
                add(sibling.View());
            }
            if (path.EndsWith(".exe") || path.EndsWith(".dll"))
            {
                for (const char* extension : {".pdb", ".ilk", ".exp", ".lib"})
                {
                    Text debug = MakeText(path.Substring(0, path.Length() - 4));
                    debug.Append(extension);
                    add(debug.View());
                }
            }
        }
        if (n.depfile.Length() > 0)
        {
            add(n.depfile.View());
        }
        for (const Text& r : n.renames)
        {
            add(r.View());
        }
        for (const List<Text>& post : n.post_commands)
        {
            // `ln -sfn <leaf> <link>`: the link is the soname alias beside a shared library.
            if (post.Size() >= 2 && (post[0].View().EndsWith("/ln") || post[0].View() == StringView("ln")))
            {
                add(post[post.Size() - 1].View());
            }
        }
    }
}

void KnownOutputs(const TargetSet& set, const ConfiguredTree& tree, const PlanRequest& request, List<Text>* out)
{
    for (const Step& s : set.steps)
    {
        for (const Text& o : s.outputs)
        {
            out->Push(StepPath(request, s, o.View()));
        }
    }
    for (const Target& t : set.targets)
    {
        if (t.kind == TargetKind::CompileFail)
        {
            continue;
        }
        for (const Flavor f : tree.flavors)
        {
            if (!HasFlavor(t, f))
            {
                continue;
            }
            List<Unit> units;
            TargetUnits(tree, request, t, f, &units, nullptr);
            for (Unit& u : units)
            {
                out->Push(vse::Move(u.object));
            }
            const Text output = OutputPath(request, tree, t, f);
            // The copied runtimes too: an output this list leaves out loses its record after each build, and its
            // command runs again every time.
            if (NeedsAsanRuntime(tree.toolchain, t, f))
            {
                for (const char* dll : kAsanRuntimes)
                {
                    out->Push(Beside(output.View(), dll));
                }
            }
            out->Push(MakeText(output));
        }
    }
}

void FlavorTargets(const TargetSet& set, const ConfiguredTree& tree, const PlanRequest& request, Text* out)
{
    List<Text> lines;
    for (const Target& t : set.targets)
    {
        if (!IsExecutable(t.kind) && t.kind != TargetKind::Module)  // a shared library is named by `${exe:}` too
        {
            continue;
        }
        for (const Flavor f : tree.flavors)
        {
            if (HasFlavor(t, f))
            {
                const Text name = FlavoredName(t, f);
                const Text file = OutputPath(request, tree, t, f);
                lines.Push(Concat({FlavorName(f), "|", name, "|", file}));
            }
        }
    }
    vse::Sort(vse::Span<Text>(lines.Data(), lines.Size()),
              [](const Text& a, const Text& b) { return a.View() < b.View(); });
    for (const Text& l : lines)
    {
        out->Append(l);
        out->Append('\n');
    }
}

void CompileFailTests(const ConfiguredTree& tree, const PlanRequest& request, TargetSet* set)
{
    if (tree.toolchain.platform == Platform::Windows)
    {
        return;  // cl needs the environment its discovery sets up; the cases run on the platforms with GNU-like
                 // compilers
    }
    List<TestSpec> made;
    for (const Target& t : set->targets)
    {
        if (t.kind != TargetKind::CompileFail)
        {
            continue;
        }
        StringView dir_name = t.dir.View();
        const usize slash = dir_name.LastIndexOf('/');
        if (slash != dir_name.Length())
        {
            dir_name = dir_name.Substring(slash + 1);
        }
        for (const Source& src : t.sources)
        {
            StringView stem = src.path.View();
            const usize last = stem.LastIndexOf('/');
            if (last != stem.Length())
            {
                stem = stem.Substring(last + 1);
            }
            const usize dot = stem.LastIndexOf('.');
            if (dot != stem.Length())
            {
                stem = stem.Substring(0, dot);
            }
            for (const Text& number : t.cases)
            {
                TestSpec spec;
                spec.name = Concat({dir_name, "_", stem, "_case_", number.View()});
                spec.dir = MakeText(t.dir.View());
                spec.program_path = MakeText(tree.toolchain.cxx.View());
                spec.arguments.Push(MakeText("-std=c++20"));
                if (tree.toolchain.platform == Platform::Macos)
                {
                    // The SDK's headers (the standard library's are in it): `-arch`, the deployment target and
                    // `-isysroot`.
                    for (const Text& flag : tree.toolchain.compile_flags)
                    {
                        spec.arguments.Push(MakeText(flag.View()));
                    }
                }
                spec.arguments.Push(Concat({"-DCASE=", number.View()}));
                for (const Text& d : t.compile_include_dirs)
                {
                    spec.arguments.Push(Concat({"-I", View(IncludeDir(request, t, d.View()))}));
                }
                spec.arguments.Push(MakeText("-fsyntax-only"));
                spec.arguments.Push(Join(request.root, src.path.View()));
                spec.labels.Push(MakeText("compile_fail"));
                if (number.View() != StringView("0"))
                {
                    spec.items.Push(MakeText("pass_regex=error"));  // refused, and with a diagnostic (not a crash)
                }
                made.Push(vse::Move(spec));
            }
        }
    }
    for (TestSpec& spec : made)
    {
        set->tests.Push(vse::Move(spec));
    }
}

void WriteCompdb(const List<CompdbEntry>& entries, StringView build_dir, Text* out)
{
    auto quoted = [](StringView s, Text* to)
    {
        to->Append('"');
        for (usize i = 0; i < s.Length(); ++i)
        {
            const char c = s[i];
            if (c == '"' || c == '\\')
            {
                to->Append('\\');
                to->Append(c);
            }
            else if (static_cast<vse::u8>(c) < 0x20)
            {
                vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
                b.Append("\\u00").AppendHex(static_cast<vse::u64>(static_cast<vse::u8>(c)), 2);
                to->Append(b.View());
            }
            else
            {
                to->Append(c);
            }
        }
        to->Append('"');
    };
    out->Append("[\n");
    for (usize i = 0; i < entries.Size(); ++i)
    {
        const CompdbEntry& e = entries[i];
        out->Append("  {\"directory\": ");
        quoted(build_dir, out);
        out->Append(", \"file\": ");
        quoted(e.file, out);
        out->Append(", \"output\": ");
        quoted(e.output, out);
        out->Append(", \"arguments\": [");
        for (usize k = 0; k < e.arguments.Size(); ++k)
        {
            if (k > 0)
            {
                out->Append(", ");
            }
            quoted(e.arguments[k], out);
        }
        out->Append(i + 1 < entries.Size() ? "]},\n" : "]}\n");
    }
    out->Append("]\n");
}

Text PlanDigest(const BuildPlan& plan)
{
    vse::Fnv1a64Builder h;
    const BuildGraph& g = plan.graph;
    for (usize i = 0; i < g.Size(); ++i)
    {
        const BuildNode& n = g.Node(i);
        for (const Text& a : n.command)
        {
            h.AddText(a).AddByte(0);
        }
        h.AddByte(1);
        for (const List<Text>& post : n.post_commands)
        {
            for (const Text& a : post)
            {
                h.AddText(a).AddByte(0);
            }
            h.AddByte(2);
        }
        for (const Text& o : n.outputs)
        {
            h.AddText(o).AddByte(0);
        }
        h.AddText(n.hash_extra).AddByte(3);
    }
    for (const GeneratedFile& f : plan.generated)
    {
        h.AddText(f.path).AddByte(0).AddText(f.text).AddByte(4);
    }
    Text out = MakeText("");
    AppendHex64(&out, h.Value());
    return out;
}

}  // namespace vsebuild
