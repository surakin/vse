// asset_demo: Phase 22 Day 339. A host's run-time import in one program: a glTF file is imported from memory
// (`asset::ImportGltf`, or `ImportGltfAsync` with
// --async), the result is added to a host memory backend, mounted on a resource manager, and every mesh, skeleton and
// clip is loaded through the manager (by path and by id, then again through the AsyncLoader), the textures and
// materials are opened as blobs. The program prints what it did and fails when a load converted anything
// (`load_conversions` must be 0), when a blob does not verify, or when an id differs between loads.
//
//   asset_demo --import FILE.gltf|FILE.glb [--async] [--prefix /PATH] [--scale X]
//
// Headless: nothing is drawn.
#include "app/application.h"
#include "asset/async_loader.h"
#include "log/output.h"
#include "asset/cpu_loaders.h"
#include "asset/material.h"
#include "asset/memory_backend.h"
#include "asset/mesh.h"
#include "asset/resource_manager.h"
#include "asset/skeleton.h"
#include "asset/texture.h"
#include "asset_import/gltf_async.h"
#include "asset_import/gltf_import.h"
#include "asset_import/import_settings.h"
#include "containers/vector.h"
#include "cstr/cstr.h"
#include "cstr/mem_ops.h"
#include "cstr/number.h"
#include "io/file.h"
#include "io/path.h"
#include "settings/registry.h"

using namespace vse;

namespace
{

const os::CommandLineOption kOptions[] = {{"import", true}, {"async", false}, {"prefix", true}, {"scale", true}};

bool ReadFile(const io::Path& path, u64 max_bytes, Vector<u8>* out)
{
    io::FilePtr in;
    if (io::File::Open(path, io::OpenMode::Read, io::kOpenNone, &in).Failed())
    {
        return false;
    }
    return io::ReadAll(*in, out, max_bytes).Ok();
}

// Reads the files a glTF names from its own folder.
class DirectorySource final : public asset::GltfSource
{
public:
    explicit DirectorySource(const io::Path& directory) : directory_(directory) {}
    asset::Status Read(StringView name, u64 max_bytes, Vector<byte>* out) override
    {
        io::Path relative;
        io::Path full;
        Vector<u8> bytes;
        if (!io::Path::Parse(name, io::NativePathStyle(), &relative) || !directory_.TryJoin(relative, &full) ||
            !ReadFile(full, max_bytes, &bytes))
        {
            return asset::Status::Make(asset::ErrorCode::NotFound, "the file cannot be read");
        }
        *out = static_cast<Vector<byte>&&>(bytes);
        return asset::Status::Success();
    }

private:
    io::Path directory_;
};

i32 Refused(const char* what)
{
    out::PrintError("asset_demo: %s\n", what);
    return 1;
}

const char kUsage[] =
    "usage: asset_demo --import FILE.gltf|FILE.glb [--async] [--prefix /PATH] [--scale X] [--set KEY=VALUE | --assets-import-*]\n";

void RegisterSettings(settings::Registry* registry, void*)
{
    asset::RegisterImportSettings(registry);
}

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "asset_demo";
    desc.usage = kUsage;
    desc.options = Span<const os::CommandLineOption>(kOptions, 4);
    desc.register_settings = &RegisterSettings;
    desc.window = false;
    desc.headless_option = false;
    return desc;
}

// The import runs once, from the start hook.
class AssetDemo final : public app::Application
{
public:
    AssetDemo() : app::Application(Desc()) {}

protected:
    bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override;
    bool OnStart() override
    {
        Quit(Import());
        return true;
    }
    jobs::Scheduler::Config OnSchedulerConfig() override
    {
        jobs::Scheduler::Config config;
        config.participants = 3;
        config.pin = false;
        return config;
    }

private:
    i32 Import();

    String<HeapAllocator> file_{HeapAllocator::Default()};
    String<HeapAllocator> prefix_{HeapAllocator::Default()};
    bool has_prefix_ = false;
    bool async_ = false;
    bool has_scale_ = false;
    f32 scale_ = 1.0f;
};

bool AssetDemo::OnCommandLine(const os::CommandLine<HeapAllocator>& line)
{
    const auto usage = []
    {
        out::PrintError("%s", kUsage);
        return false;
    };
    StringView value;
    if (line.ArgCount() != 0 || !line.TryGetOption(StringView("import"), value))
    {
        return usage();
    }
    file_ = String<HeapAllocator>(HeapAllocator::Default(), value);
    async_ = line.HasFlag("async");
    if (line.TryGetOption(StringView("prefix"), value))
    {
        has_prefix_ = true;
        prefix_ = String<HeapAllocator>(HeapAllocator::Default(), value);
    }
    if (line.TryGetOption(StringView("scale"), value))
    {
        const ParseDoubleResult parsed = ParseDoubleExact(value.Data(), value.Data() + value.Length());
        if (!parsed.ok)
        {
            return usage();
        }
        has_scale_ = true;
        scale_ = static_cast<f32>(parsed.value);
    }
    return true;
}

i32 AssetDemo::Import()
{
    io::Path file_path;
    if (!io::Path::Parse(file_.View(), io::NativePathStyle(), &file_path))
    {
        out::PrintError("%s", kUsage);
        return kExitUsage;
    }
    const settings::Registry& registry = Settings().GetRegistry();
    asset::ImportOptions options;
    options.limits = asset::ImportLimitsFromSettings(registry);
    asset::ApplyImportLightSettings(registry, &options);
    if (has_prefix_)
    {
        options.path_prefix = prefix_.View();
    }
    if (has_scale_)
    {
        options.scale = scale_;
    }
    Vector<u8> file;
    if (!ReadFile(file_path, options.limits.max_file_bytes, &file))
    {
        return Refused("the glTF file could not be read");
    }
    DirectorySource source(file_path.Parent());

    // 1. Import, in the calling thread or as a job.
    asset::ImportResult result;
    asset::GltfError error;
    asset::Status status;
    if (async_)
    {
        Vector<byte> bytes;
        bytes.Resize(file.Size());
        MemCopy(bytes.Data(), file.Data(), file.Size());
        UniquePtr<asset::ImportTicket> ticket = asset::ImportGltfAsync(Jobs(), static_cast<Vector<byte>&&>(bytes),
                                                                       source, options);
        status = ticket->Finish(&result, &error);
    }
    else
    {
        status = asset::ImportGltf(ByteSpan(file.Data(), file.Size()), source, options, &result, &error);
    }
    for (usize i = 0; i < result.report.notes.Size(); ++i)
    {
        out::PrintError("asset_demo: %s\n", result.report.notes[i].CStr());
    }
    if (status.Failed())
    {
        out::PrintError("asset_demo: the import was refused: %s\n", asset::GltfMessage(error, status));
        return 1;
    }

    // 2. The host's memory backend, mounted on a manager.
    asset::TypeRegistry types;
    asset::HostMemoryBackend backend(types, u64{1} << 30);
    if (asset::ImportIntoBackend(backend, result).Failed())
    {
        return Refused("the result could not be added to the memory backend");
    }
    asset::ManagerConfig manager_config;
    manager_config.buffer_pool_bytes = u64{256} << 20;
    asset::ResourceManager manager(types, manager_config);
    asset::RegisterCpuLoaders(&manager);
    if (manager.Mount(StringView("/"), &backend, 0).Failed() || manager.Mounts().RefreshTables().Failed())
    {
        return Refused("the backend could not be mounted");
    }

    // 3. Every resource: blobs verify, CPU resources load through the manager by path, by id and asynchronously.
    u32 meshes = 0;
    u32 skeletons = 0;
    u32 clips = 0;
    u32 textures = 0;
    u32 materials = 0;
    asset::AsyncLoader loader(manager, Jobs());
    for (usize i = 0; i < result.resources.Size(); ++i)
    {
        const asset::ImportedResource& r = result.resources[i];
        const ByteSpan blob(r.blob.Data(), r.blob.Size());
        if (r.type == asset::types::kMesh)
        {
            asset::Handle<asset::MeshView> by_path;
            asset::Handle<asset::MeshView> by_id;
            if (manager.LoadPath<asset::MeshView>(r.path.View(), &by_path).Failed() ||
                manager.Load<asset::MeshView>(r.id, &by_id).Failed() || by_path.Get() != by_id.Get() ||
                by_path.Get()->CheckIndices().Failed() || by_path.Get()->CheckSkin().Failed())
            {
                return Refused("a mesh did not load");
            }
            asset::LoadTicket ticket = loader.LoadAsync<asset::MeshView>(r.id);
            asset::Handle<asset::MeshView> async;
            if (loader.Wait(ticket).Failed() || ticket.Finish(&async).Failed() || async.Get() != by_id.Get())
            {
                return Refused("a mesh did not load asynchronously");
            }
            ++meshes;
        }
        else if (r.type == asset::types::kSkeleton)
        {
            asset::Handle<asset::SkeletonView> handle;
            if (manager.Load<asset::SkeletonView>(r.id, &handle).Failed())
            {
                return Refused("a skeleton did not load");
            }
            ++skeletons;
        }
        else if (r.type == asset::types::kAnimation)
        {
            asset::Handle<asset::ClipView> handle;
            if (manager.Load<asset::ClipView>(r.id, &handle).Failed())
            {
                return Refused("a clip did not load");
            }
            ++clips;
        }
        else if (r.type == asset::types::kTexture)
        {
            asset::TextureView view;
            if (view.Open(blob, types).Failed() || view.Id() != r.id)
            {
                return Refused("a texture blob does not verify");
            }
            ++textures;
        }
        else if (r.type == asset::types::kMaterial)
        {
            asset::MaterialAssetData data;
            asset::ResourceId id;
            if (asset::LoadMaterialBlob(blob, types, &data, &id).Failed() || id != r.id)
            {
                return Refused("a material blob does not verify");
            }
            ++materials;
        }
    }
    const asset::ResourceStats stats = manager.Stats();
    if (stats.load_conversions != 0)
    {
        return Refused("a load converted data (load_conversions must be 0)");
    }
    out::Print(
        "asset_demo: imported %u resources (%u meshes, %u skeletons, %u clips, %u textures, %u materials), %u warnings; "
        "loaded %u, load_conversions %u, %u bytes read\n",
        static_cast<unsigned>(result.resources.Size()), meshes, skeletons, clips, textures, materials,
        static_cast<unsigned>(result.report.warnings), static_cast<unsigned>(stats.loads),
        static_cast<unsigned>(stats.load_conversions), static_cast<unsigned>(stats.bytes_read));
    out::Print("asset_demo: ok\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv)
{
    AssetDemo demo;
    return demo.Main(argc, argv);
}
