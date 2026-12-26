# Visual scripting: design

A future project (`plans/future/visual-scripting.md`), after the editor.

Status: **approved by the user, 2026-12-26**, as a design to pick up later. Every point was put to the user and decided ("Decided", 1 to 20). **Its three spikes were done on Linux the same day and none failed** (`2026-12-26-visual-scripting-spikes.md`); what they change is in "After the spikes" below. The day files are written (`plans/future/visual-scripting/`, 46 days). One question is left open. Facts about the engine were checked against the code and the guides on 2026-12-26 and are to be checked again when the project is scheduled.

## Intent

Gameplay logic drawn as graphs of nodes in the editor, for people who do not write Lua or C++. A graph is not run by a machine of its own: it is translated to Lua or to C++, and runs as any script does, on every core.

## Decided (the user, 2026-12-26)

1. **A visual scripting language is a future project after the editor.**
2. **It keeps every constraint of the scripting model** (`PLAN.md` assumption #31, `docs/guide/scripting.md`), so graphs run on the job scheduler and are not limited to one thread.
3. **No new virtual machine. A graph is transpiled to Lua and to C++.**
4. **A graph asset is one behavior.** Shared code goes in function libraries.
5. **Lua to work in, C++ to ship, chosen per build configuration** and, where a project wants it, per graph. **One world may mix Lua and C++ behaviors.**
6. **The C++ target has no budgets, no sandbox, no Lua hot reload and no script debugger**, and that is accepted: compiled graphs are trusted code, and an endless loop holds its tick.
7. **The two targets agree to the bit**: equal world hashes after every tick, at any thread count.
8. **A graph is a text source (`.graph.src`), with node positions and comments in the same file.**
9. **The node canvas is a general widget of the UI module**, with nothing of scripting in it, so later graph editors (materials, animation state machines) can use it. Their languages are still not this project.
10. **A wire joins equal types; a conversion is always a node, and the editor inserts it** when a wire is drawn between two convertible types. It is stored and shown like any node.
11. **The palette offers a request-and-reply pair of nodes** (an event out, the answer one tick later).
12. **A binding may describe its `Value` parameters** (field names, types, defaults) so they show as pins; the description is optional.
13. **A project declares its events**, with their payload fields; an unknown event name fails the check.
14. **The compiler is a library, `engine/script_graph`**, that no runtime module depends on.
15. **The C++ target is native behaviors inside the script runtime.**
16. **Generated C++ is build output, never checked in.**
17. **The Lua target keeps a line map** (Lua line to node id) beside the minted script.
18. **The graph editor shows the generated Lua and C++**, read-only.
19. **Values on the wires while stopped are in the first version** of the debugging.
20. **The checkpoints are in the order of this design**: the compiler and both targets first, the graph editor and debugging after.

## Goals

- A graph language whose every construct has one meaning in the scripting model: partitions, tick-start reads, recorded writes, one-tick events, latent waits, pure tasks.
- One front end (read, check, lower) and two back ends: readable Lua, and C++ in the engine's conventions.
- **The same graph gives the same world on both targets**: equal state hashes after every tick, at any thread count.
- The node set comes from what the engine already declares (the binding registry, the component catalogue), not from a second hand-kept list.
- A graph editor applet in the editor, with errors and breakpoints shown on the nodes.

## Not goals

- A bytecode, an interpreter of graphs, or a third script runtime.
- Anything the scripting model forbids: a synchronous call into another entity's script, shared mutable state between scripts, a node that blocks a thread, script-visible threads or locks.
- Graphs for materials, animation state machines, particles or UI layout. The node canvas widget is built to serve them later (decided, 9); their languages are not this project.
- Turning hand-written Lua or C++ back into a graph.

## What exists today (checked 2026-12-26)

- **Scripts are behaviors in partitions.** A behavior is a table of callbacks (`on_create`, `on_enable`, `on_start`, `on_fixed_update`, `on_update`, `on_disable`, `on_destroy`) attached by `ScriptComponent{behavior, params, enabled}`; an entity's instance lives in the state of `PartitionOf(stable_id, P)`; partitions run as jobs; reads see the tick start plus the entity's own writes; writes are commands merged in `(partition, entity id, sequence)` order; events are delivered one tick later; waits are coroutines on the simulation clock; tasks are pure and see no world.
- **The binding registry describes every script function** (`engine/script/bindings.h`, `BindingInfo`): stable id, namespace and name, signature text, parameter names, description, arity and thread rule (`Pure`, `WorldRead`, `WorldWrite`, `MainThreadOnly`). `docs/reference/script-api.md` is generated from it (172 functions today). Many bindings take or return a `Value` (an options table, a component as a table), which the signature does not describe further.
- **`random.*` is marked `pure` but draws from the entity's stream**, so the order of two draws changes the result. `time.*` and `log.*` are `pure` as well.
- **A script world has one backend** (`ScriptWorldConfig::backend`, the setting `script.backend`), and the behavior host (instances, handlers, `spawn`, `after`, `every`, `tween`, `persist`) is Lua source loaded into each state (`engine/script/behavior_host.cpp`). There is no native (C++) behavior: C++ reaches the model only as bindings, as native subscribers of the event bus, and as ECS systems outside it.
- **Tasks cannot be started from native code**, and a task function is source text (`docs/guide/scripting.md`, "Script tasks", "Not built").
- **Minting, hot reload and debugging exist for Lua**: `asset_mint mint-script` makes a `SCRP` asset; `ScriptReloader` replaces scripts between ticks and keeps instances; `ScriptDebugger` has breakpoints by script and line, stepping, stack and locals, through a `DebugTransport` (`InProcessDebugTransport` for a UI).
- **Budgets and the sandbox are the backend's**: instruction, time and memory limits, a whitelist environment. Compiled C++ has none of them.
- **Our targets compile with `-ffp-contract=off -fno-fast-math`** (`tools/vsebuild/rules/commands.cpp`). A Lua number is a double; an integer outside ±2^53 does not cross the boundary.
- **Script components are small**: at most 32 fields and 256 bytes, no text and no entity references, 32 per catalogue (from `plans/future/unreal-blueprint-import.md`; not re-checked in the code).
- **The editor project plans what this needs**: applets, documents with commands and undo, sources edited without losing what was written by hand (its Day 42), a text editor, the project file, and a game library that is built, loaded and reloaded with a project registry (its Days 15 to 27). None of it is built.

## Approaches

| Approach | For | Against |
|---|---|---|
| **Transpile to Lua and to C++ (chosen, the user)** | no new runtime; Lua gives hot reload, the debugger and budgets; C++ gives speed | two back ends that must agree to the bit; C++ needs engine work (below) |
| A virtual machine for graphs | one meaning by construction | a second runtime beside the partitioned one, with its own debugger, budgets and saving; refused by the user |
| Lua only | nothing new in the runtime | the user asked for C++ |

## Parts

### The language

A **graph asset is one behavior** (decided, 4). It holds:

- **Event nodes**, the entry points: the lifecycle callbacks, a named event (`event.on`), the engine's events (collisions, triggers, input, asset loaded). Each starts one chain of execution.
- **Execution nodes**, joined by execution wires: calls of `WorldWrite` bindings, variable sets, flow control (branch, sequence, switch, for, for-each over an array, while), latent nodes, and calls of the graph's own functions.
- **Data nodes**, joined by typed data wires, with no execution pins: constants, variable gets, operators, and calls of `Pure` and `WorldRead` bindings.
- **Variables**: typed fields of the instance (`self`), each optionally saved (`persist`) and optionally exposed as a parameter (`ScriptComponent::params`), so a level can set it per entity.
- **Functions**: sub-graphs with inputs and outputs, local to the graph. A function that contains a latent node may only be called from an execution chain. **Function libraries** are graph assets of functions only, shared by other graphs (a `require` in Lua, a header in C++).
- **Task functions**: functions built from `Pure` nodes only, which a graph can hand to `task.run`, `task.map` or `task.parallel_for` and wait for. This is the graph author's way to use every core for one computation.

**Types** are the kinds of `script::Value`: boolean, integer, float, text, `vec2`, `vec3`, `vec4`, rotation, entity, bytes, array, map, and nil for "nothing". A wire joins equal types; a conversion is a node, never silent, which the editor inserts when a wire is drawn between two convertible types (decided, 10). A graph written as text names it like any node.

**What the model forbids has no node.** There is no "call a function on another entity" and no "set a variable of another graph". The palette offers what does exist: `emit`, `emit_to`, a component read (the tick-start value) and a component write (applied at the sync point). The request-and-reply pattern (an event out, the answer one tick later) is offered as a pair of nodes that expands to those (decided, 11). The checker's messages say which rule a refused graph breaks, in the words of `docs/guide/scripting-and-threads.md`.

**Order of evaluation is part of the language**, because `random.*` and reads after one's own writes depend on it: an execution node evaluates its data inputs in pin order, depth first, each data node once per execution node that needs it; then it runs; then the chain continues. Both back ends emit exactly that order.

**Latent nodes** (`wait`, `wait_frames`, `wait_event`, `wait_task`, `after`, `every`, `tween`) suspend the chain and continue in a later tick. A chain with a latent node is a coroutine in both targets.

### Where the nodes come from

- **Every binding is a node**, generated from `BindingInfo`: the name, the pins from the signature and the parameter names, the description as the tooltip, the thread rule as the node's kind (`Pure` and `WorldRead`: data node; `WorldWrite`: execution node; `MainThreadOnly`: not offered in a behavior graph). A node stores the binding's stable id and name, so a renamed or removed binding is found when the graph is checked.
- **`Value` parameters need more than the signature gives.** A binding such as `audio.play(clip, options)` would be one opaque pin. Decided (12): optional pin descriptions beside the registration (field names, types, defaults), used by the palette and ignored by the runtime; without one the pin takes a "make map" node.
- **Every component is a get node and a set node**, one pin per field, from the component catalogue (engine, game and script-defined components).
- **Events are declared**, with their payload fields, in the project (decided, 13), so that an emit node and a handler node have typed pins and a misspelt name is an error when the graph is checked, not a silent event nobody hears.
- A project's own bindings (its game library) appear the same way, through the registry.

### The source format

A graph is a text source, `.graph.src`, minted like every asset (decided, 8: text, as `.level.src`): nodes with stable ids, their properties and their wires, written in a fixed order so that the same graph gives the same bytes and two people's changes merge. Node positions and comments are in the same file (decided, 8). The editor opens it as a document under the editor's rule for sources, so the text editor and the graph editor of one file cannot disagree.

### The compiler

A library, `engine/script_graph` (decided, 14), that programs opt in to (the minter, the editor), in the manner of `asset_import`: **no runtime module depends on it**, and a shipped game contains Lua assets or compiled C++, never graphs. Graph sources are untrusted input: limits on size, depth and counts, failure by value.

1. **Read** the source into the graph model.
2. **Check**: types, unconnected required pins, cycles in data wires, latent nodes where they are not allowed, task functions that are not pure, unknown bindings, components and events. Every message names a node id.
3. **Lower** to a small structured form: per event, a tree of statements (call, set, branch, loop, wait point) over expressions in the fixed evaluation order. Both back ends start here; neither reads the graph.
4. **Emit** Lua or C++.

The output is deterministic: the same graph, registry description and tool version give the same bytes (the rule for every minter).

### The Lua target

One Lua behavior per graph, written to be read: variables as fields of `self`, functions as local functions, latent nodes as the existing `wait` family, task functions as source text passed to `task.*`. A comment names the node each statement came from, and a **line map** (Lua line to node id) is kept beside the minted script (decided, 17). The Lua is then minted by the existing `mint-script` path into a `SCRP` asset.

Nothing changes in the runtime: partitions, budgets, the sandbox, saving, replay, hot reload and the debugger apply as they are. Editing a graph in the editor reloads it through `ScriptReloader`, with the instances kept.

### The C++ target

**The runtime has no place for it today** (above): this is the project's main engine work.

| Approach | For | Against |
|---|---|---|
| **Native behaviors inside the script runtime (chosen, the user: decision 15; decision 5 needs Lua and C++ in one world, which only this row gives)** | the same partitions, order, command buffers, events and waits as Lua; Lua and C++ behaviors in one world | new code in `engine/script`; the behavior host's logic exists a second time, in C++ |
| A "native" language backend behind `Backend` | no change to the runtime's shape | a world has one backend, so no Lua beside it; every call still converts to `Value` and back |
| Generated ECS systems | fastest; uses the schedule | outside the script model: different order, no tick-start view, no merge; cannot equal the Lua target |

The shape (its details are for the spike and the day files):

- **`script::NativeBehavior`**: a behavior registered by name with C++ callbacks, which `ScriptComponent::behavior` names like any other. A partition's job runs its instances, Lua and native, in the one entity-id order, with the same `PartitionContext`, overlay, command buffer, event outbox, random stream and wait list. Which target a behavior was built for is then not observable in the world.
- **The instance** is a generated struct (the graph's variables), owned by the partition. Saved fields go through the same `script_persist` record as a Lua instance's, so a save made on one target loads on the other.
- **Latent nodes are C++20 coroutines** (`jobs/coroutine.h`): a chain with a wait is a coroutine function, and its handle sits in the partition's wait list, resumed in the same `(wake time, entity id, creation order)` as a Lua coroutine.
- **Calls go to the bindings' C++ functions.** Directly, where the function is declared in a header the generated code can include; whether that holds for the bindings today is not checked. Otherwise through the registry's invoke with `Value` arguments, which is uniform and slower. The spike decides.
- **Task functions** need tasks startable from native code, with a C++ function instead of source text: engine work in `script::TaskPool`.
- **The generated code follows the engine's rules**: the wrapped types, no `std`, no exceptions, warnings as errors, both unity modes. It is formatted by the generator and is build output, never checked in (decided, 16).
- **Building it**: the generator writes sources into the project's build, and `vsebuild` compiles them into the game library or the game program. This rests on the editor project's "one project, library and program".

**What the C++ target does not have**, accepted (decided, 6): the sandbox and the instruction, time and memory budgets (compiled code is trusted; an endless loop in a graph holds its tick), Lua's hot reload (a change is a build and a reload of the game library), and the script debugger. So Lua is the target to work in and C++ the target to ship with, chosen per build configuration and, where a project wants it, per graph.

### The two targets agree

The requirement is equal world hashes (decided, 7). What can break it, and the answer proposed:

| Threat | Answer |
|---|---|
| Numbers: Lua has doubles only | a graph float is `f64` in C++; a graph integer is whole and within ±2^53 in both, with overflow, division and modulo defined by the language and emitted to match |
| Math functions (`sin`, `pow`, ...) computed differently by LuaJIT's interpreter, its JIT and the C++ compiler | every math node is a binding (`num.*`, `vec3.*`) that both targets call, never `math.*` in Lua nor a folded constant in C++; to be proven by the spike |
| Floating-point contraction and reordering | our flags already forbid them; the generator emits one operation per node and no re-association |
| Number to text, text operations | through bindings only |
| Iteration order | graph maps are `Value` maps (insertion order); the Lua back end never emits `pairs` |
| Order of evaluation, `random.*` draws | fixed by the language (above) |
| The order of instances, events and resumed waits | one order in the runtime for both kinds of behavior |

**The proof is a test suite, not an argument**: for every node kind a small graph runs on both targets and the hashes are compared; reference graphs run at 1 to 16 threads on both; a generator of random valid graphs runs them on both. A node whose targets cannot be made to agree is not added.

### The editor

- **A node canvas widget** in the UI module (new, general: decided, 9): pan and zoom, nodes with pins, wires, selection, a searchable palette, comments. The UI module has had few users, so time is set aside for it, as in the editor's plan.
- **The graph editor applet**: opens a `.graph.src` document; every change is a command with undo; the checker runs as the graph changes and marks nodes; a read-only view of the generated Lua and C++ (decided, 18).
- **Errors at run time** name a Lua line; the line map turns it into a node, which the editor selects.
- **Debugging** uses the existing debugger on the Lua target: a breakpoint on a node is a breakpoint on its line, a stop highlights the node, locals show as the graph's variables. **Values are shown on the wires while stopped, in the first version** (decided, 19): the Lua back end then keeps the result of every data node in a named local that the line map names, at least in a development build. Lua limits the locals of one function (200 in the reference implementation; to be checked for the pinned LuaJIT in the agreement spike), so a large event chain has to be split into functions by the generator.

### Unreal Blueprint import

`plans/future/unreal-blueprint-import.md` transpiles Blueprints to Lua. With this project it could write graphs instead, which a designer can then edit, and its mapping table (Blueprint feature to script shape) reads almost as this language's node list. Which one it targets is left open (the user, 2026-12-26: decide later); this design does not depend on the answer.

## Checkpoints (decided, 20)

| # | Checkpoint | What can be done at its end |
|---|---|---|
| 1 | Language and checker | write a graph as text; get its errors from the command line |
| 2 | Lua target | mint a graph, run it in a world, reload it; equal hashes at 1 to 16 threads |
| 3 | Native behaviors | write a C++ behavior by hand that runs in the partitions beside Lua ones |
| 4 | C++ target | build a graph as C++; the agreement suite passes |
| 5 | Graph editor | draw and edit graphs in the editor |
| 6 | Debugging | breakpoints and errors on nodes |
| 7 | Closing | Windows and macOS, documentation and tutorials, reviews |

Checkpoints 1 to 4 need no editor and could be done before it; 5 and 6 need the editor's shell, documents, text editor and game library.

## Spikes before the day files

1. **Agreement.** A dozen graphs by hand as Lua and as C++ (arithmetic, math bindings, random draws, text, waits): are the hashes equal under the interpreter, the JIT and both compilers? Decides the number rules.
2. **Native behaviors.** One C++ behavior with a coroutine wait, in a partition beside Lua instances: the order, the cost per call against Lua's, and whether bindings can be called directly.
3. **The node canvas** on the UI module: a few hundred nodes and wires, pan and zoom, at frame rate.

If 1 or 2 fails, this design comes back to the user.

## After the spikes (2026-12-26, Linux; `2026-12-26-visual-scripting-spikes.md`)

None failed. A C++ behavior ran in the partitions beside Lua ones with equal world hashes at 1 to 16 threads, alone and mixed; arithmetic and the libm functions agree to the bit between LuaJIT (interpreter and JIT), Clang and GCC; a node canvas drawn by one widget costs under half a millisecond a frame for a usual view. What the results change above:

1. **Numbers** ("The two targets agree"): `+ - * /` are operators in both targets; Lua's `^` is never emitted (its interpreter and its JIT disagree on `x ^ 2`); modulo, powers, every math function and number-to-text are bindings, most of which do not exist yet in `num.*`.
2. **Waits** ("The C++ target"): the runtime must seed the random stream of a resumed wait from its own count, not from the backend's coroutine id; otherwise the targets differ after any wait followed by a random draw.
3. **Calls** ("The C++ target"): the binding functions are in anonymous namespaces today, so they are declared for generated code or called through the registry, which costs little more.
4. **The canvas** ("The editor"): `ui::Canvas` has no transform, so the canvas widget draws its nodes itself and editing a value on a node is a popup.
5. **Large graphs** need levels of detail when zoomed out.

## Risks

1. **The two targets drift apart.** One difference found late undermines the promise; the agreement suite is the defence and has to grow with every node.
2. **Native behaviors duplicate the Lua host.** Two implementations of instances, handlers and waits must stay in step; the existing script tests should run against both kinds.
3. **The node set is only as good as the bindings' descriptions.** `Value` parameters without pin descriptions make poor nodes.
4. **The model surprises people who know Blueprints**: no synchronous calls, one tick of latency. The editor has to explain it where the user meets it.
5. **It rests on the editor**, which is itself not built.

## Open questions

1. Should the Blueprint importer write graphs instead of Lua? (The user, 2026-12-26: decide later, when one of the two projects is scheduled.)

The other six questions of the first draft were answered on 2026-12-26 and are decisions 4 to 9; the points first marked as the writer's own calls were gone through the same day and are decisions 10 to 20.

## Left to the builder

The source format's syntax, the lowered form, the generated code's layout, the pin-description interface, the widget's look.
