#include <catch2/catch_test_macros.hpp>

#include "asset/cpu_loaders.h"
#include "asset/memory_backend.h"
#include "asset/resource_manager.h"
#include "asset/texture.h"
#include "containers/vector.h"
#include "mem/heap_allocator.h"
#include "particles/particles.h"

namespace vse::particles
{
namespace
{

using asset::ResourceId;

struct Rig
{
    asset::TypeRegistry types;
    asset::HostMemoryBackend backend;
    UniquePtr<asset::ResourceManager> manager;

    Rig() : types(), backend(types, u64{16} << 20)
    {
        asset::ManagerConfig config;
        config.buffer_pool_bytes = u64{16} << 20;
        manager = MakeUnique<asset::ResourceManager>(types, config);
        asset::RegisterCpuLoaders(manager.Get());
        RegisterParticleLoader(manager.Get());
        REQUIRE(manager->Mount(StringView("/"), &backend, 0).Ok());
    }

    void AddEffect(u64 id, ResourceId texture)
    {
        EmitterEntry e;
        e.name[0] = 'a';
        e.texture = texture;
        Vector<byte> blob;
        REQUIRE(WriteBlob(types, ResourceId::FromValue(id), Span<const EmitterEntry>(&e, 1), &blob) == Status::Ok);
        REQUIRE(backend.Add(ResourceId::FromValue(id), ByteSpan(blob.Data(), blob.Size())).Ok());
    }

    void AddTexture(u64 id)
    {
        const byte texel[4] = {byte{255}, byte{255}, byte{255}, byte{255}};
        const ByteSpan level(texel, 4);
        asset::TextureBuildInput input;
        input.format = rhi::Format::RGBA8_UNorm;
        input.width = 1;
        input.height = 1;
        input.subresources = Span<const ByteSpan>(&level, 1);
        Vector<byte> blob;
        REQUIRE(asset::BuildTextureBlob(types, ResourceId::FromValue(id), input, &blob).Ok());
        REQUIRE(backend.Add(ResourceId::FromValue(id), ByteSpan(blob.Data(), blob.Size())).Ok());
    }
};

}  // namespace

TEST_CASE("ParticleLoader: a load by asset id returns the checked effect", "[particles][loader]")
{
    Rig rig;
    rig.AddEffect(1, ResourceId::None());
    asset::Handle<ParticleBlobView> handle;
    REQUIRE(rig.manager->Load<ParticleBlobView>(ResourceId::FromValue(1), &handle).Ok());
    REQUIRE(handle.IsValid());
    CHECK(handle.Get()->EmitterCount() == 1);
    CHECK(rig.manager->Stats().resident == 1);
}

TEST_CASE("ParticleLoader: the textures an effect names are loaded with it, and a missing one fails the load",
          "[particles][loader]")
{
    Rig rig;
    rig.AddEffect(1, ResourceId::FromValue(2));
    asset::Handle<ParticleBlobView> handle;
    asset::LoadFailure failure;
    // No texture anywhere: the whole closure fails, nothing stands in for it.
    CHECK(rig.manager->Load<ParticleBlobView>(ResourceId::FromValue(1), &handle, &failure).Code() ==
          asset::ErrorCode::MissingDependency);
    CHECK_FALSE(handle.IsValid());
    CHECK(rig.manager->Stats().resident == 0);
    rig.AddTexture(2);
    REQUIRE(rig.manager->Load<ParticleBlobView>(ResourceId::FromValue(1), &handle, &failure).Ok());
    CHECK(handle.Get()->Emitter(0).texture.Value() == 2);
    CHECK(rig.manager->Stats().resident == 2);
}

TEST_CASE("ParticleLoader: a blob of another type is not an effect", "[particles][loader]")
{
    Rig rig;
    rig.AddTexture(5);
    asset::Handle<ParticleBlobView> handle;
    CHECK(rig.manager->Load<ParticleBlobView>(ResourceId::FromValue(5), &handle).Failed());
    CHECK_FALSE(handle.IsValid());
}

}  // namespace vse::particles
