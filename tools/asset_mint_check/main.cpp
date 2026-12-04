// asset_mint_check: the tool tests of asset_mint (Phase 22 Day 333; a C++ program since Phase 29 Day 528, it was
// check_mint.cmake): runs the tool over a copy of tests/asset/mint_sample and checks exit codes and messages.
//   asset_mint_check --sample <dir> --work <dir> --mode mint|verify|incremental|bad_source|gltf|edit|target
#include "build_paths.h"
#include "tool_test.h"

#include "cstr/format.h"
#include "log/output.h"
#include "os/command_line.h"

namespace
{

using gates::StringView;
using gates::Text;
using vse::InitializerList;

Text g_work = vsebuild::MakeText("");

Text W(StringView name)
{
    return vsebuild::Concat({g_work.View(), "/", name});
}

// Runs asset_mint with the arguments, expecting exit code `rc`; returns what it printed.
Text Run(int rc, InitializerList<StringView> args)
{
    gates::List<Text> list;
    for (const StringView a : args)
    {
        list.Push(vsebuild::MakeText(a));
    }
    return gates::RunExpecting(vse::build_paths::ENGINE_ASSET_MINT_PATH, list, rc).output;
}

void Expect(StringView text, const Text& output)
{
    gates::ExpectText(text, output.View());
}

void Require(bool condition, StringView message)
{
    if (!condition)
    {
        gates::Die(message);
    }
}

bool Exists(StringView name)
{
    return gates::PathExists(W(name).View());
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"sample", true}, {"work", true}, {"mode", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 3));
    StringView sample;
    StringView work;
    StringView mode;
    if (!line.Ok() || !line.TryGetOption("sample", sample) || !line.TryGetOption("work", work) ||
        !line.TryGetOption("mode", mode))
    {
        vse::out::PrintError("usage: asset_mint_check --sample <dir> --work <dir> --mode <mode>\n");
        return 64;
    }
    g_work = vsebuild::MakeText(work);
    gates::CopyTree(sample, work);
    const Text project = W("assets.project");
    const StringView p = project.View();

    if (mode == "mint")
    {
        Run(0, {"check", p});
        Text out = Run(0, {"mint", p});
        Expect("7 sources: 7 minted, 0 unchanged, 7 blob files written, 0 failed", out);
        out = Run(0, {"list", p});
        Expect("/materials/brick", out);
        Expect("/levels/main", out);
        out = Run(0, {"list", p, "--skeletons"});
        Expect("2 joints", out);
        Expect("used by animation clips/idle.anim.blob", out);
    }
    else if (mode == "verify")
    {
        Run(0, {"mint", p});
        Run(0, {"pack", p});
        const Text out = Run(0, {"verify", p});
        Expect("the output verifies", out);
        Require(Exists("out/sample.pak"), "the pak was not written");
    }
    else if (mode == "incremental")
    {
        Run(0, {"mint", p});
        Text out = Run(0, {"mint", p});
        Expect("7 sources: 0 minted, 7 unchanged, 0 blob files written, 0 failed", out);
        const Text brick = W("src/materials/brick.mat.src");
        gates::WriteOrDie(brick.View(),
                          vsebuild::Concat({gates::ReadOrDie(brick.View()).View(), "# a comment\n"}).View());
        out = Run(0, {"mint", p});
        Expect("1 minted, 6 unchanged, 0 blob files written", out);
        out = Run(0, {"mint", p, "--force"});
        Expect("7 minted, 0 unchanged, 0 blob files written", out);
    }
    else if (mode == "bad_source")
    {
        const Text broken = W("src/meshes/broken.mesh.src");
        gates::WriteOrDie(broken.View(), "id 0000000000000bad\nbogus record\n");
        Text out = Run(1, {"mint", p});
        Expect("meshes/broken.mesh.src:2", out);
        Expect("7 minted", out);
        Expect("1 failed", out);
        gates::WriteOrDie(broken.View(), "v 0 0 0\n");
        out = Run(1, {"mint", p});
        Expect("asset_mint adopt", out);
        out = Run(0, {"adopt", p});
        Expect("adopted 1 sources", out);
        out = Run(0, {"adopt", p});
        Expect("adopted 0 sources", out);
        // A project file that cannot be read stops there: no walk of a folder that was never named.
        const Text nope = W("nope.project");
        out = Run(1, {"verify", nope.View()});
        Expect("the project file cannot be read", out);
        Require(out.View().Find("resources.table") == out.Length(),
                vsebuild::Concat({"verify went on after the project file failed:\n", out.View()}).View());
    }
    else if (mode == "gltf")
    {
        // The import-gltf command over a textured, skinned and animated glTF (tests/asset/data/gltf/model.gltf).
        const Text model = vsebuild::Concat({sample, "/../data/gltf/model.gltf"});
        const Text imported = W("imported");
        const Text manifest = W("model.import");
        const Text out_arg = vsebuild::Concat({"--out=", imported.View()});
        const Text manifest_arg = vsebuild::Concat({"--manifest=", manifest.View()});
        Text out = Run(0, {"import-gltf", model.View(), out_arg.View(), manifest_arg.View()});
        Expect("imported 5 resources", out);
        static const char* const kBlobs[] = {"textures/gradient", "materials/painted", "skeletons/rig", "meshes/quad",
                                             "clips/sway_rig"};
        for (const char* blob : kBlobs)
        {
            Require(Exists(vsebuild::Concat({"imported/gltf/", blob, ".blob"}).View()),
                    vsebuild::Concat({"the import wrote no ", blob}).View());
        }
        const Text first = gates::ReadOrDie(W("imported/gltf/meshes/quad.blob").View());
        // A second import with the manifest of the first keeps every id: the blobs are byte-identical.
        const Text again = W("again");
        const Text again_arg = vsebuild::Concat({"--out=", again.View()});
        Run(0, {"import-gltf", model.View(), again_arg.View(), manifest_arg.View()});
        const Text second = gates::ReadOrDie(W("again/gltf/meshes/quad.blob").View());
        Require(first.View() == second.View(), "the second import changed the mesh blob");
        // The blobs pack into a pak that verifies.
        const Text pak = W("imported.pak");
        Run(0, {"pack", imported.View(), pak.View()});
        // --emit-level adds the default scene as a level; with the manifest of the first import the level is
        // byte-identical.
        const Text with_level = W("with_level");
        const Text level_arg = vsebuild::Concat({"--out=", with_level.View()});
        const Text level_manifest = W("model_level.import");
        const Text level_manifest_arg = vsebuild::Concat({"--manifest=", level_manifest.View()});
        out = Run(0, {"import-gltf", model.View(), level_arg.View(), level_manifest_arg.View(), "--emit-level"});
        Expect("imported 6 resources", out);
        const gates::List<Text> levels = gates::BlobsIn(W("with_level/gltf/levels").View());
        if (levels.Size() != 1)
        {
            char message[64];
            vse::FormatTo(message, sizeof(message), "the import with --emit-level wrote %zu levels", levels.Size());
            gates::Die(message);
        }
        const Text level_first = gates::ReadOrDie(
            vsebuild::Concat({W("with_level/gltf/levels").View(), "/", levels[0].View()}).View());
        const Text level_again = W("with_level_again");
        const Text level_again_arg = vsebuild::Concat({"--out=", level_again.View()});
        Run(0, {"import-gltf", model.View(), level_again_arg.View(), level_manifest_arg.View(), "--emit-level"});
        const gates::List<Text> levels_again = gates::BlobsIn(W("with_level_again/gltf/levels").View());
        Require(levels_again.Size() == 1, "the second import with --emit-level wrote another number of levels");
        const Text level_second = gates::ReadOrDie(
            vsebuild::Concat({W("with_level_again/gltf/levels").View(), "/", levels_again[0].View()}).View());
        Require(level_first.View() == level_second.View(), "the second import changed the level blob");
        // A refusal exits 1 and names the glTF object.
        const Text bad = W("bad.gltf");
        gates::WriteOrDie(bad.View(), "{\"asset\":{\"version\":\"2.0\"},\"meshes\":[{\"primitives\":[{\"attributes\":"
                                      "{\"NORMAL\":0}}]}]}");
        const Text bad_out = vsebuild::Concat({"--out=", W("bad_out").View()});
        Run(1, {"import-gltf", bad.View(), bad_out.View()});
        // A bad option value is a usage error.
        const Text x_out = vsebuild::Concat({"--out=", W("x").View()});
        Run(64, {"import-gltf", model.View(), x_out.View(), "--scale=abc"});
    }
    else if (mode == "edit")
    {
        Run(0, {"mint", p});
        Text out = Run(0, {"refs", p, "/textures/brick"});
        Expect("/materials/brick", out);
        out = Run(1, {"delete", p, "/textures/brick"});
        Expect("materials/brick.mat.src", out);
        Expect("nothing was removed", out);
        Require(Exists("src/textures/brick.tex.src"), "a referenced asset was removed");
        Run(0, {"rename", p, "/textures/brick", "stone"});
        Run(0, {"move", p, "/meshes/rock", "props"});
        Run(0, {"mint", p});
        Run(0, {"copy", p, "/props/rock", "/props/rock2"});
        out = Run(0, {"mint", p});
        Expect("8 sources", out);
        out = Run(0, {"unmint", p, "/materials/brick"});
        Expect("texture albedo_tex /textures/stone", out);
        Run(1, {"rename", p, "/nothing/here", "x"});
    }
    else if (mode == "target")
    {
        Run(0, {"mint", p});
        Run(0, {"pack", p});
        Run(0, {"pack", p, "--target", "1"});
        Require(Exists("out/sample.t1.pak"), "the pak of target 1 was not written");
        Run(0, {"verify", p, "--target", "1", "--require-current"});
        Text out = Run(1, {"pack", p, "--target", "9"});
        Expect("textures/brick", out);
        const Text minted = W("out");
        out = Run(0, {"remint", minted.View()});
        Expect("0 upgraded", out);
        Run(0, {"remint", p});
        Run(64, {"verify", p, "--force"});  // an option the command does not take: the usage, exit code 64
    }
    else
    {
        gates::Die(vsebuild::Concat({"unknown mode '", mode, "'"}).View());
    }
    vse::out::Print("asset_mint_check: %.*s ok\n", static_cast<int>(mode.Length()), mode.Data());
    return 0;
}
