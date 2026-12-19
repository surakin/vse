#include "particles/particle_loader.h"

namespace vse::particles
{

namespace
{

asset::Status LoadParticles(const asset::LoadContext& context, ParticleBlobView* out, void*)
{
    switch (out->Open(context.Buffer(), context.Types()))
    {
    case Status::Ok: return asset::Status::Success();
    case Status::Unsupported:
        return asset::Status::Make(asset::ErrorCode::UnsupportedVersion,
                                   "the particle blob is of another version or uses a feature this build lacks");
    default: return asset::Status::Make(asset::ErrorCode::Corrupt, "the particle blob failed its checks");
    }
}

}  // namespace

void RegisterParticleLoader(asset::ResourceManager* manager)
{
    manager->RegisterLoader<ParticleBlobView>(&LoadParticles);
}

}  // namespace vse::particles
