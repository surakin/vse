#include "demo_world.h"

#include "asset/blob.h"
#include "asset/cpu_loaders.h"
#include "cstr/format.h"
#include "ecs/transform.h"
#include "io/file.h"
#include "io/path.h"
#include "lang/scalar.h"
#include "physics/height_field.h"

namespace particles_demo
{

using namespace vse;
using namespace vse::particles;

namespace
{

constexpr u32 kMoundSamples = 61;

ecs::WorldTransform PdPlaced(const Vec3& at, ecs::LocalTransform* local)
{
    local->position = Vec3d(at.x, at.y, at.z);
    ecs::WorldTransform placed;
    placed.matrix = local->ToMatrix();
    placed.position = local->position;
    return placed;
}

}  // namespace

Vec3 MoundCentre()
{
    return Vec3(6.0f, 0.0f, -1.0f);
}

bool DemoWorld::Fail(const char* what)
{
    error_ = what;
    return false;
}

bool DemoWorld::LoadEffect(const char* name, u64* id)
{
    Array<char, 1024> text;
    FormatTo(text.Data(), text.Size(), "%s/%s.particles", PARTICLES_DEMO_ASSETS, name);
    io::Path path;
    io::FilePtr file;
    Vector<u8> bytes;
    if (!io::Path::Parse(StringView(text.Data()), io::NativePathStyle(), &path) ||
        io::File::Open(path, io::OpenMode::Read, io::kOpenNone, &file).Failed() ||
        !io::ReadAll(*file, &bytes, 1 << 20).Ok())
    {
        return Fail("a minted effect could not be read (build the target again)");
    }
    const ByteSpan span(reinterpret_cast<const byte*>(bytes.Data()), bytes.Size());
    asset::BlobReader reader;
    if (reader.Open(span, types_).Failed() || !backend_->Add(reader.Id(), span).Ok())
    {
        return Fail("a minted effect was refused");
    }
    *id = reader.Id().Value();
    return true;
}

ecs::Entity DemoWorld::Place(u64 asset, const Vec3& at)
{
    ParticleEmitter emitter;
    emitter.asset = asset;
    emitter.offscreen = ParticleOffscreen::Keep;
    emitter.lod_near = 1000.0f;
    emitter.lod_far = 2000.0f;
    ecs::LocalTransform local;
    const ecs::WorldTransform placed = PdPlaced(at, &local);
    return entities_.Create(local, placed, emitter);
}

void DemoWorld::MoveTo(ecs::Entity entity, const Vec3& at)
{
    ecs::LocalTransform local;
    const ecs::WorldTransform placed = PdPlaced(at, &local);
    *entities_.Get<ecs::LocalTransform>(entity) = local;
    *entities_.Get<ecs::WorldTransform>(entity) = placed;
}

bool DemoWorld::Build(const WorldOptions& options, jobs::Scheduler* scheduler, ParticleGpuBackend* gpu)
{
    impact_ = options.impact;
    backend_ = MakeUnique<asset::HostMemoryBackend>(types_, u64{16} << 20);
    asset::ManagerConfig manager_config;
    manager_config.buffer_pool_bytes = u64{16} << 20;
    manager_ = MakeUnique<asset::ResourceManager>(types_, manager_config);
    asset::RegisterCpuLoaders(manager_.Get());
    RegisterParticleLoader(manager_.Get());
    if (!manager_->Mount(StringView("/"), backend_.Get(), 0).Ok())
    {
        return Fail("the effects could not be mounted");
    }
    u64 campfire = 0;
    u64 sparks = 0;
    u64 rain = 0;
    u64 mound = 0;
    u64 orb = 0;
    if (!LoadEffect("campfire", &campfire) || !LoadEffect("impact", &sparks) || !LoadEffect("rain", &rain) ||
        !LoadEffect("mound_rain", &mound) || !LoadEffect("orb", &orb))
    {
        return false;
    }

    // The floor, for both simulators, and the mound as a physics height field: the upper half of an ellipsoid, which
    // the drawn scene shows as a squashed sphere.
    if (planes_.AddPlane(Vec3(0.0f, 1.0f, 0.0f), 0.0f) != Status::Ok)
    {
        return Fail("the floor could not be added");
    }
    Vector<u16> samples;
    const f32 cell = 2.0f * kMoundRadius / static_cast<f32>(kMoundSamples - 1);
    for (u32 z = 0; z < kMoundSamples; ++z)
    {
        for (u32 x = 0; x < kMoundSamples; ++x)
        {
            const f32 px = static_cast<f32>(x) * cell - kMoundRadius;
            const f32 pz = static_cast<f32>(z) * cell - kMoundRadius;
            const f32 inside = 1.0f - (px * px + pz * pz) / (kMoundRadius * kMoundRadius);
            const f32 height = inside > 0.0f ? kMoundHeight * Sqrt(inside) : 0.0f;
            samples.Push(static_cast<u16>(height / kMoundHeight * 65535.0f + 0.5f));
        }
    }
    physics::Validation valid = physics::Validation::Ok;
    physics::HeightFieldConstPtr field = physics::HeightField::CreateFromSamples(
        Span<const u16>(samples.Data(), samples.Size()), kMoundSamples, kMoundSamples, 0.0f, kMoundHeight, cell,
        &valid);
    if (!field)
    {
        return Fail("the mound's height field was refused");
    }
    physics::BodyDesc body;
    body.settings.type = physics::BodyType::Static;
    body.position = MoundCentre() + Vec3(0.0f, kMoundHeight * 0.5f, 0.0f);  // the collider is centred on its body
    const physics::BodyId id = physics_.CreateBody(body);
    physics::Collider collider;
    collider.shape = physics::Shape::MakeHeightField(physics_.HeightFields().Add(field), field->Extent());
    if (physics_.AddCollider(id, collider) != physics::BodyStatus::Ok)
    {
        return Fail("the mound could not be added");
    }
    collision_ = MakeUnique<particles_physics::PhysicsCollision>(&physics_);

    config_.simulation = options.simulation;
    particles_ = MakeUnique<ParticleWorld>(config_, scheduler);
    particles_->KeepHistory();  // a switch of simulator replays
    if (gpu != nullptr)
    {
        particles_->SetGpuBackend(gpu);
    }
    particles_->SetCollision(&planes_, collision_.Get());
    system_ = MakeUnique<ParticleSystem>(particles_.Get(), manager_.Get());

    Place(campfire, Vec3(0.0f, 0.05f, 0.0f));
    Place(rain, Vec3(-1.0f, 7.0f, 0.0f));
    Place(mound, MoundCentre() + Vec3(0.0f, 6.0f, 0.0f));
    Place(orb, Vec3(0.0f, 0.0f, 0.0f));
    if (impact_)
    {
        sparks_ = Place(sparks, ball_);
        entities_.Add<ParticleControl>(sparks_, ParticleControl());
    }
    return true;
}

void DemoWorld::SetSimulation(SimulationChoice choice)
{
    config_.simulation = choice;
    particles_->ApplyConfig(config_);
}

void DemoWorld::Step()
{
    if (impact_)
    {
        ball_speed_ -= 9.81f * kStepSeconds;
        ball_.y += ball_speed_ * kStepSeconds;
        if (ball_.y <= kBallRadius && ball_speed_ < 0.0f)
        {
            ball_.y = kBallRadius;
            ball_speed_ = 7.0f;  // thrown up again: it never comes to rest
            ++impacts_;
            MoveTo(sparks_, Vec3(ball_.x, 0.05f, ball_.z));
            *entities_.Get<ParticleControl>(sparks_) = {ParticleCommand::Burst, 120};
        }
    }
    system_->Update(entities_, kStepSeconds);
}

}  // namespace particles_demo
