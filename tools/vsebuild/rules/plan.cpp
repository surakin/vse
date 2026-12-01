#include "rules/plan.h"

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
// what those link, except that a `private_links` entry of a dependency (CMake's PRIVATE) stops there: its headers and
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
    spec->hidden = tree.choices.shared && t.kind != TargetKind::Module;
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
    for (const Text& d : t.compile_include_dirs)
    {
        AddUniqueText(&spec->include_dirs, View(Join(request.root, d)));
    }
    for (const Text& d : t.public_include_dirs)
    {
        AddUniqueText(&spec->include_dirs, View(Join(request.root, d)));
    }
    for (const Target* dep : visible)
    {
        for (const Text& d : dep->public_include_dirs)
        {
            AddUniqueText(&spec->include_dirs, View(Join(request.root, d)));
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
};

void TargetUnits(const ConfiguredTree& tree, const PlanRequest& request, const Target& t, Flavor flavor,
                 List<Unit>* units, List<GeneratedFile>* generated)
{
    const Text obj_dir = ObjectDir(request, t, flavor);
    // Vendored code is never merged: it is not ours to rename symbols in when two of its files clash.
    const bool unity = tree.choices.unity && t.unity && t.kind != TargetKind::Module && t.zone != Zone::Vendored;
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
        for (Unit& u : units)
        {
            AddCompile(spec, u);
            objects.Push(MakeText(u.object));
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
        link.output = MakeText(output);
        for (const Text& o : t.link_options)
        {
            link.options.Push(Substituted(request_, t, o));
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
            }
            add_system(*dep);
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
        // A system library is named after everything that uses it, as CMake's link lines do: of a repeated item, the
        // last one stays (a static library listed later may still need `-ldl`).
        List<Text> last_only;
        for (usize i = link.system_items.Size(); i > 0; --i)
        {
            AddUniqueText(&last_only, link.system_items[i - 1]);
        }
        link.system_items.Clear();
        for (usize i = last_only.Size(); i > 0; --i)
        {
            link.system_items.Push(MakeText(last_only[i - 1]));
        }
        AddLink(t, flavor, link);
        return true;
    }

private:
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
        if (UseResponseFile(tree_.toolchain, &node->command, rsp_path, &text))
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
        CompileCommand(tree_.toolchain, tree_.choices, spec, &n.command, &n.deps);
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
        out_->graph.Add(vse::Move(n));
    }

    void AddArchive(const Target& t, Flavor flavor, const List<Text>& objects, const Text& output)
    {
        BuildNode n;
        Text temp = MakeText(output);
        temp.Append(".tmp");
        ArchiveCommand(tree_.toolchain, objects, temp, &n.command);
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

    void AddLink(const Target& t, Flavor flavor, const LinkSpec& link)
    {
        BuildNode n;
        LinkCommand(tree_.toolchain, tree_.choices, link, &n.command);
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
        n.outputs.Push(MakeText(link.output));
        const Toolchain& tc = tree_.toolchain;
        if (tc.platform == Platform::Windows && IsExecutable(t.kind) && tc.manifest_tool.Length() > 0)
        {
            // Every program carries cmake/engine.manifest (UTF-8 code page, long paths, DPI, supported versions).
            const Text manifest = Join(request_.root, "cmake/engine.manifest");
            List<Text> mt;
            mt.Push(MakeText(tc.manifest_tool));
            mt.Push(MakeText("-nologo"));
            mt.Push(MakeText("-manifest"));
            mt.Push(MakeText(manifest));
            mt.Push(Concat({"-outputresource:", link.output, ";#1"}));
            n.post_commands.Push(vse::Move(mt));
            n.inputs.Push(MakeText(manifest));
        }
        if (tc.platform == Platform::Linux && tree_.choices.split_debug_info && IsExecutable(t.kind) &&
            t.dir.View().StartsWith("game/"))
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
        out_->graph.Add(vse::Move(n));
    }

    const TargetSet& set_;
    const ConfiguredTree& tree_;
    const ProbeResults& probes_;
    const PlanRequest& request_;
    BuildPlan* out_;
    vse::HashMap<Text, bool, vse::HeapAllocator> planned_{vse::HeapAllocator::Default()};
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
    if (request.targets.Size() == 0)
    {
        for (const Target& t : set.targets)
        {
            if (t.kind == TargetKind::CompileFail)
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
        if (t.kind == TargetKind::CompileFail)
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
            for (const Text& s : u.sources)
            {
                CompileSpec alone;
                alone.language = u.language;
                alone.zone = base.zone;
                alone.flavor = Flavor::Plain;
                alone.sanitize = MakeText(base.sanitize);
                alone.pic = base.pic;
                alone.hidden = base.hidden;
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

void KnownOutputs(const TargetSet& set, const ConfiguredTree& tree, const PlanRequest& request, List<Text>* out)
{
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
            out->Push(OutputPath(request, tree, t, f));
        }
    }
}

void FlavorTargets(const TargetSet& set, const ConfiguredTree& tree, const PlanRequest& request, Text* out)
{
    List<Text> lines;
    for (const Target& t : set.targets)
    {
        if (!IsExecutable(t.kind))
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
