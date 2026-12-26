# Future project — Visual Scripting

**Status: a future project, not scheduled (the user, 2026-12-26).** It comes after the editor (`plans/future/editor.md`). It takes the next phase number and the next free day numbers when it is scheduled, and `PLAN.md`'s roadmap and the references to it are updated then.

**Design:** `docs/superpowers/specs/2026-12-26-visual-scripting-design.md` (**approved, the user, 2026-12-26**; decisions 1 to 20 there; its spikes come before the day files).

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
- The day files.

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

## Notes / open questions

- No day files yet: the project is not startable until they are written and committed.
- `plans/future/unreal-blueprint-import.md` transpiles to Lua today; whether it should write graphs instead is left open (the user, 2026-12-26: decide later).
- The design's facts about the engine are of 2026-12-26; check them again when the project is scheduled.
