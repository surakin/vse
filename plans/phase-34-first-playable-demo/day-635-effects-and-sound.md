# Phase 34 / Day 635 — Effects and Sound

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 634.

The game is heard and seen.

## Tasks

- [x] The audio listener follows the camera of the view shown (moved from Day 633).
- [x] Muzzle flashes, impacts, sparks, smoke and blood-free hit effects through `engine/particles`.
- [x] Positional sound for weapons, impacts, footsteps and doors, occlusion by the physics world, music with its own bus and volume settings.
- [x] Tests: the WAV-file device renders a scripted fight the same twice; particle and voice counts stay within their limits.

**Done:** A fight can be followed by ear and eye.

## What was built

The world records cues (shots, hits on walls and bodies, deaths, footsteps, pickups); `game/presentation` turns them into particle effects and sounds in an ECS world of its own, so neither changes the simulation. Sounds play on `sfx` and `music` buses (`game.sound_volume`, `game.music_volume`, `game.mute`); walls, on their own collision layer, muffle them. The explore music loops. Effects use the GPU simulator where the device can.

The listener turns with the camera of the view shown. In first person it is at the camera; from above it is at the player's head, since the camera is 17 m over the station and everything would sound far away from there.

Door sounds come with the doors (Day 638), enemy alerts with the enemies (Day 636) and the alarm music with the key card (Day 638).

## Post-implementation code review

`/code-review high`: eight findings (four important), all fixed.

- Every placed sound was muffled by the player's own capsule: walls now have their own collision layer.
- Effects and their textures were let go between shots and read again during play: they are held.
- Sparks and impact puffs were meant to fly out of the wall, but an emitter's directions do not turn with its entity: they now fly every way from a point just out of the surface (the engine limit is in `KNOWN-ISSUES.md`).
- A one-shot out of earshot was kept and could play much later: it is dropped.
- A null audio device that was asked for never advanced, so a muted game filled the command queue: `AudioSystem::Update` now pumps it (an engine fix, with a test).
- The voice-limit test could not fail; every effect had the same seed; the tests passed elapsed time as the tick's length.

The tests for the muffling, the held assets, the dropped sound and the null device were seen to fail first.

Linux, `--affected`: `ran 487 of 5761 tests (phases: 3 26 34; flavors: plain; ...)`, all passed; asan `ran 456 of 4782`, all passed; tsan `ran 279 of 4351`, 277 passed, 2 skipped. The effects were seen in offscreen pictures; the sound has not been listened to. Windows and macOS not run.
