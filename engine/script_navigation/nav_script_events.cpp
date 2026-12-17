#include "script/value.h"
#include "script_navigation/nav_script.h"

namespace vse::script_navigation
{

NavEventReport EmitNavEvents(const nav::NavSystem& system, script::ScriptRuntime* runtime)
{
    NavEventReport report;
    script::EventBus& bus = runtime->Events();
    const Span<const nav::NavEvent> events = system.Events();
    for (usize i = 0; i < events.Size(); ++i)
    {
        const nav::NavEvent& event = events[i];
        const char* text = event.kind == nav::NavEventKind::Arrived
                               ? kEventNavArrived
                               : (event.kind == nav::NavEventKind::Blocked ? kEventNavBlocked : kEventNavPathFailed);
        const StringView name(text);
        const u64 key = event.entity.ToU64();
        if (!runtime->HasHandler(key, name))
        {
            ++report.unhandled;
            continue;
        }
        if (bus.Emit(name, script::Value::MakeMap(), key))
        {
            ++report.emitted;
        }
    }
    return report;
}

}  // namespace vse::script_navigation
