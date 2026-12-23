// The game's models, as minted into its pak: every model loads, the characters are skinned and their clips move them,
// and a second mint gives the same bytes.
#include "asset/clip.h"
#include "asset/cpu_loaders.h"
#include "asset/mesh.h"
#include "asset/pak.h"
#include "asset/pak_backend.h"
#include "asset/resource_table.h"
#include "asset/resource_manager.h"
#include "asset/skeleton.h"
#include "containers/vector.h"
#include "cstr/mem_ops.h"
#include "io/file.h"
#include "io/path.h"
#include "os/process.h"
#include "temp_dir.h"
#include "string/string.h"

#include <catch2/catch_test_macros.hpp>

using namespace vse;

namespace
{

constexpr const char* kModels[] = {"station/corridor",
                                   "station/corridor-corner",
                                   "station/corridor-junction",
                                   "station/corridor-intersection",
                                   "station/corridor-end",
                                   "station/corridor-transition",
                                   "station/corridor-wide",
                                   "station/room-small",
                                   "station/room-wide",
                                   "station/room-large",
                                   "station/gate",
                                   "station/gate-door",
                                   "station/gate-lasers",
                                   "station/cables",
                                   "station/stairs",
                                   "blaster/crate-small",
                                   "blaster/crate-medium",
                                   "blaster/crate-wide",
                                   "blaster/blaster-e",
                                   "blaster/blaster-p",
                                   "characters/character-male-a",
                                   "characters/character-soldier",
                                   "characters/character-robot",
                                   "characters/character-alien"};

struct GamePak
{
    asset::TypeRegistry types;
    asset::PakReader reader;
    asset::ResourceTable names;

    bool Open()
    {
        io::Path path;
        io::FilePtr file;
        return io::Path::Parse(StringView(GAME_PAK_FILE), io::NativePathStyle(), &path) &&
               io::File::Open(path, io::OpenMode::Read, io::kOpenNone, &file).Ok() &&
               asset::PakReader::Open(Move(file), types, 0, &reader).Ok() && reader.ReadNames(types, &names).Ok();
    }
};

}  // namespace

TEST_CASE("Game assets: every model of the design loads from the pak", "[game][asset]")
{
    asset::TypeRegistry types;
    io::Path path;
    REQUIRE(io::Path::Parse(StringView(GAME_PAK_FILE), io::NativePathStyle(), &path));
    UniquePtr<asset::PakBackend> backend;
    REQUIRE(asset::PakBackend::Open(path, types, 0, &backend).Ok());
    asset::ManagerConfig config;
    config.buffer_pool_bytes = u64{64} << 20;
    asset::ResourceManager manager(types, config);
    asset::RegisterCpuLoaders(&manager);
    REQUIRE(manager.Mount(StringView("/"), backend.Get(), 0).Ok());
    REQUIRE(manager.Mounts().RefreshTables().Ok());

    GamePak pak;
    REQUIRE(pak.Open());
    CHECK(pak.reader.Verify(pak.types).Ok());
    for (const char* model : kModels)
    {
        INFO(model);
        String<HeapAllocator> prefix(HeapAllocator::Default(), StringView("/models/"));
        prefix.Append(StringView(model).Substring(StringView(model).IndexOf('/') + 1));
        prefix.Append(StringView("/"));
        Vector<asset::TableEntryView> entries;
        pak.names.ListPrefix(prefix.View(), &entries);
        u32 meshes = 0;
        u32 skeletons = 0;
        Vector<StringView> moving;  // the names of the clips in which some joint turns or moves
        for (const asset::TableEntryView& entry : entries)
        {
            if (entry.type == asset::types::kMesh)
            {
                asset::Handle<asset::MeshView> mesh;
                REQUIRE(manager.Load<asset::MeshView>(entry.id, &mesh).Ok());
                CHECK(mesh.Get()->VertexCount() > 0);
                ++meshes;
            }
            else if (entry.type == asset::types::kSkeleton)
            {
                asset::Handle<asset::SkeletonView> skeleton;
                REQUIRE(manager.Load<asset::SkeletonView>(entry.id, &skeleton).Ok());
                ++skeletons;
            }
            else if (entry.type == asset::types::kAnimation)
            {
                asset::Handle<asset::ClipView> clip;
                REQUIRE(manager.Load<asset::ClipView>(entry.id, &clip).Ok());
                const asset::ClipView& view = *clip.Get();
                bool moves = false;
                for (u32 t = 0; t < view.TrackCount(); ++t)
                {
                    const asset::ClipSample a = view.Sample(t, 0.0f);
                    const asset::ClipSample b = view.Sample(t, view.Duration() * 0.25f);
                    moves = moves || MemCompare(a.rotation.Data(), b.rotation.Data(), sizeof(f32) * 4) != 0 ||
                            MemCompare(a.translation.Data(), b.translation.Data(), sizeof(f32) * 3) != 0;
                }
                if (moves)
                {
                    moving.Push(entry.path.Substring(entry.path.LastIndexOf('/') + 1));
                }
            }
        }
        CHECK(meshes > 0);
        if (StringView(model).StartsWith(StringView("characters/")))
        {
            CHECK(skeletons == 2);  // the body and the head
            for (const char* name :
                 {"idle_skin0", "walk_skin0", "sprint_skin0", "die_skin0", "holding-right-shoot_skin0"})
            {
                INFO(name);
                bool found = false;
                for (const StringView clip : moving)
                {
                    found = found || clip == StringView(name);
                }
                CHECK(found);
            }
            // The head has its own clip of each animation; not every one moves it.
            for (const char* name :
                 {"idle_skin1", "walk_skin1", "sprint_skin1", "die_skin1", "holding-right-shoot_skin1"})
            {
                INFO(name);
                String<HeapAllocator> path(HeapAllocator::Default(), prefix.View());
                path.Append(StringView("clips/"));
                path.Append(StringView(name));
                asset::ResourceId id;
                CHECK(pak.names.Resolve(path.View(), &id));
            }
        }
    }
}

TEST_CASE("Game assets: minting the models again gives the same bytes", "[game][asset]")
{
    io_test::TempDir dir;
    const io::Path again = dir.Path().Join("again.pak");
    Vector<String<HeapAllocator>> texts;
    texts.Push(String<HeapAllocator>(HeapAllocator::Default(), StringView("pack-gltf")));
    texts.Push(String<HeapAllocator>(HeapAllocator::Default(), again.View()));
    // The order of the build step, which the pak does not depend on: given here from the last model to the first.
    for (usize i = sizeof(kModels) / sizeof(kModels[0]); i > 0; --i)
    {
        String<HeapAllocator> file(HeapAllocator::Default(), StringView(GAME_MODELS_DIR));
        file.Append(StringView("/"));
        file.Append(StringView(kModels[i - 1]));
        file.Append(StringView(".glb"));
        texts.Push(Move(file));
    }
    for (const char* loop : {"--loop=idle", "--loop=walk", "--loop=sprint"})
    {
        texts.Push(String<HeapAllocator>(HeapAllocator::Default(), StringView(loop)));
    }
    Vector<StringView> arguments;
    for (const String<HeapAllocator>& text : texts)
    {
        arguments.Push(text.View());
    }
    os::ProcessOptions options;
    options.program = StringView(GAME_PAK_MINTER);
    options.arguments = Span<const StringView>(arguments.Data(), arguments.Size());
    options.stdout_to = os::ProcessOutput::Null;
    os::Process process;
    REQUIRE(os::Process::Spawn(options, &process) == os::SpawnError::None);
    os::ProcessExit exit;
    REQUIRE(process.Wait(&exit));
    REQUIRE(exit.Succeeded());

    io::Path built_path;
    REQUIRE(io::Path::Parse(StringView(GAME_PAK_FILE), io::NativePathStyle(), &built_path));
    Vector<u8> built;
    Vector<u8> minted;
    REQUIRE(io::ReadFile(built_path, &built).Ok());
    REQUIRE(io::ReadFile(again, &minted).Ok());
    REQUIRE(built.Size() == minted.Size());
    CHECK(MemCompare(built.Data(), minted.Data(), built.Size()) == 0);
}
