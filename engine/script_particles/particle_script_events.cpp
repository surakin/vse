#include "containers/vector.h"
#include "script/value.h"
#include "script_particles/particle_script.h"

namespace vse::script_particles
{

ParticleEventReport EmitParticleEvents(const particles::ParticleSystem& system, const particles::ParticleWorld& world,
                                       script::ScriptRuntime* runtime, u32 per_partition)
{
    ParticleEventReport report;
    script::EventBus& bus = runtime->Events();
    const u32 partitions = runtime->Scripts().PartitionCount();
    Vector<u32> sent;
    sent.Resize(partitions);
    for (const particles::ParticleEvent& event : world.Events())
    {
        const char* text = nullptr;
        switch (event.event.kind)
        {
        case particles::ParticleEventKind::Collision: text = kEventParticleCollision; break;
        case particles::ParticleEventKind::Death: text = kEventParticleDeath; break;
        case particles::ParticleEventKind::Finished: text = kEventParticleFinished; break;
        case particles::ParticleEventKind::Birth: break;
        }
        const ecs::Entity entity = system.EntityOf(event.emitter);
        if (text == nullptr || !entity.IsValid())
        {
            continue;
        }
        const u64 key = entity.ToU64();
        const StringView name(text);
        if (!runtime->HasHandler(key, name))
        {
            ++report.unhandled;
            continue;
        }
        const u32 partition = script::PartitionOf(key, partitions);
        if (sent[partition] >= per_partition)
        {
            ++report.throttled;
            continue;
        }
        const Vec3 origin = system.OriginOf(event.emitter);
        script::Value payload = script::Value::MakeMap();
        payload.Set("position", script::Value::FromVec3(event.event.position + origin));
        payload.Set("velocity", script::Value::FromVec3(event.event.velocity));
        payload.Set("index", script::Value::FromInt(static_cast<i64>(event.event.spawn_index)));
        if (bus.Emit(name, Move(payload), key))
        {
            ++sent[partition];
            ++report.emitted;
        }
    }
    return report;
}

}  // namespace vse::script_particles
