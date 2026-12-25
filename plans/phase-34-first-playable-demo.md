# Phase 34 — First Playable Demo

**Depends on:** Phase 33 (anti-aliasing), Phase 32 (the application loop: the game derives from its `Application`), and Phases 0-30 at minimum (Phase 29: the build tool; Phase 30: pathfinding and navigation, which the game's characters use) (core engine, physics, audio,
scripting), plus Phase 13 (Windows port) since the definition of done below
requires running on Windows too. The editor (a future project) comes after this phase, so content is
hand-authored via the asset pipeline. Doesn't need Unreal import (Phases 36-37) — this demo is
hand-authored content, not an Unreal-sourced one.
**Goal:** a small real game built with the engine — the first genuine
dogfooding of every system, surfacing real bugs and API ergonomics
problems that no amount of isolated testing would find.
**Definition of done:** a playable (even if tiny/rough) game exists, built
using the engine's own tools/pipeline, running on at least Linux and
Windows.

**Status: planned (2026-12-22, Days 625-644). Started: Day 625; Day 644 done on Linux 2026-12-25; complete 2026-12-25 (the game runs on Linux, Windows and macOS); the design is in `docs/superpowers/specs/2026-12-22-first-demo-design.md`.**

## Decided (the user, 2026-12-22)

- **One level**, small: two weapons, three enemy types, HUD, menu, pause, winning and losing.
- **Keyboard and mouse only**; no gamepad support in this phase.
- **The game lives in the engine's repository**, in `game/`, which by convention is the engine's game project; the demos and benchmarks move out of it first (Day 626). It is built like every other program. Building a project outside the engine's folder belongs to the editor (a future project).
- **C++ for the core** (player, cameras, weapons), **Lua for enemy behaviour, doors and level rules**.

## Key deliverables

- The engine pieces the game needs and lacks: UI in an application, input actions and mouse look.
- The game, on Linux and Windows.
- Fixes to every system it touches, tracked as they are found.

## Days

625. [Game Design, Spikes and Phase Setup](phase-34-first-playable-demo/day-625-design-and-spikes.md)
626. [The Demos and Benchmarks Move out of game/](phase-34-first-playable-demo/day-626-demos-out-of-game.md)
627. [Engine: UI in an Application](phase-34-first-playable-demo/day-627-game-ui-in-app.md)
628. [Engine: Input Actions and Mouse Look](phase-34-first-playable-demo/day-628-actions-and-mouse-look.md)
629. [Assets: Models and Animations](phase-34-first-playable-demo/day-629-assets-models.md)
630. [Assets: Sounds, Music, Fonts and Effects](phase-34-first-playable-demo/day-630-assets-sound-fonts-effects.md)
631. [The Level](phase-34-first-playable-demo/day-631-the-level.md)
632. [The Game Program and the Player, Top-Down](phase-34-first-playable-demo/day-632-game-and-player.md)
633. [First-Person View and the Switch](phase-34-first-playable-demo/day-633-first-person-and-switch.md)
634. [Weapons, Health and Pickups](phase-34-first-playable-demo/day-634-weapons-and-damage.md)
635. [Effects and Sound](phase-34-first-playable-demo/day-635-effects-and-sound.md)
636. [Enemies I: Moving and Sensing](phase-34-first-playable-demo/day-636-enemies-move-and-sense.md)
637. [Enemies II: Behaviour](phase-34-first-playable-demo/day-637-enemy-behaviour.md)
638. [Doors, Crates and the Rules of the Level](phase-34-first-playable-demo/day-638-doors-crates-and-rules.md)
639. [HUD, Menus and Pause](phase-34-first-playable-demo/day-639-hud-and-menus.md)
640. [Saving and Resuming](phase-34-first-playable-demo/day-640-save-and-resume.md)
641. [Playtest, Scale and Fixes](phase-34-first-playable-demo/day-641-playtest-and-performance.md)
642. [Windows: the Game (the user's PC)](phase-34-first-playable-demo/day-642-windows.md)
643. [macOS: the Game (the user's Mac)](phase-34-first-playable-demo/day-643-macos.md)
644. [Documentation, Tutorial, Closing Runs and Review](phase-34-first-playable-demo/day-644-docs-closing-and-review.md)


## Review focus

What a person building or playing this is most likely to hit:

1. Input that goes to the game while a menu is open, or a pointer that stays locked (Days 627, 628).
2. Switching views in the middle of an action (Day 633).
3. Saving or restarting in the middle of a fight (Days 638, 640).
4. The frame rate as enemies multiply (Day 641).

## Design direction (the user's ideas, 2026-12-21)

The ideas the day files were written from. Where the decisions above differ (the number of levels, gamepads), the decisions hold.

- **Genre:** a shooter with AI enemies.
- **Two views, switchable at run time:** the same game plays top-down or first-person, and the player changes between them while playing (a key, no restart, no reload of the level). The two views are two cameras and two control schemes over one simulation, so the world, the enemies, the weapons and the save state never know which one is active. What this asks of the engine, to be checked when the days are written: a camera switch that keeps the scene, physics and audio listener consistent (the listener follows the active camera); aiming that works in both views (a mouse ray onto the ground plane from above, the view direction from the first-person camera) feeding one `fire` action through the input system's action maps; the player's own body hidden or shown by view (a first-person weapon model against the full character from above); and per-view UI (a crosshair against a reticle on the ground). A view change is a game setting changed at run time, so it goes through the settings system and the rule that anything configurable is a setting.
- **Art and sound from Kenney's game asset library** (kenney.nl; its assets are published under CC0, public domain). Models, textures, sounds and fonts are taken from it, not made, so the pipeline is the thing under test: glTF (or the other formats a pack ships) goes in through `engine/asset_import` and `asset_mint`, PNG textures through the texture minter, sound through the audio clip minter (Ogg Vorbis or WAV), so every asset is minted, deterministic and loaded through the manager like any other. Open questions for when the days are written: which packs (a character or soldier pack, a level and props kit, a weapons or blaster kit, an effects or UI pack, a sound pack); whether the packs are vendored under `assets/` or fetched by a script (the repository keeps their licence text either way, and the user fetches them: the agent does not download them unasked); and what the importer cannot yet read in those files (animation, vertex colours, unusual material features), which becomes a task of this phase or a known issue of the importer.
- **Enemies with AI:** they find their way with `engine/navigation` (baked level, agents, tile cache for doors and crates), sense the player (sight with a physics ray, hearing from gunshots through events), and run a small behaviour (patrol, notice, chase, attack, take cover or retreat when hurt) as Lua scripts on the scripting module, with the state machine or behaviour tree a script library, not engine code. Their count is the stress test: many agents on the job system with the navigation avoidance, and the scripts' partition model (`script.partitions`) at the thread counts the engine tests.
- **Systems the game touches** (so the day files can name each one's entry point): physics for the character, bullets (rays or small bodies) and hit reactions; audio for gunfire, footsteps and the music with positional 3D; particles for muzzle flashes, impacts, sparks and smoke (`game/particles_demo` is the working example); the UI toolkit for the HUD, menu and pause screen; the renderer for lighting, shadows and the sky; the settings system for the view, the keys and the quality; saving through the storage interface; the C API is not needed by this game (it is a native one).
- **Platforms:** Linux and Windows, as the definition of done says; macOS joins if its day is cheap.
- **Out of scope for the first cut (candidates for a later pass):** multiplayer (the networking layer exists, a networked shooter is another project), a level editor (the editor project), procedural levels, a large campaign, vehicles.

## Entry points from Phase 32

(The `game/..._demo` paths below move to `demos/` on Day 626.)

The game derives from `app::Application` (`engine/app`, `docs/guide/application.md`, `docs/tutorials/your-first-application.md`) and writes no loop of its own. The simulation runs in `OnTick` through `sim::Tick` over a `sim::SystemStages` (`engine/simulation`), with `ApplicationDesc::fixed_tick_rate` when physics needs one step length; drawing is in `OnRender`, between ticks
with `scene::TransformHistory`; a press that must act once is read from the input edges; pause and single step are the loop's. A view switch and the menus belong in `OnInput`. `game/physics_demo`, `game/particles_demo` and `game/navigation_demo` are working examples.

## Notes / open questions

- **Particles (added 2026-12-19):** effects (fire, smoke, sparks, rain, impacts) use `engine/particles` (Phase 31), not a private particle loop; the day files get its entry points when they are written, and `game/particles_demo` is the working example.

- **Navigation (amended on Phase 30 Day 568):** characters and enemies walk with `engine/navigation`, not a private path search: bake the level into a `NAVM` blob with `asset_mint` (`nav` source files, `docs/tutorials/making-a-level-walkable.md`), load it into the world (`NavSystem`, `NavAgent` components or the script bindings), steer a player's character with `NavDrive::Controller` and the physics character, and use the tile cache for doors and crates (`docs/tutorials/doors-and-moving-crates.md`). The day files get these entry points when they are written; `game/navigation_demo` is the working example.

- This phase is expected to feed back into earlier phases' plans (bug
  fixes, API changes) — that's the point of it existing.
