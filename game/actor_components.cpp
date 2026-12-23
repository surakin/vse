#include "actor_components.h"

#include "storage/field.h"

namespace game
{

bool RegisterActorComponents(vse::storage::ComponentRegistry* registry)
{
    using vse::storage::Field;
    bool ok = registry
                  ->Register<ActorBody>(
                      {.id = kActorBodyId,
                       .name = "game_body",
                       .fields = {Field<&ActorBody::yaw>("yaw"), Field<&ActorBody::health>("health")}})
                  .Ok();
    ok &= registry
              ->Register<EnemyMind>({.id = kEnemyMindId,
                                     .name = "game_mind",
                                     .fields = {Field<&EnemyMind::look>("look"), Field<&EnemyMind::looking>("looking"),
                                                Field<&EnemyMind::aware>("aware"), Field<&EnemyMind::state>("state"),
                                                Field<&EnemyMind::windups>("windups"),
                                                Field<&EnemyMind::attacks>("attacks"), Field<&EnemyMind::aim>("aim")}})
              .Ok();
    return ok;
}

}  // namespace game
