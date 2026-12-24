# Phase 34 / Day 641 — Playtest, Scale and Fixes

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 640.

Find what is wrong by playing.

## Tasks

- [ ] The user plays it; their findings become tasks, fixed or recorded.
- [x] Raise the enemy count until the frame budget breaks; record the numbers per thread count and fix what is cheap to fix.
- [x] Window resize, fullscreen, device reset and focus loss while playing, with validation on.

**Done:** The user's findings are dealt with and the scale numbers are recorded.

## The scale numbers (Linux, 2026-12-24)

Release build, the game offscreen for 600 frames with `--crowd N --threads T --set renderer.gpu_timings=on`: AMD/NVIDIA desktop with 32 hardware threads; every enemy hunting a player who cannot be hurt. Milliseconds, mean/worst, after the first 60 frames. The budget is 16.7 ms.

| Enemies (32 threads, from above) | Tick | Sync | Record | GPU |
|---|---|---|---|---|
| 7 (the level) | 0.29/0.49 | 0.02/0.05 | 0.15/2.32 | 0.22/0.25 |
| 102 | 1.65/2.22 | 0.08/0.19 | 0.16/1.91 | 0.21/0.24 |
| 333 | 5.17/10.04 | 0.20/0.40 | 0.21/1.96 | 0.30/0.87 |
| 611 | 10.21/12.44 | 0.35/0.58 | 0.25/2.72 | 1.04/2.15 |
| 908 (no more places on the floor) | 15.10/19.26 | 0.48/0.75 | 0.28/2.72 | 1.51/2.37 |

From first person: 333 enemies, tick 4.99/7.83, GPU 0.46/0.48; 652, tick 9.92/12.22, GPU 1.97/3.58.

| Threads | Tick, 196 enemies | Tick, 611 enemies |
|---|---|---|
| 1 | 5.21/8.01 | 16.95/22.46 |
| 2 | 4.03/5.91 | 12.94/19.11 |
| 4 | 3.40/5.67 | 10.75/13.32 |
| 8 | 3.05/4.83 | 9.72/12.07 |
| 16 | 3.13/4.67 | 9.91/11.68 |
| 32 | 3.31/6.08 | 10.51/14.87 |

The budget breaks, in the worst tick, at about 900 enemies on this machine and at about 600 on one thread; the level has at most a few dozen, so nothing was changed for speed. The tick gains little past 8 threads. These are offscreen runs: presenting a window is not in them.

## The window while playing

`game_disrupt` (validation on): twice each fullscreen and back (the window goes from 1280x720 to 1920x1080 and back, so the swapchain is resized), two forced device resets and two losses of focus, while firing and switching views. Run on a private headless Weston compositor, the desktop session being locked. Two gaps found and closed: there was no way to go fullscreen in the game (now F11 and the settings screen), and it played on when its window lost the focus (now it pauses).

**Still open:** the first task, the user's own play.

## Post-implementation code review

`/code-review high` on the two tasks done so far, six findings, five fixed, one declined.

- **Fixed:** a saved fullscreen choice was not applied at start (now `app::Graphics` asks the window for it, for every program; `game_fullscreen_start` failed before the fix); `game_disrupt` counted ticks, which a display faster than 60 Hz would have left short (now frames); a real loss of focus would have paused the window tests (a run that plays by itself is not paused); F11 was not written to the settings file; `--crowd` printed a GPU time of zero unless timings were also asked for.
- **Declined:** changing fullscreen from the settings screen rebuilds that screen, losing the keyboard focus and the scroll position. It is the resize rebuild already listed in `KNOWN-ISSUES.md`.

## Verification so far (Linux, 2026-12-24)

- `--affected`: plain `ran 167 of 5821`, asan `ran 146 of 4839`, tsan `ran 135 of 4407` (phases 6 32 34), all passing.
- Game and UiLayer tests by name, window tests on the headless compositor: plain `ran 105`, tsan `ran 95`, passing; asan `ran 98` with three offscreen `UiLayer` tests failing there on D-Bus leak reports, which pass with the desktop's environment (`ran 38`, `UiLayer` and `Application`; `KNOWN-ISSUES.md`). `--all -L docs`: `ran 13 of 5821`, passing.
