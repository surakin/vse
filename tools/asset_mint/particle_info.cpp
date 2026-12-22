#include "particle_info.h"

#include "asset/blob.h"
#include "asset/cpu_loaders.h"
#include "lang/scalar.h"
#include "containers/shared_bytes.h"
#include "cstr/mem_ops.h"
#include "log/output.h"
#include "particles/particle_blob.h"

namespace vse::asset_mint
{

namespace
{

const char* ParticleStatusText(particles::Status status)
{
    switch (status)
    {
    case particles::Status::Ok: return "ok";
    case particles::Status::Unsupported: return "unsupported type, version or feature";
    case particles::Status::Corrupt: return "corrupt";
    default: return "invalid";
    }
}

const char* ParticleShapeText(particles::ShapeKind kind)
{
    switch (kind)
    {
    case particles::ShapeKind::Point: return "point";
    case particles::ShapeKind::Sphere: return "sphere";
    case particles::ShapeKind::Hemisphere: return "hemisphere";
    case particles::ShapeKind::Box: return "box";
    case particles::ShapeKind::Disc: return "disc";
    case particles::ShapeKind::Cone: return "cone";
    case particles::ShapeKind::Edge: return "edge";
    case particles::ShapeKind::Surface: return "mesh";
    }
    return "?";
}

const char* ParticleBlendText(particles::BlendMode blend)
{
    switch (blend)
    {
    case particles::BlendMode::Alpha: return "alpha";
    case particles::BlendMode::Additive: return "additive";
    case particles::BlendMode::Premultiplied: return "premultiplied";
    }
    return "?";
}

particles::Status OpenParticleBlob(const Vector<byte>& bytes, particles::ParticleBlobView* view)
{
    SharedBytesPtr shared = CopyShared(bytes);
    asset::TypeRegistry types;
    const particles::Status opened = view->Open(shared, types);
    if (opened != particles::Status::Ok)
    {
        out::PrintError("asset_mint: not a particle blob this tool can read: %s\n", ParticleStatusText(opened));
    }
    return opened;
}

// The named asset among the given blobs, of the wanted kind and whole.
bool ParticleAssetOk(asset::ResourceId id, asset::ResourceType type, const char* kind, Span<const Vector<byte>> assets)
{
    asset::TypeRegistry types;
    for (const Vector<byte>& file : assets)
    {
        asset::BlobReader reader;
        if (reader.Open(ByteSpan(file.Data(), file.Size()), types).Failed() || reader.Id() != id)
        {
            continue;
        }
        if (reader.Type() != type)
        {
            out::PrintError("asset_mint: asset %016llx is not a %s\n", static_cast<unsigned long long>(id.Value()),
                            kind);
            return false;
        }
        if (reader.Verify().Failed())
        {
            out::PrintError("asset_mint: asset %016llx is damaged\n", static_cast<unsigned long long>(id.Value()));
            return false;
        }
        return true;
    }
    out::PrintError("asset_mint: the %s %016llx is not among the assets given\n", kind,
                    static_cast<unsigned long long>(id.Value()));
    return false;
}

}  // namespace

u32 WorstCaseLive(const particles::EmitterEntry& entry)
{
    const particles::SpawnDesc& spawn = entry.desc.spawn;
    if (spawn.rate <= 0.0f && spawn.burst_count == 0)
    {
        return entry.desc.capacity;  // a child: its parent's events decide
    }
    const f64 life = static_cast<f64>(entry.desc.lifetime.max);
    const f64 loops = spawn.looping ? Floor(life / static_cast<f64>(spawn.duration)) + 1.0 : 1.0;
    // A one-shot's rate runs for its duration only.
    const f64 duration = static_cast<f64>(spawn.duration);
    f64 most = static_cast<f64>(spawn.rate) * (!spawn.looping && duration < life ? duration : life) + 1.0;
    if (spawn.rate <= 0.0f)
    {
        most = 0.0;
    }
    for (u32 i = 0; i < spawn.burst_count; ++i)
    {
        most += static_cast<f64>(spawn.bursts[i].count) * (spawn.bursts[i].repeats + 1.0) * loops;
    }
    return most >= static_cast<f64>(entry.desc.capacity) ? entry.desc.capacity : static_cast<u32>(most);
}

u64 CpuParticleBytes(const particles::EmitterDesc& desc)
{
    // Sixteen floats, the spawn index and the flags; a trail adds a step counter and three floats a sample.
    const u64 trail = desc.trail.points > 0 ? 4 + u64{12} * desc.trail.points : 0;
    return u64{desc.capacity} * (16 * 4 + 4 + 1 + trail);
}

u64 GpuParticleBytes(const particles::EmitterDesc& desc)
{
    // Eighteen arrays of one word a slot (particles_render::GpuParticleArray), then the trail's.
    const u64 trail = desc.trail.points > 0 ? 4 + u64{12} * desc.trail.points : 0;
    return u64{desc.capacity} * (18 * 4 + trail);
}

int ParticlesInfo(const Vector<byte>& bytes)
{
    particles::ParticleBlobView view;
    if (OpenParticleBlob(bytes, &view) != particles::Status::Ok)
    {
        return 1;
    }
    out::Print("bytes %u\nemitters %u\npooled curves and gradients %u\n", static_cast<unsigned>(bytes.Size()),
               static_cast<unsigned>(view.EmitterCount()), static_cast<unsigned>(view.PoolCount()));
    u64 most = 0;
    u64 cpu = 0;
    u64 gpu = 0;
    for (u32 i = 0; i < view.EmitterCount(); ++i)
    {
        const particles::EmitterEntry& e = view.Emitter(i);
        out::Print(
            "emitter %s capacity %u rate %.1f lifetime %.2f..%.2f shape %s blend %s bursts %u forces %u collide %s%s\n",
            e.name, static_cast<unsigned>(e.desc.capacity), static_cast<double>(e.desc.spawn.rate),
            static_cast<double>(e.desc.lifetime.min), static_cast<double>(e.desc.lifetime.max),
            ParticleShapeText(e.desc.shape.kind), ParticleBlendText(e.blend),
            static_cast<unsigned>(e.desc.spawn.burst_count), static_cast<unsigned>(e.desc.force_count),
            e.desc.collision.mode == particles::CollisionMode::Off
                ? "off"
                : (e.desc.collision.mode == particles::CollisionMode::Planes ? "planes" : "world"),
            e.desc.spawn.looping ? " looping" : "");
        if (!e.texture.IsNone() || !e.mesh.IsNone())
        {
            out::Print("  texture %016llx mesh %016llx\n", static_cast<unsigned long long>(e.texture.Value()),
                       static_cast<unsigned long long>(e.mesh.Value()));
        }
        most += WorstCaseLive(e);
        cpu += CpuParticleBytes(e.desc);
        gpu += GpuParticleBytes(e.desc);
        out::Print("  at most %u live, %llu bytes on the CPU or %llu on the GPU\n",
                   static_cast<unsigned>(WorstCaseLive(e)), static_cast<unsigned long long>(CpuParticleBytes(e.desc)),
                   static_cast<unsigned long long>(GpuParticleBytes(e.desc)));
    }
    out::Print("total at most %llu live, %llu bytes on the CPU or %llu on the GPU\n",
               static_cast<unsigned long long>(most), static_cast<unsigned long long>(cpu),
               static_cast<unsigned long long>(gpu));
    return 0;
}

int ParticlesVerify(const Vector<byte>& bytes, Span<const Vector<byte>> assets)
{
    particles::ParticleBlobView view;
    if (OpenParticleBlob(bytes, &view) != particles::Status::Ok)
    {
        return 1;
    }
    asset::TypeRegistry types;
    asset::BlobReader reader;
    if (reader.Open(ByteSpan(bytes.Data(), bytes.Size()), types).Failed() || reader.Verify().Failed())
    {
        out::PrintError("asset_mint: the content hash of the blob differs from the one it records\n");
        return 1;
    }
    u32 named = 0;
    bool whole = true;
    for (u32 i = 0; i < view.EmitterCount(); ++i)
    {
        const particles::EmitterEntry& e = view.Emitter(i);
        if (!e.texture.IsNone())
        {
            ++named;
            whole = (assets.Size() == 0 || ParticleAssetOk(e.texture, asset::types::kTexture, "texture", assets)) &&
                    whole;
        }
        if (!e.mesh.IsNone())
        {
            ++named;
            whole = (assets.Size() == 0 || ParticleAssetOk(e.mesh, asset::types::kMesh, "mesh", assets)) && whole;
        }
    }
    if (!whole)
    {
        return 1;
    }
    if (named > 0 && assets.Size() == 0)
    {
        out::Print("%u textures and meshes named, not checked: give their blobs too\n", static_cast<unsigned>(named));
    }
    out::Print("particle blob ok: %u emitters\n", static_cast<unsigned>(view.EmitterCount()));
    return 0;
}

}  // namespace vse::asset_mint
