# Future project — Unreal Blueprint Import

**Status: a future project, not scheduled (the user, 2026-12-26).** It was Phase 37. It takes the next phase number when it is scheduled, and its plan, `PLAN.md`'s roadmap and
the references to it are updated then. Phase numbers below that name another phase are those phases' own.

Revised against the engine on 2026-12-26.

**Depends on:** the Unreal asset import project (the DLL, package loading, the space conversion, the EULA review). The target, Phase 27's scripting, is built (`docs/guide/scripting.md`, `docs/reference/script-api.md`).
**Goal:** bring gameplay *logic* authored as Unreal Blueprints into the engine as Lua.
**Definition of done:** a simple real Blueprint (a few event nodes, a branch, a non-timeline actor move or rotate) imported from a real Unreal project runs correctly, as readable Lua under Phase 27; every node it could not translate is reported
and marked where it stands.

## Why this is the hardest sub-project in the whole plan

Flag this plainly: **pursued to full fidelity, this phase could rival the
size of the rest of the engine combined.** Blueprints compile to a graph
of nodes (`UEdGraph`) that Unreal's own editor further compiles to
internal bytecode (the Kismet/K2 VM, executed via `UObject::
ProcessEvent`), with an enormous standard node library (flow control,
casts, latent/async nodes, timelines, interfaces, macros). Default to
**breadth-first coverage of the most common node types, explicitly
punting long-tail nodes** with a clear "unsupported node" marker, rather
than chasing 100% coverage before anything ships.

## Strategy

**Transpile the graph to Lua source** (the choice the engine now forces in practice): read `UEdGraph`/`UK2Node_*` objects through the Unreal DLL and write one Lua behavior per Blueprint class, minted like any script, with hot reload and the
debugger. The alternative, interpreting Kismet at run time, would be a second script runtime beside the partitioned, deterministic one, and is dropped. Lua source rather than LuaJIT bytecode, so the result can be read and fixed.

## What a script can and cannot reach today

Reachable: `entity`, `component` (every stored component, and ones the script defines), `transform`, `query`, `event`, `physics`, `character`, `nav`, `audio`, `particles`, `terrain`, `input`, `time`, `random`, `task`, `settings`, `log`, the math
types. Lights, cameras, visibility and the animation player are reached through `component.*`.

**Gaps a real Blueprint will hit early**, each a binding or a design decision before it can be transpiled:

- **UI:** no script binding (UMG widgets have nowhere to go).
- **Animation:** only `animation_player`'s stored fields; no montages, state machines, blend spaces or anim-notify callbacks. Animation Blueprints are out of scope.
- **Materials:** no run-time material parameters.
- **Level and game flow:** no `load level`; game instance and subsystems have no home (scripts share no state).
- **Meshes and sounds:** a script names assets by id; there is no mesh swap on a stored component to rely on without checking.
- **Script components** hold at most 32 fields and 256 bytes, no text and no entity references, and there are 32 of them per catalog. Blueprint variables of those types, and classes with many variables, need either engine work or a report.

## Sub-tracks (to be expanded into day-by-day tasks when started)

1. Blueprint graph export through the asset import project's DLL, and a catalogue of the node types the sample projects use, which sets the order of the rest.
2. Node coverage: start with event nodes (BeginPlay, Tick), flow control
   (branch, sequence), variable get/set, function calls, casts, basic math
   — expand breadth-first from there based on real Blueprints encountered.
3. The transpiler, and the component and event declarations it generates for each Blueprint class.
4. Unsupported-node reporting: a Blueprint that uses an unimplemented node
   should import with a clear, visible marker on the failure point, not
   silently produce wrong behavior.
5. The bindings the sample Blueprints need from the gaps above.

## Explicitly out of scope initially

Animation and widget Blueprints, interfaces whose result is used, macro libraries from other packages, and direct synchronous communication between Blueprints. Delays and timelines are in scope after all: `wait` and `tween` take them.

## Landing notes from Phase 27 (written on Day 477): how Blueprint semantics map to the scripting model

Phase 27's scripts are multithreaded by design (partitions, tick-start reads, command buffers, one-tick events, tasks that see no world; `docs/guide/scripting.md`, `docs/guide/scripting-and-threads.md`). A Blueprint is single-threaded and
synchronous, so the transpiler must keep every node on one of the shapes below, and say "unsupported" for the rest. Nothing here needs a change to Phase 27; the recommended transpilation is the right-hand column.

| Blueprint feature | Maps to | Transpile as |
|---|---|---|
| Event graph, `BeginPlay`, `Tick`, `EndPlay` | behavior callbacks | `on_start`, `on_update(self, dt)`, `on_destroy` of one `behavior('<BlueprintName>', {...})`; one behavior per Blueprint class, one instance per actor |
| Custom event, event dispatcher (bind, call) | named events | `event.on('<Dispatcher>', fn)` in `on_create`; `event.emit` for a call to all bound; one tick of latency |
| Call a custom event on another actor | `event.emit_to(actor, name, payload)` | direct; the call returns nothing (a Blueprint event never does) |
| Function call on `self` or a pure library function | a Lua local function, or a binding (`num.*`, `vec3.*`) | direct |
| Function with outputs on **another** actor, or an interface call whose result is used | **not available** (it would call into another partition synchronously) | request event + reply event one tick later (`event.emit_to(other, 'get_health', {reply_to=self.entity})`), and the nodes after the call move into the reply handler; mark the generated code with a comment |
| Interface message to an actor that may not implement it | `emit_to` | the target's behavior ignores events it does not handle; the result of "does implement" is unsupported (emit and see) |
| Cast to a class / `Is Valid` | component and behavior checks | `component.has(entity, 'name')` and `entity.valid`; a cast fails the same way (the pin is not executed) |
| Get/Set a variable of **another** actor | a component read; a component write | `component.get/set` on a component the importer declares per Blueprint class; the read sees the tick-start value, the write lands at the sync point, so "set then immediately read it on the other actor" is unsupported |
| Variable of `self` | field of `self` | `self.<name>`; persisted state goes in a component so it saves and replays |
| `Delay`, `Retriggerable Delay` | latent waits | `wait(seconds)` in a spawned coroutine; retriggerable = `stop(handle)` then `spawn` |
| Timeline | `tween(from, to, seconds, easing, fn)` | direct for float tracks; curve-asset tracks need a sampled table |
| `Set Timer by Event` / `by Function Name` | `after` / `every` | direct, with the returned handle for clear/pause |
| Async actions (`Async Load Asset`, `MoveComponentTo`) | `wait_event` on an engine event, or a task | per node; the engine's own events are `on_asset_loaded`, physics `on_collision_*`, `on_trigger_*` |
| `For Each Loop`, `While`, `Sequence`, `Branch`, `Switch`, `Do N`, `Gate` | Lua control flow | direct; `While` runs against the instruction budget (an endless Blueprint loop ends with an error, as Unreal's infinite-loop guard does) |
| Spawn Actor, Destroy Actor | `entity.spawn`, `entity.destroy` | direct; the new entity exists after the merge (a placeholder handle works until then) |
| Overlap / Hit events | `on_trigger_enter/exit`, `on_collision_begin/end` | direct |
| Input actions | `on_input` and the input bindings | direct |
| Get All Actors Of Class | `physics.overlap_*`, or a query binding | per use; a query reads the tick-start view |
| Blueprint macros | inlined at import | expand into the caller |
| Blueprint-to-Blueprint **synchronous** state sharing, static/global variables (Game Instance, subsystems) | **not available** (scripts share no Lua state) | keep the state in a component on one owner entity, change it through events sent to the owner; the importer reports each use as a design decision |
| Multithreaded Blueprint (rare) | n/a | all Blueprints run in the model above |

What this means for fidelity: a Blueprint whose logic is "react to events, change own state, send events to others, wait" imports exactly; one that reads another actor's result in the middle of a node chain needs the reply-event rewrite
(the importer can generate it for the common shape "call, then use the result in the next nodes"). Order between actors within one tick is not observable by design, so Blueprints that depend on actor tick order are reported, not guessed.

## Notes / open questions

- Inherits the EULA review blocker. An export-to-glTF route for assets would not carry Blueprints, so this project needs the DLL or another way to read graphs.
- The table above was written from the Day 477 state; verify each row against `docs/reference/script-api.md` when the days are written.
- The likeliest project in the plan to need splitting once started.
