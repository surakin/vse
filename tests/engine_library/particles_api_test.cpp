// The C API's particles are the particle module's: the same frames give the same hash, and the fixtures of the C sample
// are the blobs their source texts make.
#include <catch2/catch_test_macros.hpp>

#include "asset/cpu_loaders.h"
#include "asset/memory_backend.h"
#include "asset/resource_manager.h"
#include "containers/vector.h"
#include "cstr/cstr.h"
#include "ecs/transform.h"
#include "ecs/world.h"
#include "io/file.h"
#include "io/path.h"
#include "particle_source.h"
#include "particles/particles.h"
#include "string_view.h"

using namespace vse;

namespace
{

// The hash of HashWalk in host_particles.c, which holds it as EXPECTED_HASH.
constexpr u64 kPaHash = 0x17b3570094413a8aull;

Vector<u8> PaRead(const char* name)
{
    io::Path path;
    REQUIRE(io::Path::Parse(StringView(name, CStrLength(name)), io::NativePathStyle(), &path));
    Vector<u8> bytes;
    REQUIRE(io::ReadFile(path, &bytes).Ok());
    return bytes;
}

Vector<byte> PaBlob(const char* source, const char* blob)
{
    const Vector<u8> text = PaRead(source);
    asset::TypeRegistry types;
    Vector<byte> minted;
    asset::ParticleSourceError error;
    REQUIRE(asset::MintParticles(StringView(reinterpret_cast<const char*>(text.Data()), text.Size()), types, &minted,
                                 &error)
                .Ok());
    const Vector<u8> kept = PaRead(blob);
    REQUIRE(kept.Size() == minted.Size());
    CHECK(MemCompare(kept.Data(), minted.Data(), kept.Size()) == 0);
    return minted;
}

}  // namespace

TEST_CASE("C API particles: the fixtures are minted sources and the walk is the module's",
          "[engine_library][particles]")
{
    const Vector<byte> spray = PaBlob(FIXTURES "/spray.particles.src", FIXTURES "/spray.particles.blob");
    const Vector<byte> pops = PaBlob(FIXTURES "/pops.particles.src", FIXTURES "/pops.particles.blob");

    asset::TypeRegistry types;
    asset::HostMemoryBackend backend(types, u64{16} << 20);
    REQUIRE(
        backend.Add(asset::ResourceId::FromValue(0x9a7100000000ac01ull), ByteSpan(spray.Data(), spray.Size())).Ok());
    REQUIRE(backend.Add(asset::ResourceId::FromValue(0x9a7100000000ac02ull), ByteSpan(pops.Data(), pops.Size())).Ok());
    asset::ResourceManager manager(types, asset::ManagerConfig());
    asset::RegisterCpuLoaders(&manager);
    particles::RegisterParticleLoader(&manager);
    REQUIRE(manager.Mount(StringView("/"), &backend, 0).Ok());

    particles::ParticleWorld effects{particles::ParticleConfig(), nullptr};
    particles::ParticleSystem driver(&effects, &manager);
    ecs::World world;
    const u64 ids[2] = {0x9a7100000000ac01ull, 0x9a7100000000ac02ull};
    for (u32 i = 0; i < 2; ++i)
    {
        ecs::LocalTransform at;
        at.position = Vec3d(i == 0 ? 0.0 : 3.0, 0.0, 0.0);
        const ecs::Entity e = ecs::CreateTransformEntity(world, at);
        particles::ParticleEmitter emitter;
        emitter.asset = ids[i];
        REQUIRE(world.Add(e, emitter) == ecs::Status::Ok);
    }
    for (u32 f = 0; f < 30; ++f)
    {
        driver.Update(world, static_cast<f32>(1.0 / 60.0));
    }
    CHECK(effects.Hash() == kPaHash);
}
