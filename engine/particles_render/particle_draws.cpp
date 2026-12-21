#include "particles_render/particle_draws.h"

#include "log/assert.h"

namespace vse::particles_render
{

void CollectParticleDraws(const particles::ParticleWorld& world, GpuWorldBackend* backend,
                          Span<const particles::ParticleInstance> visible, ParticleAssetResolver resolve, void* user,
                          Vector<ParticleDraw>* out)
{
    ENGINE_ASSERT(out != nullptr, "CollectParticleDraws: null out");
    for (usize i = 0; i < visible.Size(); ++i)
    {
        const particles::ParticleInstance& instance = visible[i];
        const particles::EmitterDesc* desc = world.Description(instance.handle);
        if (desc == nullptr || world.Count(instance.handle) == 0)
        {
            continue;
        }
        ParticleDraw draw;
        draw.desc = desc;
        draw.blend = instance.entry->blend;
        draw.look = instance.entry->look;
        if (desc->space == particles::SimulationSpace::Local)
        {
            draw.origin = world.Position(instance.handle);
        }
        if (resolve != nullptr)
        {
            resolve(user, *instance.entry, &draw.texture, &draw.mesh);
        }
        if (world.Simulator(instance.handle) == particles::SimulatorKind::Gpu)
        {
            const u32 slot = instance.handle.index;
            if (backend == nullptr || backend->Buffer(slot) == nullptr || backend->Drawn(slot).window_count == 0)
            {
                continue;
            }
            draw.gpu = backend->Buffer(slot);
            draw.record = backend->Drawn(slot);
            draw.ring_state = backend->RingState(slot);
        }
        else
        {
            draw.cpu = &world.State(instance.handle)->buffer;
        }
        out->Push(Move(draw));
    }
}

}  // namespace vse::particles_render
