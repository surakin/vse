# Future project — Visual Scripting

**Status: a future project, not scheduled (the user, 2026-12-26).** It comes after the editor (`plans/future/editor.md`). It takes the next phase number and the next free day numbers when it is scheduled, and `PLAN.md`'s roadmap and the references to it are updated then.

**Design:** `docs/superpowers/specs/2026-12-26-visual-scripting-design.md` (**a draft, not approved**: its open questions are the user's, and its spikes come before the day files).

**Depends on:** Phase 27 (scripting), and the editor project (applets, documents and undo, sources edited without loss, the text editor, the project file, the game library). The language, the Lua target and the C++ target need no editor; the graph editor does.
**Goal:** gameplay logic drawn as graphs in the editor, translated to Lua and to C++, running under the scripting model on every core.
**Definition of done:** a graph drawn in the editor runs as a behavior in a scripted world, built as Lua and built as C++; the two give equal world hashes at 1 to 16 threads; errors and breakpoints show on the nodes; on Linux, Windows and macOS.

## Decided (the user, 2026-12-26)

1. A visual scripting language, as a future project after the editor.
2. It keeps every constraint of the scripting model (`PLAN.md` assumption #31), so it runs on the job scheduler and is not limited to one thread.
3. No new virtual machine: a graph is transpiled to Lua and to C++.

## What the design proposes (to be confirmed)

- A graph is one behavior: event nodes for the callbacks and events, execution and data wires, typed variables, functions, latent nodes, and pure task functions. What the model forbids (a synchronous call into another entity, shared state) has no node.
- The nodes come from the binding registry and the component catalogue.
- A graph is a text source (`.graph.src`), minted like every asset; a compiler library that no runtime module depends on.
- The Lua target changes nothing in the runtime and keeps hot reload, the debugger, budgets and the sandbox.
- The C++ target needs **native behaviors in the script runtime** (a world has one language backend and the behavior host is Lua today), C++20 coroutines for the waits, and tasks startable from native code. It has no budgets, sandbox, hot reload or debugger.
- Both targets must give the same world; a suite that runs every node on both is the proof.

## Before the day files

- The user's answers to the design's open questions.
- Three spikes: the two targets agreeing to the bit; a native behavior in a partition beside Lua ones; the node canvas on the UI module.

## Checkpoints (proposed)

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
- `plans/future/unreal-blueprint-import.md` transpiles to Lua today; whether it should write graphs instead is one of the open questions.
- The design's facts about the engine are of 2026-12-26; check them again when the project is scheduled.
