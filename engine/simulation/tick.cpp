#include "simulation/tick.h"

namespace vse::sim
{

void Tick(TickStages& stages, const TickTime& time)
{
    stages.Start(time);
    stages.Animate(time);
    stages.Navigate(time);
    stages.Scripts(time);
    stages.PhysicsFollow(time);
    stages.Schedule(time);
    stages.Particles(time);
    stages.AfterSchedule(time);
    stages.PhysicsSettle(time);
    stages.PhysicsEvents(time);
    stages.Audio(time);
    stages.End(time);
}

}  // namespace vse::sim
