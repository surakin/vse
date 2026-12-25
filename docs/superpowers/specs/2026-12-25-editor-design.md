# The editor: design

Written as Phase 35; a future project since 2026-12-25 (`plans/future/editor.md`).

Status: **approved by the user, 2026-12-25.** Points marked *(my call)* were not discussed and can be overruled.

## Intent

An editor to build games on the engine without doing everything in text files and a terminal: create a project, write its scripts and assets, assemble characters and levels, build and run the game. It is also the first large program on the UI module, so it is expected to find and fix much there.

## Goals

- Create, open and close projects that live outside the engine's folder.
- Build a project's C++ as a library, load it, reload it, and refresh every component, tool and inspector it defines.
- Run the game inside the editor or as a separate process.
- Edit Lua, `.src` asset files and Slang *(my call: Slang)* with syntax highlighting.
- Browse, import, organise, delete and mint assets; play audio assets.
- Place and edit things in a level; assemble characters.
- Let a project add its own applets and component inspectors.

## Not goals

- Editing C++: that wants a real IDE. The editor builds it and shows the errors.
- Video, shadows: future projects (`plans/future/`).
- Docking panels, several editor windows at the OS level, collaboration, gamepad use of the editor *(my call)*.
- Installed, prebuilt engines: a project uses the engine's source folder.

## Constraints

- Game projects are C++20 against the engine's headers, with the engine's conventions (no exceptions, no RTTI, the engine's types).
- The editor uses the engine's own renderer, ECS and UI. No third-party GUI library.
- Linux first; Windows and macOS follow as their own days.

## Approaches to loading game code

| Approach | For | Against |
|---|---|---|
| **The engine as a shared library exporting C++, the game a library the editor loads (chosen)** | reload without restarting; tools and inspectors from the project; run inside the editor | a new kind of build; C++ export on Windows; strict unload rules |
| The build writes a description of the components; the game only runs as a separate process | small, crash-safe | no project tools, no live components |
| The editor is rebuilt with the game linked in and restarts after each change | no export work | slow to work with, loses the session |

The user chose the first: the editor builds and reloads the game library. The existing shared build, which exports only `engine_get_api`, stays as it is for embedding.

## Parts

### The shared engine's exports

(Decided, the user, 2026-12-25.) The engine exports what it marks, with the usual DLL export and import idiom: a macro on a public declaration that exports it when the engine is built, imports it in a game library, and is empty in a static build. Everything else stays hidden, third-party code included, on every platform. The spike's export-everything build (34,575 symbols) is not the way.

It follows that a static in a header template exists once in the engine and once in each game library (on Windows always, elsewhere with hidden symbols). The component id of `ecs::ComponentOf<T>` is one: the ECS must find a component by name, so that both get the same id and a reload replaces it.

### Project

One project file holds the game's settings, the engine's source folder, and what `assets.project` says today (sources, output, pak, exclusions, rules); `asset_mint` learns to read it. New project writes that file, `src/` (a minimal application with a default scene, in the shape of `docs/guide/game.md`), `scripts/` and `assets/`. `vsebuild` learns to build a project outside its tree together with the engine; today it takes one `--root`.

### Shell

One OS window with a menu bar (File, Project, Tools, Options, Help). Tools are **applets** in floating windows inside it: open, update, close, with access to the project, the settings, the asset catalogue and the command stack. A small window manager (active window, focus, remembered positions), a file picker and a tree view are added to the UI module.

### Game library

The library has one entry point that is handed a **project registry**, and registers through it alone: components (in `storage::ComponentRegistry`, with their fields), systems, settings, applets and inspectors *(my call)*. Because everything goes through one object, unloading can take it all back.

A reload: close the project's tools and remember where they were; save the affected entities; stop its jobs; unload; load; register; restore; reopen. A failed build keeps the old library. A check fails a library that leaves a thread, a job or a registration behind. A crash in game code takes the editor, so it autosaves; the separate process is the safe way to run.

Level and prefab sources may name game components, so minting needs them: the editor mints in its own process with the library's registry, and a command-line build loads the built library to mint *(my call)*.

### Documents and undo

Every change, by an editor tool or a project's, is a **command** on an open **document**, with undo and redo *(my call: everywhere)*. A document of a `.src` file keeps the text as written and changes only the lines an edit touches: comments, layout and order stay. The text editor and the scene view of one file share that document, so they cannot disagree.

### Start game

Inside the editor: a viewport with its own world, input, audio and scripts; Stop destroys that world and the editor's documents are as they were. As a separate process: the same project code as a program.

### Text editor

A new multi-line widget: scrolling, selection, undo, find, highlighting for Lua, the `.src` formats and Slang, and jumping to a line from a mint or script error. No completion *(my call)*.

### Assets

The `asset_mint` project code moves into a module the tool and the editor share. The manager shows assets by their virtual paths: browse, filter, select, folders, rename and move with references kept, import, mint with errors shown. Deleting an asset that others use is refused and lists them *(my call)*. An audio player applet plays a sound and shows its waveform and details.

### Scenes and characters

A viewport with selection and translate, rotate and scale gizmos, an outliner, and an inspector generated from the component registry, which a project's inspector can replace. Snapping pieces, colliders, navigation baking and route points come from the list in the phase plan.

The **character editor** is an applet that assembles a prefab from visual parts attached to joints, game components and an animation set, with a live preview. It needs three things from the engine: attaching an entity to a joint; an animation set as data (which clip for idle, walk, attack, death) that games read; and a test of whether a part fits a skeleton.

## Checkpoints

| # | Checkpoint | What can be done at its end |
|---|---|---|
| 1 | Projects | create a project and build it from the command line |
| 2 | Shell | open the editor; create, open and close projects |
| 3 | Game library | build, load and reload it, with its components, applets and inspectors |
| 4 | Start game | run inside the editor or as a separate process |
| 5 | Text editor | edit scripts, asset files and shaders |
| 6 | Assets | browse, import, organise, mint; play audio |
| 7 | Scenes | edit and save levels; assemble characters |

Each ends with the user trying it, and later days are adjusted to what that shows. Every day has its file before the phase starts.

## Risks

1. **The shared C++ engine.** Windows limits a DLL to 65,535 exports, and engine state must exist once. A spike before the day files are written exports the engine on Linux and Windows and reloads a small library against it. If it fails, this design comes back to the user. **Linux done** (`2026-12-25-editor-spike.md`): it works; the ECS component table must learn to replace a component by name, and GCC needs `-fno-gnu-unique`. Windows is open.
2. **Unloading.** Anything game code leaves behind is a crash later; the registry and the check carry that.
3. **The UI module** has had one real user (the game); time is set aside in each checkpoint to fix it.
4. **Size.** This is the largest phase so far.

## Left to the builder

The project file's format, the applet and command interfaces' exact signatures, how the lossless `.src` document is represented, and the widgets' layout and look.
