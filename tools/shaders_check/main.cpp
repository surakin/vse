// shaders_check: the two shader tests (the committed outputs and their portability).
//
//   shaders_check --mode check --shader-dir <dir> --work-dir <dir> --shader-mint <program> [--slangc <program>]
//                 [--spirv-val <program>] [--dxil-dir <dir> --dxil-compiler <text>] [--metal-mint <program>]
//   shaders_check --mode portability --shader-dir <dir> --work-dir <dir> [--slangc <program>] [--dxc <program>]
//                 [--dxc-required] [--metal-mint <program>]
//
// check recompiles every shader and compares the result with the committed `.spv.inc`, `.refl.inc` and `.perm.inc`
// files (and, where the machine has the tools, the `.dxil.inc` files of the PC and the `.metallib.inc` files of the
// Mac). A shader whose recorded compiler differs from the installed slangc is reported as a note and not compared; the
// test prints `SKIP:` (its skip text) only if no shader could be compared at all. portability compiles every shader and
// every permutation key to HLSL and Metal Shading Language, the proof that the sources are not Vulkan in disguise.
// Without `--slangc` the program asks ENGINE_SLANGC, then the PATH, and prints `SKIP:` when there is none.
//
// Exit status: 0 passed (or skipped); 1 failed; 2 a file could not be read; 64 wrong arguments.
#include "tool_test.h"

#include "cstr/format.h"
#include "log/output.h"
#include "os/command_line.h"
#include "os/console.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using gates::ToolRun;
using vse::usize;

[[noreturn]] void Fail(StringView message)
{
    gates::Die(message);
}

void Note(StringView message)
{
    vse::out::Print("note: %.*s\n", static_cast<int>(message.Length()), message.Data());
}

List<Text> Args(vse::InitializerList<StringView> items)
{
    List<Text> out;
    for (const StringView s : items)
    {
        out.Push(vsebuild::MakeText(s));
    }
    return out;
}

void Add(List<Text>* args, StringView item)
{
    args->Push(vsebuild::MakeText(item));
}

void AddAll(List<Text>* args, const List<Text>& more)
{
    for (const Text& t : more)
    {
        Add(args, t.View());
    }
}

// `<shader file name like triangle.vert>` -> kTriangleVert: the name shader_mint is given.
Text BaseSymbol(StringView shader)
{
    Text symbol = vsebuild::MakeText("k");
    bool start = true;
    for (usize i = 0; i < shader.Length(); ++i)
    {
        const char c = shader[i];
        if (c == '.' || c == '_')
        {
            start = true;
            continue;
        }
        symbol.Append(start && c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c);
        start = false;
    }
    return symbol;
}

// The slangc stage name of `triangle.vert`: vertex, fragment or compute.
const char* StageOf(StringView shader)
{
    if (shader.EndsWith(".vert"))
    {
        return "vertex";
    }
    if (shader.EndsWith(".frag"))
    {
        return "fragment";
    }
    if (shader.EndsWith(".comp"))
    {
        return "compute";
    }
    Fail(vsebuild::Concat({"cannot tell the shader stage of '", shader, "' (expected .vert, .frag or .comp)"}).View());
}

List<Text> SlangArgs(StringView stage)
{
    return Args({"-target", "spirv", "-profile", "spirv_1_5", "-entry", "main", "-stage", stage,
                 "-matrix-layout-column-major", "-O2"});
}

List<Text> MetalArgs(StringView stage)
{
    return Args({"-target", "metal", "-entry", "main", "-stage", stage, "-matrix-layout-column-major", "-O2",
                 "-DENGINE_TARGET_METAL=1"});
}

List<Text> DxilArgs(StringView stage, StringView dxc_dir)
{
    return Args({"-target", "dxil", "-profile", "sm_6_0", "-entry", "main", "-stage", stage,
                 "-matrix-layout-column-major", "-O2", "-DENGINE_TARGET_D3D12=1", "-dxc-path", dxc_dir});
}

// The engine shaders: the `<name>.<vert|frag|comp>.slang` files of the directory, sorted.
List<Text> ShaderList(StringView dir)
{
    List<Text> shaders;
    for (const Text& name : gates::ListNames(dir))
    {
        const StringView n = name.View();
        if (n.EndsWith(".vert.slang") || n.EndsWith(".frag.slang") || n.EndsWith(".comp.slang"))
        {
            shaders.Push(vsebuild::MakeText(n.Substring(0, n.Length() - 6)));
        }
    }
    return shaders;
}

Text Join(StringView a, StringView b)
{
    return vsebuild::Concat({a, "/", b});
}

bool SameBytes(StringView a, StringView b)
{
    return gates::ReadOrDie(a).View() == gates::ReadOrDie(b).View();
}

// The `// compiler: ` lines of a file, joined by `;` (a list).
Text CompilerLines(StringView path)
{
    List<StringView> lines;
    const Text text = gates::ReadOrDie(path);
    gates::Lines(text.View(), &lines);
    Text out = vsebuild::MakeText("");
    for (const StringView l : lines)
    {
        if (l.StartsWith("// compiler: "))
        {
            if (out.Length() > 0)
            {
                out.Append(';');
            }
            out.Append(l);
        }
    }
    return out;
}

// The slangc to use: the given one, ENGINE_SLANGC, or `slangc` on the PATH. Empty when there is none.
Text FindSlangc(StringView given)
{
    if (given.Length() > 0)
    {
        return vsebuild::MakeText(given);
    }
    const char* from_environment = vse::os::GetEnvironment("ENGINE_SLANGC");
    if (from_environment != nullptr && from_environment[0] != '\0')
    {
        return vsebuild::MakeText(from_environment);
    }
    // The install locations BUILD.md records.
    const char* home = vse::os::GetEnvironment("HOME");
    List<Text> hints;
    if (home != nullptr && home[0] != '\0')
    {
        hints.Push(vsebuild::Concat({home, "/tools/slang-2026.18.2/bin/slangc"}));
    }
    hints.Push(vsebuild::MakeText("C:/Tools/slang-2026.18.2/bin/slangc.exe"));
    for (const Text& hint : hints)
    {
        if (gates::PathExists(hint.View()))
        {
            return vsebuild::MakeText(hint.View());
        }
    }
    if (gates::RunTool("slangc", Args({"-v"}), true).code != -1)
    {
        return vsebuild::MakeText("slangc");
    }
    return vsebuild::MakeText("");
}

ToolRun Run(StringView program, const List<Text>& args)
{
    return gates::RunTool(program, args, true);
}

void MustRun(StringView what, StringView program, const List<Text>& args)
{
    const ToolRun run = Run(program, args);
    if (run.code != 0)
    {
        Fail(vsebuild::Concat({what, ": ", run.output.View()}).View());
    }
}

struct CheckOptions
{
    StringView shader_dir;
    StringView work_dir;
    StringView shader_mint;
    StringView slangc;
    StringView spirv_val;
    StringView dxil_dir;
    StringView dxil_compiler;
    StringView metal_mint;
};

int Check(const CheckOptions& o)
{
    const Text slangc = FindSlangc(o.slangc);
    if (slangc.Length() == 0)
    {
        vse::out::Print("SKIP: slangc was not found\n");
        return 0;
    }
    // Without --spirv-val, spirv-val on the PATH validates the SPIR-V (the way the build looks for it).
    const Text spirv_val = o.spirv_val.Length() > 0
                               ? vsebuild::MakeText(o.spirv_val)
                               : vsebuild::MakeText(Run("spirv-val", Args({"--version"})).code != -1 ? "spirv-val"
                                                                                                     : "");
    const ToolRun version_run = Run(slangc.View(), Args({"-v"}));
    StringView first_line = version_run.output.View();
    first_line = first_line.Substring(0, first_line.IndexOf('\n'));
    first_line = gates::Strip(first_line);
    if (first_line.StartsWith("v"))
    {
        first_line = first_line.Substring(1);
    }
    const Text slangc_version = vsebuild::Concat({"v", first_line});
    gates::ResetDirectory(o.work_dir);
    usize checked = 0;
    for (const Text& shader_text : ShaderList(o.shader_dir))
    {
        const StringView shader = shader_text.View();
        const Text committed = Join(o.shader_dir, vsebuild::Concat({shader, ".spv.inc"}).View());
        const Text committed_refl = Join(o.shader_dir, vsebuild::Concat({shader, ".refl.inc"}).View());
        const Text recorded = CompilerLines(committed.View());
        if (recorded.Length() == 0)
        {
            Fail(vsebuild::Concat({shader,
                                   ".spv.inc has no '// compiler: <name> <version>' line: regenerate it with the "
                                   "`shaders` target"})
                     .View());
        }
        const Text wanted = vsebuild::Concat({"// compiler: slangc ", slangc_version.View()});
        if (recorded.View() != wanted.View())
        {
            Note(vsebuild::Concat({shader, ": committed with '", recorded.View(), "', installed is 'slangc ",
                                   slangc_version.View(), "'; not checked"})
                     .View());
            continue;
        }
        const StringView stage = StageOf(shader);
        List<Text> slang_args = SlangArgs(stage);
        if (shader.StartsWith("particles_"))
        {
            // The particle shaders are minted with `--precise` (shaders/build.conf): no fused multiply-add, so the GPU
            // step reproduces the CPU reference.
            AddAll(&slang_args, Args({"-fp-mode", "precise"}));
        }
        const List<Text> metal_args = MetalArgs(stage);
        const Text symbol = BaseSymbol(shader);
        const Text committed_metallib = Join(o.shader_dir, vsebuild::Concat({shader, ".metallib.inc"}).View());
        const Text committed_dxil = Join(o.shader_dir, vsebuild::Concat({shader, ".dxil.inc"}).View());
        const Text compiler_text = vsebuild::Concat({"slangc ", slangc_version.View()});
        const Text slang_file = Join(o.shader_dir, vsebuild::Concat({shader, ".slang"}).View());
        auto work = [&](StringView suffix) { return Join(o.work_dir, vsebuild::Concat({shader, suffix}).View()); };
        bool check_dxil = false;
        List<Text> dxil_args;
        if (o.dxil_dir.Length() > 0)
        {
            if (!gates::PathExists(committed_dxil.View()))
            {
                Fail(vsebuild::Concat(
                         {shader, ".dxil.inc is missing: run `vsebuild build shaders` on a machine with dxc"})
                         .View());
            }
            const Text recorded_dxil = CompilerLines(committed_dxil.View());
            if (recorded_dxil.View() == vsebuild::Concat({"// compiler: ", o.dxil_compiler}).View())
            {
                check_dxil = true;
                dxil_args = DxilArgs(stage, o.dxil_dir);
            }
            else
            {
                Note(vsebuild::Concat({shader, ": DXIL committed with '", recorded_dxil.View(), "', installed is '",
                                       o.dxil_compiler, "'; its DXIL not checked"})
                         .View());
            }
        }
        const Text manifest = Join(o.shader_dir, vsebuild::Concat({shader, ".perm"}).View());
        if (gates::PathExists(manifest.View()))
        {
            List<Text> perm = Args({"--permute", "--name", symbol.View(), "--source",
                                    vsebuild::Concat({shader, ".slang"}).View(), "--source-path", slang_file.View(),
                                    "--manifest", manifest.View(), "--compiler", compiler_text.View(), "--slangc",
                                    slangc.View()});
            // A shader committed without DXIL has its table minted for SPIR-V alone (`shaders/build.conf`).
            if (!gates::PathExists(Join(o.shader_dir, vsebuild::Concat({shader, ".dxil.inc"}).View()).View()))
            {
                Add(&perm, "--spirv-only");
            }
            for (const Text& a : slang_args)
            {
                Add(&perm, "--slang-arg");
                Add(&perm, a.View());
            }
            if (spirv_val.Length() > 0)
            {
                AddAll(&perm, Args({"--spirv-val", spirv_val.View()}));
            }
            for (const Text& a : metal_args)
            {
                Add(&perm, "--metal-arg");
                Add(&perm, a.View());
            }
            if (o.metal_mint.Length() > 0)
            {
                AddAll(&perm, Args({"--metal-mint", o.metal_mint}));
            }
            if (check_dxil)
            {
                for (const Text& a : dxil_args)
                {
                    Add(&perm, "--dxil-arg");
                    Add(&perm, a.View());
                }
                AddAll(&perm, Args({"--dxil-out", work(".dxil.inc").View(), "--dxil-compiler", o.dxil_compiler}));
            }
            // On a Mac every module's library is minted twice into two directories and the two compared: minting must
            // be deterministic. Off a Mac, one run.
            const usize rounds = o.metal_mint.Length() > 0 ? 2 : 1;
            for (usize round = 1; round <= rounds; ++round)
            {
                Text out_dir = vsebuild::MakeText(o.work_dir);
                if (round == 2)
                {
                    out_dir = Join(o.work_dir, "again");
                    gates::ResetDirectory(out_dir.View());
                }
                List<Text> args = Args({});
                AddAll(&args, perm);
                const Text base = Join(out_dir.View(), shader);
                AddAll(&args, Args({"--work-dir", out_dir.View(), "--spv-out",
                                    vsebuild::Concat({base.View(), ".spv.inc"}).View(), "--refl-out",
                                    vsebuild::Concat({base.View(), ".refl.inc"}).View(), "--perm-out",
                                    vsebuild::Concat({base.View(), ".perm.inc"}).View(), "--metallib-out",
                                    vsebuild::Concat({base.View(), ".metallib.inc"}).View()}));
                MustRun(vsebuild::Concat({"shader_mint failed on ", shader}).View(), o.shader_mint, args);
            }
            if (o.metal_mint.Length() > 0 &&
                !SameBytes(
                    work(".metallib.inc").View(),
                    Join(Join(o.work_dir, "again").View(), vsebuild::Concat({shader, ".metallib.inc"}).View()).View()))
            {
                Fail(vsebuild::Concat(
                         {shader, ": two mints of the Metal libraries differ: minting must be deterministic"})
                         .View());
            }
            const Text committed_perm = Join(o.shader_dir, vsebuild::Concat({shader, ".perm.inc"}).View());
            if (!gates::PathExists(committed_perm.View()))
            {
                Fail(vsebuild::Concat({shader, ".perm.inc is missing: run `vsebuild build shaders`"}).View());
            }
            if (!SameBytes(committed_perm.View(), work(".perm.inc").View()))
            {
                Fail(vsebuild::Concat({shader, ".perm.inc is out of date: run `vsebuild build shaders`"}).View());
            }
        }
        else
        {
            List<Text> compile = Args({slang_file.View()});
            AddAll(&compile, slang_args);
            AddAll(&compile, Args({"-o", work(".spv").View(), "-reflection-json", work(".json").View()}));
            MustRun(vsebuild::Concat({"slangc failed on ", shader}).View(), slangc.View(), compile);
            if (spirv_val.Length() > 0)
            {
                MustRun(vsebuild::Concat({"spirv-val rejected ", shader}).View(), spirv_val.View(),
                        Args({"--target-env", "vulkan1.3", work(".spv").View()}));
            }
            List<Text> metal = Args({slang_file.View()});
            AddAll(&metal, metal_args);
            AddAll(&metal, Args({"-o", work(".metal").View(), "-reflection-json", work(".metal.json").View()}));
            MustRun(vsebuild::Concat({"slangc failed to build the Metal source of ", shader}).View(), slangc.View(),
                    metal);
            List<Text> metal_mint_args = Args(
                {"--metal-reflection", work(".metal.json").View(), "--metallib-out", work(".metallib.inc").View()});
            if (o.metal_mint.Length() > 0)
            {
                for (const char* round : {"1", "2"})
                {
                    List<Text> mint_args = Args({"--source", work(".metal").View(), "--stage", stage, "--out",
                                                 work(vsebuild::Concat({".", round, ".metallib"}).View()).View(),
                                                 "--info", work(".metallib.info").View()});
                    if (shader.StartsWith("particles_"))
                    {
                        // As the SPIR-V: no fast math and no fused multiply-add, so the GPU step reproduces the CPU.
                        mint_args.Push(vsebuild::MakeText("--precise"));
                    }
                    MustRun(vsebuild::Concat({"metal_mint failed on ", shader}).View(), o.metal_mint, mint_args);
                }
                if (!SameBytes(work(".1.metallib").View(), work(".2.metallib").View()))
                {
                    Fail(vsebuild::Concat(
                             {shader, ": two mints of the Metal library differ: minting must be deterministic"})
                             .View());
                }
                AddAll(&metal_mint_args, Args({"--metallib", work(".1.metallib").View(), "--metallib-info",
                                               work(".metallib.info").View()}));
            }
            List<Text> dxil_mint_args;
            if (check_dxil)
            {
                List<Text> dxil = Args({slang_file.View()});
                AddAll(&dxil, dxil_args);
                AddAll(&dxil, Args({"-o", work(".dxil").View(), "-reflection-json", work(".dxil.json").View()}));
                MustRun(vsebuild::Concat({"slangc failed to build the DXIL of ", shader}).View(), slangc.View(), dxil);
                dxil_mint_args = Args({"--dxil", work(".dxil").View(), "--dxil-reflection", work(".dxil.json").View(),
                                       "--dxil-out", work(".dxil.inc").View(), "--dxil-compiler", o.dxil_compiler});
            }
            List<Text> mint = Args({"--name", symbol.View(), "--source", vsebuild::Concat({shader, ".slang"}).View(),
                                    "--compiler", compiler_text.View(), "--spv", work(".spv").View(), "--reflection",
                                    work(".json").View(), "--spv-out", work(".spv.inc").View(), "--refl-out",
                                    work(".refl.inc").View()});
            AddAll(&mint, dxil_mint_args);
            AddAll(&mint, metal_mint_args);
            MustRun(vsebuild::Concat({"shader_mint failed on ", shader}).View(), o.shader_mint, mint);
        }
        if (!SameBytes(committed.View(), work(".spv.inc").View()))
        {
            Fail(vsebuild::Concat({shader, ".spv.inc is out of date: run `vsebuild build shaders`"}).View());
        }
        if (!gates::PathExists(committed_refl.View()))
        {
            Fail(vsebuild::Concat({shader, ".refl.inc is missing: run `vsebuild build shaders`"}).View());
        }
        if (!SameBytes(committed_refl.View(), work(".refl.inc").View()))
        {
            Fail(vsebuild::Concat({shader, ".refl.inc is out of date: run `vsebuild build shaders`"}).View());
        }
        if (o.metal_mint.Length() > 0)
        {
            if (!gates::PathExists(committed_metallib.View()))
            {
                Fail(vsebuild::Concat({shader, ".metallib.inc is missing: run `vsebuild build shaders` on a Mac"})
                         .View());
            }
            const Text recorded_metal = CompilerLines(committed_metallib.View());
            const Text minted_metal = CompilerLines(work(".metallib.inc").View());
            if (recorded_metal.View() == minted_metal.View())
            {
                if (!SameBytes(committed_metallib.View(), work(".metallib.inc").View()))
                {
                    Fail(vsebuild::Concat(
                             {shader, ".metallib.inc is out of date: run `vsebuild build shaders` (on a Mac)"})
                             .View());
                }
            }
            else
            {
                Note(vsebuild::Concat({shader, ": Metal library committed with '", recorded_metal.View(),
                                       "', this Mac mints '", minted_metal.View(), "'; its bytes not compared"})
                         .View());
            }
        }
        if (check_dxil && !SameBytes(committed_dxil.View(), work(".dxil.inc").View()))
        {
            Fail(vsebuild::Concat(
                     {shader, ".dxil.inc is out of date: run `vsebuild build shaders` (on a machine with dxc)"})
                     .View());
        }
        ++checked;
    }
    if (checked == 0)
    {
        vse::out::Print("SKIP: no shader was checked (every committed version differs from the installed slangc)\n");
    }
    return 0;
}

// `error[E<digits>]` anywhere in the text.
bool HasSlangError(StringView text)
{
    const StringView key("error[E");
    for (usize at = text.Find(key); at != text.Length();)
    {
        usize i = at + key.Length();
        usize digits = 0;
        while (i < text.Length() && text[i] >= '0' && text[i] <= '9')
        {
            ++i;
            ++digits;
        }
        if (digits > 0 && i < text.Length() && text[i] == ']')
        {
            return true;
        }
        const usize next = text.Substring(at + 1).Find(key);
        if (next == text.Length() - at - 1)
        {
            break;
        }
        at += 1 + next;
    }
    return false;
}

// The `warning [A-Z0-9]+: ...` lines of a compile's text, as notes, except the Metal rename of `main`.
void NoteWarnings(StringView label, StringView target, StringView text)
{
    List<StringView> lines;
    gates::Lines(text, &lines);
    for (const StringView line : lines)
    {
        const usize at = line.Find("warning ");
        if (at == line.Length())
        {
            continue;
        }
        usize i = at + 8;
        const usize code = i;
        while (i < line.Length() && ((line[i] >= 'A' && line[i] <= 'Z') || (line[i] >= '0' && line[i] <= '9')))
        {
            ++i;
        }
        if (i == code || !line.Substring(i).StartsWith(": ") ||
            line.Find("entry point 'main' has been renamed") != line.Length())
        {
            continue;
        }
        Note(vsebuild::Concat({label, " (", target, "): ", line.Substring(at)}).View());
    }
}

struct PortabilityOptions
{
    StringView shader_dir;
    StringView work_dir;
    StringView slangc;
    StringView dxc;
    bool dxc_required = false;
    StringView metal_mint;
};

int Portability(const PortabilityOptions& o)
{
    const Text slangc = FindSlangc(o.slangc);
    if (slangc.Length() == 0)
    {
        vse::out::Print("SKIP: slangc was not found\n");
        return 0;
    }
    gates::ResetDirectory(o.work_dir);
    usize compiled = 0;
    usize dxc_checked = 0;
    usize metal_minted = 0;
    for (const Text& shader_text : ShaderList(o.shader_dir))
    {
        const StringView shader = shader_text.View();
        const StringView stage = StageOf(shader);
        // The keys to build: a permuted shader's manifest lists them; any other shader has the one empty key.
        List<Text> keys;  // the options of a key, blank separated; "" for none
        const Text manifest = Join(o.shader_dir, vsebuild::Concat({shader, ".perm"}).View());
        if (gates::PathExists(manifest.View()))
        {
            List<StringView> lines;
            const Text text = gates::ReadOrDie(manifest.View());
            gates::Lines(text.View(), &lines);
            for (const StringView l : lines)
            {
                if (l.StartsWith("key "))
                {
                    StringView opts = gates::Strip(l.Substring(4));
                    keys.Push(vsebuild::MakeText(opts == "-" ? StringView() : opts));
                }
            }
        }
        else
        {
            keys.Push(vsebuild::MakeText(""));
        }
        for (const Text& options : keys)
        {
            Text tag = vsebuild::MakeText("");
            List<Text> defines;
            List<StringView> words;
            gates::Split(options.View(), ' ', &words);
            for (const StringView w : words)
            {
                if (w.Length() > 0)
                {
                    Add(&defines, vsebuild::Concat({"-D", w, "=1"}).View());
                }
            }
            for (usize i = 0; i < options.Length(); ++i)
            {
                tag.Append(options.View()[i] == ' ' ? '+' : options.View()[i]);
            }
            for (const char* target : {"hlsl", "metal"})
            {
                const bool metal = StringView(target) == "metal";
                const Text out = Join(o.work_dir,
                                      vsebuild::Concat({shader, tag.View(), ".", metal ? "metal" : "hlsl"}).View());
                List<Text> args = Args({Join(o.shader_dir, vsebuild::Concat({shader, ".slang"}).View()).View(),
                                        "-target", target, "-entry", "main", "-stage", stage,
                                        "-matrix-layout-column-major"});
                AddAll(&args, defines);
                Add(&args, metal ? "-DENGINE_TARGET_METAL=1" : "-DENGINE_TARGET_D3D12=1");
                AddAll(&args, Args({"-o", out.View()}));
                const ToolRun run = Run(slangc.View(), args);
                const bool failed = run.code != 0 || HasSlangError(run.output.View());
                if (failed)
                {
                    Fail(vsebuild::Concat({"slangc could not compile ", shader, ".slang ", tag.View(), " to ", target,
                                           ":\n", run.output.View()})
                             .View());
                }
                if (!gates::PathExists(out.View()))
                {
                    Fail(vsebuild::Concat(
                             {"slangc wrote nothing for ", shader, ".slang ", tag.View(), " (", target, ")"})
                             .View());
                }
                if (gates::ReadOrDie(out.View()).Length() == 0)
                {
                    Fail(vsebuild::Concat(
                             {"slangc wrote an empty file for ", shader, ".slang ", tag.View(), " (", target, ")"})
                             .View());
                }
                NoteWarnings(vsebuild::Concat({shader, tag.View()}).View(), target, run.output.View());
                ++compiled;
                const Text base = Join(o.work_dir, vsebuild::Concat({shader, tag.View()}).View());
                if (metal && o.metal_mint.Length() > 0)
                {
                    const ToolRun mint = Run(o.metal_mint,
                                             Args({"--source", out.View(), "--stage", stage, "--out",
                                                   vsebuild::Concat({base.View(), ".metallib"}).View(), "--info",
                                                   vsebuild::Concat({base.View(), ".metallib.info"}).View()}));
                    if (mint.code != 0)
                    {
                        Fail(vsebuild::Concat(
                                 {"the Metal compiler rejected ", shader, tag.View(), ": ", mint.output.View()})
                                 .View());
                    }
                    ++metal_minted;
                }
                if (!metal && o.dxc.Length() > 0)
                {
                    const char* profile = stage == "fragment" ? "ps_6_0" : stage == "compute" ? "cs_6_0" : "vs_6_0";
                    const ToolRun dxc = Run(o.dxc, Args({"-T", profile, "-E", "main", out.View(), "-Fo",
                                                         vsebuild::Concat({base.View(), ".dxil"}).View()}));
                    if (dxc.code == 0)
                    {
                        ++dxc_checked;
                    }
                    else if (o.dxc_required)
                    {
                        Fail(
                            vsebuild::Concat({"dxc rejected the HLSL of ", shader, tag.View(), ": ", dxc.output.View()})
                                .View());
                    }
                    else
                    {
                        // Off Windows dxc is optional and the Linux package aborts (KNOWN-ISSUES.md): reported, not
                        // fatal.
                        Note(
                            vsebuild::Concat({"dxc rejected the HLSL of ", shader, tag.View(), ": ", dxc.output.View()})
                                .View());
                    }
                }
            }
        }
    }
    vse::out::Print(
        "compiled %zu outputs (HLSL and Metal) for the engine shaders; 0 known unavailable; dxc checked %zu; "
        "Metal minted %zu\n",
        compiled, dxc_checked, metal_minted);
    return 0;
}

int Usage(StringView detail)
{
    vse::out::PrintError(
        "shaders_check: %.*s\nusage: shaders_check --mode check|portability --shader-dir <dir> --work-dir <dir> "
        "[the options of the mode; see main.cpp]\n",
        static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {
        {"mode", true},       {"shader-dir", true}, {"work-dir", true},     {"shader-mint", true},
        {"slangc", true},     {"spirv-val", true},  {"dxil-dir", true},     {"dxil-compiler", true},
        {"metal-mint", true}, {"dxc", true},        {"dxc-required", false}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 11));
    StringView mode;
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("mode", mode))
    {
        return Usage(line.Ok() ? StringView("--mode is required, and nothing else") : line.Error());
    }
    auto get = [&](const char* name)
    {
        StringView v;
        line.TryGetOption(name, v);
        return v;
    };
    if (get("shader-dir").Length() == 0 || get("work-dir").Length() == 0)
    {
        return Usage("--shader-dir and --work-dir are required");
    }
    if (mode == "check")
    {
        if (get("shader-mint").Length() == 0)
        {
            return Usage("--shader-mint is required");
        }
        CheckOptions o;
        o.shader_dir = get("shader-dir");
        o.work_dir = get("work-dir");
        o.shader_mint = get("shader-mint");
        o.slangc = get("slangc");
        o.spirv_val = get("spirv-val");
        o.dxil_dir = get("dxil-dir");
        o.dxil_compiler = get("dxil-compiler");
        o.metal_mint = get("metal-mint");
        return Check(o);
    }
    if (mode == "portability")
    {
        PortabilityOptions o;
        o.shader_dir = get("shader-dir");
        o.work_dir = get("work-dir");
        o.slangc = get("slangc");
        o.dxc = get("dxc");
        o.dxc_required = line.HasFlag("dxc-required");
        o.metal_mint = get("metal-mint");
        return Portability(o);
    }
    return Usage("--mode is check or portability");
}
