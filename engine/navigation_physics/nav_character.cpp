#include "navigation_physics/nav_character.h"

#include "algorithm.h"
#include "ecs/query.h"
#include "ecs/transform.h"

namespace vse::nav_physics
{

u32 DriveCharacters(ecs::World& world, physics::CharacterSet* characters, const physics::PhysicsWorld& physics)
{
    Vector<ecs::Entity> list;
    world.Query<ecs::Read<nav::NavAgent>, ecs::Read<nav::NavAgentState>>().ForEach(
        [&](ecs::Entity e, const nav::NavAgent& agent, const nav::NavAgentState&)
        {
            if (agent.drive == nav::NavDrive::Controller)
            {
                list.Push(e);
            }
        });
    Sort(Span<ecs::Entity>(list.Data(), list.Size()), [](const ecs::Entity& a, const ecs::Entity& b)
         { return a.index != b.index ? a.index < b.index : a.generation < b.generation; });
    u32 handled = 0;
    for (u32 i = 0; i < list.Size(); ++i)
    {
        const ecs::Entity e = list[i];
        const physics::CharacterController* controller = characters->Find(e);
        if (controller == nullptr)
        {
            continue;
        }
        characters->SetMove(e, world.Get<nav::NavAgentState>(e)->desired_velocity);
        const physics::Body* body = physics.Find(controller->BodyHandle());
        ecs::LocalTransform* lt = world.Get<ecs::LocalTransform>(e);
        if (body != nullptr && lt != nullptr)
        {
            lt->position = Vec3d(body->position.x, body->position.y - 0.5 * controller->Config().height,
                                 body->position.z);
        }
        ++handled;
    }
    return handled;
}

}  // namespace vse::nav_physics
