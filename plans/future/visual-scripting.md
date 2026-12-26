# Future project — Visual Scripting

**Status: a future project, not scheduled (the user, 2026-12-26).** It comes after the editor (`plans/future/editor.md`). The design is approved, its spikes are done on Linux and **its day files are written** (46 days, numbered 1 to 46 within the project). It takes the next phase number and the next free day numbers when it is scheduled, and `PLAN.md`'s roadmap and the references to it are updated then.

**Design:** `docs/superpowers/specs/2026-12-26-visual-scripting-design.md` (**approved, the user, 2026-12-26**; decisions 1 to 20 there; its spikes are done, `2026-12-26-visual-scripting-spikes.md`).

**Depends on:** Phase 27 (scripting), and the editor project (applets, documents and undo, sources edited without loss, the text editor, the project file, the game library). The language, the Lua target and the C++ target need no editor; the graph editor does.
**Goal:** gameplay logic drawn as graphs in the editor, translated to Lua and to C++, running under the scripting model on every core.
**Definition of done:** a graph drawn in the editor runs as a behavior in a scripted world, built as Lua and built as C++; the two give equal world hashes at 1 to 16 threads; errors and breakpoints show on the nodes; on Linux, Windows and macOS.

## Decided (the user, 2026-12-26)

1. A visual scripting language, as a future project after the editor.
2. It keeps every constraint of the scripting model (`PLAN.md` assumption #31), so it runs on the job scheduler and is not limited to one thread.
3. No new virtual machine: a graph is transpiled to Lua and to C++.
4. A graph asset is one behavior.
5. Lua to work in, C++ to ship, chosen per build configuration and optionally per graph; one world may mix Lua and C++ behaviors.
6. The C++ target has no budgets, sandbox, Lua hot reload or script debugger: accepted.
7. The two targets agree to the bit (equal world hashes).
8. A graph is a text source (`.graph.src`) with positions and comments in the same file.
9. The node canvas is a general widget of the UI module.
10. A conversion between types is always a node, inserted by the editor when a wire needs one.
11. The palette offers a request-and-reply pair of nodes.
12. A binding may describe its `Value` parameters so they show as pins (optional).
13. A project declares its events with their payload fields.
14. The compiler is a library, `engine/script_graph`, that no runtime module depends on.
15. The C++ target is native behaviors inside the script runtime.
16. Generated C++ is build output, never checked in.
17. The Lua target keeps a line map (Lua line to node id).
18. The graph editor shows the generated Lua and C++, read-only.
19. Values on the wires while stopped are in the first version of the debugging.
20. The checkpoints are in the order below.

## The design in short

- A graph holds event nodes for the callbacks and events, execution and data wires, typed variables, functions, latent nodes, and pure task functions. What the model forbids (a synchronous call into another entity, shared state) has no node.
- The nodes come from the binding registry and the component catalogue.
- Graphs are minted like every asset, by a compiler library that no runtime module depends on.
- The Lua target changes nothing in the runtime and keeps hot reload, the debugger, budgets and the sandbox.
- The C++ target needs **native behaviors in the script runtime** (a world has one language backend and the behavior host is Lua today), C++20 coroutines for the waits, and tasks startable from native code. 
- A suite that runs every node on both targets is the proof that they agree.

## Before the day files

- ~~Three spikes~~ **done on Linux, 2026-12-26, none failed**: `docs/superpowers/specs/2026-12-26-visual-scripting-spikes.md` (results, and the five changes they make to the design). The same runs on Windows, macOS and a second Linux machine are open.
- ~~The day files~~ written 2026-12-26: "Days" below.

## Checkpoints

| # | Checkpoint | What can be done at its end |
|---|---|---|
| 1 | Language and checker | write a graph as text; get its errors from the command line |
| 2 | Lua target | mint a graph, run it, reload it |
| 3 | Native behaviors | a hand-written C++ behavior runs in the partitions beside Lua ones |
| 4 | C++ target | build a graph as C++; the agreement suite passes |
| 5 | Graph editor | draw and edit graphs in the editor |
| 6 | Debugging | breakpoints and errors on nodes |
| 7 | Closing | Windows and macOS, documentation and tutorials, reviews |

## Days (46, Days 1-46)

Days 1 to 31 (the language, both targets, the native behaviors and the first Windows and macOS runs) need nothing of the editor and could be built before it. Days 32 to 34 (the node canvas) need the UI module only. Days 35 to 46 need the editor project. Days marked "Engine:" change `engine/script` itself. The user's PC and Mac do Days 30, 31, 43 and 44. Tutorials wait for Day 45.

### Language and checker

1. [Project Setup and Modules](visual-scripting/day-01-setup-and-modules.md)
2. [Engine: Math and Text Bindings](visual-scripting/day-02-math-and-text-bindings.md)
3. [Engine: Resumed Waits Seeded by the Runtime](visual-scripting/day-03-resumed-wait-seed.md)
4. [Engine: Describing Value Parameters](visual-scripting/day-04-pin-descriptions.md)
5. [Declared Events](visual-scripting/day-05-declared-events.md)
6. [The Node Catalogue](visual-scripting/day-06-node-catalogue.md)
7. [The Graph Model and Its Source Format](visual-scripting/day-07-graph-source.md)
8. [The Checker: Types and Wires](visual-scripting/day-08-checker-types.md)
9. [The Checker: Execution and the Model's Rules](visual-scripting/day-09-checker-execution.md)
10. [Lowering to the Structured Form](visual-scripting/day-10-lowering.md)
11. [The Command Line and the Checkpoint](visual-scripting/day-11-command-line.md)

### Lua target

12. [The Lua Back End: Statements and Expressions](visual-scripting/day-12-lua-statements.md)
13. [The Lua Back End: Events, Waits and Functions](visual-scripting/day-13-lua-behaviors.md)
14. [Minting a Graph and the Line Map](visual-scripting/day-14-mint-graph.md)
15. [Graphs Run in a World](visual-scripting/day-15-graphs-run.md)
16. [Reload and Errors by Node](visual-scripting/day-16-reload-and-errors.md)
17. [Task Functions, Named Temporaries and the Checkpoint](visual-scripting/day-17-lua-tasks.md)

### Native behaviors

18. [Engine: Native Behaviors, the Interface](visual-scripting/day-18-native-interface.md)
19. [Engine: Native Waits](visual-scripting/day-19-native-waits.md)
20. [Engine: Native Events and the Host's Helpers](visual-scripting/day-20-native-events.md)
21. [Engine: Saving, Errors and Limits of Native Behaviors](visual-scripting/day-21-native-persist-errors.md)
22. [Engine: Calling Bindings from C++](visual-scripting/day-22-native-calls.md)
23. [Engine: Tasks from C++ and the Checkpoint](visual-scripting/day-23-native-tasks.md)

### C++ target

24. [The C++ Back End: Statements and Expressions](visual-scripting/day-24-cpp-statements.md)
25. [The C++ Back End: Events, Waits, Functions and Tasks](visual-scripting/day-25-cpp-behaviors.md)
26. [Building Generated C++](visual-scripting/day-26-cpp-build.md)
27. [The Agreement Suite: Every Node](visual-scripting/day-27-agreement-nodes.md)
28. [The Agreement Suite: Random Graphs and Whole Worlds](visual-scripting/day-28-agreement-worlds.md)
29. [Cost, a Real Script and the Checkpoint](visual-scripting/day-29-cpp-cost.md)
30. [Windows: the Two Targets (the user's PC)](visual-scripting/day-30-windows-targets.md)
31. [macOS: the Two Targets (the user's Mac)](visual-scripting/day-31-macos-targets.md)

### Graph editor

32. [The Node Canvas: View and Drawing](visual-scripting/day-32-canvas-view.md)
33. [The Node Canvas: Interaction](visual-scripting/day-33-canvas-interaction.md)
34. [The Node Canvas: Editing Values, Comments and Documentation](visual-scripting/day-34-canvas-editing.md)
35. [The Graph Document](visual-scripting/day-35-graph-document.md)
36. [The Graph Editor Applet](visual-scripting/day-36-graph-applet.md)
37. [Variables, Functions, Events and the Node Inspector](visual-scripting/day-37-graph-panels.md)
38. [Live Checking and the Generated Code View](visual-scripting/day-38-graph-checking.md)
39. [Running Graphs from the Editor and the Checkpoint](visual-scripting/day-39-graph-run.md)

### Debugging

40. [Breakpoints on Nodes](visual-scripting/day-40-node-breakpoints.md)
41. [Stepping, the Stack and Variables](visual-scripting/day-41-node-stepping.md)
42. [Values on Wires and the Checkpoint](visual-scripting/day-42-wire-values.md)

### Closing

43. [Windows: the Editor and Debugging (the user's PC)](visual-scripting/day-43-windows-closing.md)
44. [macOS: the Editor and Debugging (the user's Mac)](visual-scripting/day-44-macos-closing.md)
45. [Documentation and Tutorials](visual-scripting/day-45-documentation.md)
46. [Closing Runs and Review](visual-scripting/day-46-closing-and-review.md)

## Review focus

- **Agreement of the two targets** (decision 7): one order of evaluation fixed in the lowering; no operator emitted but `+ - * /` and comparisons; every catalogue entry with an agreement graph.
- **Native behaviors are concurrency and lifetime code in the script runtime**: coroutine frames owned by the partition, dropped on destroy and on unregistering; nothing shared between partitions; the same order as Lua instances.
- **Untrusted input**: a graph source, an event declaration and a line map are read with limits and fail by value.
- **The compiler never reaches a runtime module** (Day 1's gate), and `engine/ui` learns nothing of scripts.

## Notes / open questions

- No day files yet: the project is not startable until they are written and committed.
- `plans/future/unreal-blueprint-import.md` transpiles to Lua today; whether it should write graphs instead is left open (the user, 2026-12-26: decide later).
- The design's facts about the engine are of 2026-12-26; check them again when the project is scheduled.
