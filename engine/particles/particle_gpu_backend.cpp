#include "particles/particle_gpu_backend.h"

namespace vse::particles
{

const char* SimulatorReasonName(SimulatorReason reason)
{
    switch (reason)
    {
    case SimulatorReason::None: return "gpu";
    case SimulatorReason::Setting: return "the setting asks for the cpu";
    case SimulatorReason::NoBackend: return "no gpu backend";
    case SimulatorReason::NoCompute: return "no compute shaders";
    case SimulatorReason::SurfaceShape: return "mesh surface emission";
    case SimulatorReason::WorldCollision: return "physics world collision";
    case SimulatorReason::TooManySolids: return "too many collision solids";
    case SimulatorReason::AllocationFailed: return "gpu allocation failed";
    case SimulatorReason::CollisionSet: return "a collision set the gpu cannot read";
    case SimulatorReason::Events: return "its events are read on the cpu";
    case SimulatorReason::Linked: return "linked to an emitter that cannot run on the gpu";
    }
    return "?";
}

}  // namespace vse::particles
