# Phase 34 / Day 640 — Saving and Resuming

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 639.

Progress within the level survives quitting.

## Tasks

- [x] Save and load through `engine/storage`: entities, physics characters, enemy script state, doors and crates.
- [x] Saving does not stall a frame; a damaged or old save is refused with a message.
- [x] Tests: save, load, run on, and compare with a run that never stopped.

**Done:** A saved fight resumes where it was.

## What was built

- **What is saved** (`game/game_save.cpp`, `GameWorld::Save`/`Restore`): the enemies there are (kind, route, how they were told to behave) and each actor's place, state, animation and components (in `engine/storage`'s encoding); the physics and character snapshots; projectiles, pickups, doors, crates, weapons, rules; the scripts' `persist`ed fields and the events waiting for the next tick. A save is taken up only by a level just loaded and not yet ticked; damaged, older and foreign bytes are refused.
- **The file** (`game/save_file.{h,cpp}`): one record in a `storage::SqlStore` on SQLite, written by a job to `FILE.part` and renamed over the old one; the record's hash is checked on reading. `game.save` names the file (default: `save.db` in the user's state folder).
- **The player's side:** F5 saves, F9 loads; Save and Load on the pause menu, Continue on the title and "Load last save" on the lost screen when there is a save; a short message says what came of it. A refused save leaves the level as it was.
- **Equal from there on:** the navigation crowd has no snapshot, so saving and loading both start it afresh; the tests compare the saver that carried on with a fresh world that loaded, state hash every tick and the whole save at the end. The navigation tile cache now rebuilds one tile a tick (was 16): after a restart 16 made one tick of 83 ms in the debug build, one makes the longest 14 ms; saving itself took 3 ms.
- **Engine:** `EventBus::Queued` and `Requeue`, `ScriptRuntime::StartInstances`. **Engine bug fixed:** after a tick that destroyed a script instance, the runtime's per-partition lists still held the old positions, so `CapturePersistent` read the wrong instances (fields lost) or past the end (abort). `script_persist_test.cpp` aborted before the fix.

## Post-implementation code review

`/code-review high`, six findings, five fixed, one declined.

- **Fixed:** `--save` with a bare file name never wrote (empty parent folder); the database's write-ahead log could leave the commit outside the renamed file (now a rollback journal; a failing disk was not tried); a level loaded after the alarm played the calm music; re-queued events lost their sender and hop count (`Requeue`); a long message did not fit the menu panel (shorter messages, and the label wraps).
- **Declined:** an enemy that had no script instance yet at the save (spawned in the very last tick) gets one before the waiting events are queued again, so it hears them. With this game's scripts the two sessions still write identical saves (tested), and the rule is documented in the scripting guide.

**Found after the review:** comparing the whole save showed that an enemy killed since the last tick still had its script fields written, which the loaded world then carried as a leftover. Only a living, scripted entity's fields are written now.

## Verification (Linux, 2026-12-24)

- `--affected`: plain `ran 636 of 5818`, asan `ran 599 of 4838`, tsan `ran 422 of 4406` (phases 3 27 34), all passing.
- Game and UiLayer tests by name (`--all -R`): plain `ran 102`, asan `ran 97`, tsan `ran 94`, all passing. `--all -L docs`: `ran 13 of 5818`, passing.
- Both compilers and both unity modes build; docgen lint clean; `module_deps_check` 0 problems.
- Save, then load from the pause menu, run offscreen through a temporary hook with Vulkan validation (both views), and a damaged file refused: before the review's fixes, not repeated after.
- Not tried by hand with the keys in a window; not on Windows or macOS.
