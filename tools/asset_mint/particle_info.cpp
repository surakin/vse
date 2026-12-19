#include "particle_info.h"

#include "asset/blob.h"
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

}  // namespace

int ParticlesInfo(const Vector<byte>& bytes)
{
    particles::ParticleBlobView view;
    if (OpenParticleBlob(bytes, &view) != particles::Status::Ok)
    {
        return 1;
    }
    out::Print("bytes %u\nemitters %u\npooled curves and gradients %u\n", static_cast<unsigned>(bytes.Size()),
               static_cast<unsigned>(view.EmitterCount()), static_cast<unsigned>(view.PoolCount()));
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
    }
    return 0;
}

int ParticlesVerify(const Vector<byte>& bytes)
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
    out::Print("particle blob ok: %u emitters\n", static_cast<unsigned>(view.EmitterCount()));
    return 0;
}

}  // namespace vse::asset_mint
