// The compile and link settings of the guide's samples (`docgen samples`): a program that includes a header of every
// module the samples use, so that its link closure is the libraries a sample links (the tool gives the test its flags
// and libraries, `${compile_flags:...}` and
// `${link_args:...}`). It does nothing; it is built, not run.
#include "animation/components.h"
#include "app/application.h"
#include "asset/asset_module.h"
#include "database/database.h"
#include "ecs/archetype.h"
#include "jobs/coroutine.h"
#include "navigation/nav_mesh.h"
#include "net/address.h"
#include "particles/particle_loader.h"
#include "particles/particle_system.h"
#include "particles_physics/physics_collision.h"
#include "particles_render/gpu_world_backend.h"
#include "physics/broad_phase.h"
#include "platform/clipboard.h"
#include "renderer/camera.h"
#include "rhi/adapter.h"
#include "spatial/components.h"
#include "storage/builtin_components.h"
#include "text/font.h"
#include "ui/canvas.h"

int main()
{
    return 0;
}
