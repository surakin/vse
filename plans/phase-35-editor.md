# Phase 35 — Editor Tooling

**Depends on:** Phase 15 (UI system), Phase 17 (ECS), Phase 22 (Asset pipeline), Phase 27
(Scripting: Lua/LuaJIT) — the editor is built using the engine's own
renderer/ECS and Phase 15's UI system, not a separate GUI toolkit.
**Goal:** an in-engine editor for building content without hand-writing
asset files.
**Definition of done:** a scene view, entity inspector, and asset browser
exist and can build/modify a level that the runtime can load.

## First version (the user's ideas, 2026-12-22)

The first version has one thing on screen: a menu bar at the top, with these menus.

| Menu | Entries |
|---|---|
| File | New project, Open project, Close project, Quit |
| Project | Start game |
| Tools | Asset manager |
| Options | Render settings |
| Help | About |

- **Project > Start game** opens a new UI viewport that runs the current project as if it were a packaged game.
- **A windowing system** is needed in the UI, if it is not there yet.
- **A new applet class** is needed: the asset manager is built on it, and so is any tool the editor needs later.

### What exists today (checked 2026-12-22, to be checked again when the days are written)

- `ui::MenuBar` and `ui::Menu`: the menu bar and its menus.
- `ui::WindowFrame` and `ui::Dialog`: a frame inside one UI surface, with a title bar, moving, resizing and a close button. `Widget::BringToFront` orders them. There is no window manager over them (which window is active, focus between windows, minimize and maximize, remembered positions) and no docking.
- `ui::Viewport`: hosts a rendered world and hands over its input.
- `ui::SettingsView`: a settings screen generated from the registry, a likely base for Options > Render settings.
- `ui::MessageBox`: enough for Help > About.
- `app::Application` owns one window and the loop; it is a whole program, not something hosted inside another.
- `tools/asset_mint` has a project file (`assets.project`) for asset sources.

### What is missing

- A file or directory picker (New and Open project need one; Phase 15 left it to the editor).
- A project format: what a project holds, how it relates to `assets.project`, and what "no project open" leaves enabled in the menus.
- The window manager and the applet class.
- A way to run a project's game inside the editor, with its own world, input, audio and scripts, and to stop it and leave the editor's state as it was.
- A tree view (Phase 15 deferred it to the editor).

### Risk: the UI module is barely exercised (the user, 2026-12-22)

The UI module has not been used by any program beyond the UI demo, so many issues are expected to come up here. Its other users today are its own tests (`tests/ui`), the renderer's UI drawing and two benches: the editor is the first real program built on it.

What this asks of the day files: time set aside for fixing and filling in the UI module, not only for editor features; a regression test in `tests/ui` with each fix; and an early day that builds the menu bar, a dialog and a floating window in a real editor program, so problems show before the asset manager depends on them.

### Decided (the user, 2026-12-22)

1. **A project can contain C++ code.** The editor calls, or links against, `vsebuild` to build it.
2. **Start game runs both ways:** inside the editor, or as a separate process.
3. **Every editor applet and tool appears inside the editor's window.** So the windowing system is floating windows within one UI surface; a game run as a separate process has its own operating system window.
4. **Game projects live outside the engine's folder.**
5. **Normal projects are written in C++20 against the engine's own headers**, with everything the engine offers. The C interface (`engine_c.h`) is for programs that embed the engine as a library, not for game projects.
6. **A project uses the engine's source folder directly**: the project points to it and `vsebuild` builds engine and game together. There are no installed (prebuilt) engines.
7. **Game code follows the engine's conventions**: no exceptions, no RTTI, and the engine's types instead of the standard library. Exceptions and RTTI for game projects may come in the future.

### What the decisions imply (to be settled when the days are written)

- **Calling `vsebuild` or linking it.** Our suggestion is to run it as a child process: the editor shows its output, a failed or crashed build cannot take the editor down, and the tool stays a program with no engine code depending on it. Linking would give structured progress and errors, which a machine-readable output of the tool could give as well.
- **Building outside the engine's tree.** `vsebuild` has to build a project that lives elsewhere together with the engine's source folder, and find the engine's shaders, minted assets and tools from there. Whether it can today is not checked.
- **C++ game code inside the editor** has to be built as a library the editor loads, and unloads to rebuild, with the editor and that library using one copy of the engine. That needs a new shared build of the engine that exports its C++ interface, beside the existing one that exports only `engine_get_api` (which stays as it is for embedding). On Windows, exporting C++ symbols from a DLL is work of its own (export annotations or a generated list, and a limit of 65,535 exports per DLL).
- **The separate process** needs the same project code as a program. One project source should give both, with no difference in the game's code.
- **A crash in project code** run inside the editor takes the editor with it; the separate process is the safe way.

### Open questions

- **Stopping a game run inside the editor:** what must be restored, and what happens to a project library that leaves threads, jobs or registrations behind.
- **Applet:** our reading is a tool hosted by the editor, in a window inside it, with a life cycle (open, update, close) and access to the project and the settings. To be confirmed.

### Asset manager (the user, 2026-12-22)

The first tool, built on the applet class. It shows the project's assets **as a virtual file system**, by their asset paths. In the first version the user can:

- **browse** the folders and assets, with thumbnails and details;
- **filter** what is shown;
- **select** one or many;
- **organise**: new folders, rename and move, with references kept intact;
- **delete**, without leaving broken references;
- **import** (glTF, images, sounds);
- **mint**, with the errors shown;
- and the other everyday operations on a file tree (the list is not closed).

To be settled when the days are written:

- `asset_mint` already does the reference-safe `copy`, `rename`, `move`, `delete`, `refs`, `mint` and `import-gltf`. Its project code is in the tool (`tools/asset_mint`), so the editor needs it moved into a module, or runs the tool as a child process. Our suggestion is a module, shared by the tool and the editor: browsing needs the project's contents in memory.
- What an asset's virtual path is when one source gives several assets (a glTF file), and how a move in the virtual tree moves the source files.
- What deleting an asset that others use does (refuse and show the users is our suggestion).
- Widgets the UI module lacks for this, probably a tree view and a grid of thumbnails, and drag and drop between them.

### The project (the user, 2026-12-22)

**One project file holds everything the project needs**: the game's own settings, where the engine's source folder is, and what `assets.project` says today (source and output folders, the pak, exclusions, per-extension rules). `asset_mint` learns to read it.

**New project** creates, as a first iteration: the project file; `src/` with a minimal C++ application that opens a window and draws a default scene; `scripts/` for Lua; `assets/` for sources, with the minted output kept apart. New project followed by Start game then works at once.

### What writing a level by hand showed (Phase 34, Day 631)

The game's level (`game/assets/levels/station.level.src`, about 270 entities) was written by a throwaway script, because by hand it does not work. The editor needs:

- **Placing pieces on a grid**, seeing them: a piece's openings, size and facing are only visible in its mesh. Sockets that snap piece to piece, and a warning for an opening that leads nowhere.
- **A piece that brings its parts**: its mesh, floor and wall colliders, as one thing to place (a prefab). The level repeats every corridor's colliders per corridor; an `include` cannot be placed twice.
- **Drawing and fitting colliders**, or making them from the mesh.
- **Baking navigation from the level** (its colliders, without the ones that are obstacles). Today the boxes are written twice and a test compares them; the baker takes only axis-aligned boxes, so a turned wall is cut into short ones.
- **Named points and routes** placed in the view, and a check that each is reachable.
- **Light preview**: intensities were guessed and judged from screenshots.

### What the rest of the game showed (Phase 34, Days 626-641)

**Project template.** The game's shape is what New project should write (`docs/guide/game.md`):

- A world class that takes one structure of controls a tick and knows no window, and a program around it. It is what let the game be tested without a window.
- A build step that mints every asset into one pak. The game lists each file twice (`inputs` and `arguments` of `game/build.conf`); a project file that names folders replaces both lists.
- The paths a program needs (pak, fonts, save file) and the "folder beside the program is a package" rule of `game/data_files.cpp` are written by hand; New project and a packaging entry need them from the engine.
- The settings every game declares (view, volumes, mouse, keys) and the title, pause, settings and end screens (`game/game_ui.cpp`): candidates for engine pieces.

**Asset manager.**

- Prefabs need an engine spawn that gives each instance keys of its own; the game re-keys instances itself.
- `asset_mint pack-files` stores a kit's shared texture once per model.
- A model's node animations without a skin are dropped on import.
- A preview needs more than one skin's clip on a character, and particle effects, played live.
- A licence belongs to each asset's folder and travels with the package; one bundled font's metadata disagrees with its pack's licence file.

**UI.** Found by using it in a real program; each fix has a test:

- A program needed `app::UiLayer`, which did not exist: the interface and the program both took the same press or key until the layer's rules settled it.
- A settings row with a long name ran under its control, and a narrow screen squeezed a spin box below its value. The editor's panels are resizable, so every composite widget needs a test at a small width.
- `SettingsView` shows keys and names but no grouping or search; with a game's input actions it is a long list.
- A button's handler is a function and a `void*`; the editor will connect many, so a member-function form of `Signal::Connect` is worth adding.

**Also seen.** An emitter's directions do not turn with its entity, so an effect cannot be aimed in a viewport. Navigation has no snapshot. Whether a game run inside the editor can stop cleanly is not helped by either.

## Later deliverables (to be expanded into day-by-day tasks when started)

- Editor-specific widgets on top of **Phase 15's UI system** (which owns
  the widget set, layout, input routing and the viewport widget): tree
  view/outliner, property grid, dockable panels, asset thumbnails.
  Nothing here reimplements general widgets or text.
- Scene view built on Phase 15's **viewport widget**, with gizmos
  (translate/rotate/scale) drawn as viewport overlays.
- Entity inspector reflecting ECS component data.
- Asset browser over the Phase 22 asset pipeline's minted output.
- Save/load round-trip through the Phase 22 level format.

## Notes / open questions

- Full day-by-day breakdown still to be written; the phase cannot start before every day has its own file.
- **UI and text (resolved).** Phase 14 owns glyph rasterization/layout and
  Phase 15 owns the widget toolkit and viewport widget; this phase
  consumes both. Whether the editor needs any *additional* general
  widgets beyond Phase 15's set is decided against what Phase 15 delivers.
