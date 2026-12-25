# Known issues as a task list

Made from `KNOWN-ISSUES.md` on 2026-12-24. That file stays the record of what was observed; this one is the work list.
Entries that repeat the same open work are one task here. The tag in parentheses names the entry (`P15 D206` is Phase 15
Day 206). When a task is done, check it off and remove the matching entry from `KNOWN-ISSUES.md` in the same commit.

The groups say what a task needs: A to E can be done on the Linux machine alone (E and the measurements need no decision
to start), F needs a decision from the user, G to J need the user or other hardware, K is planned work rather than a defect.

## A. Code fixes, no decision needed

- [x] A1 (done 2026-12-24) Small fixed arenas that grow a string abort on a long name or message: `input_probe`, `hello_window`, the Linux and Windows window hosts, the X11 and Wayland windows and connection (Container audit D12)
- [x] A2 (already fixed: the message says it is not built) `--rhi dx12` on Linux says the backend "is not registered"; say it is not built on this system (P13 D174)
- [ ] A3 Particle emitter shapes and directions turn with their entity (P31 D589, P34 D635)
- [ ] A4 Blend morph weights, instance sets, trees, terrain and particles between ticks (P32 D601)
- [ ] A6 `app::Application`: keep ticking and animating while a resize or move holds the thread (P32 D605)
- [x] A7 (done 2026-12-24) Hide the system pointer over the game's reticle (P34 D639)
- [x] A8 (done 2026-12-25) Keep scroll, focus and "advanced" boxes when the settings screen is rebuilt on a resize (P34 D639)
- [ ] A9 Hide the pointer under a pointer lock on Wayland; restore the cursor after `ClearImage` without cursor-shape (P15 D186, D206)
- [ ] A10 Release held keys and buttons with events on a new Wayland keymap, a lost seat, `WM_CAPTURECHANGED` (P15 D206)
- [ ] A11 Clipboard: X11 oversized foreign data, Wayland offer eviction and `set_actions` below version 3, Win32 emptying before a failed set, X11 `PointerMove` during a lock (P15 D206)
- [ ] A12 Wayland resize lags behind the mouse: handle only the newest size (P15 D204, seen by the user)
- [ ] A13 F6 to one swapchain format darkens the picture on Wayland: find which and fix the colour space (P8 D113, seen by the user)
- [x] A14 (depth format done; one UI pass per frame is the documented contract, left so) `UiRenderer`: refuse a second UI pass per frame; `ViewportTarget` validates the depth format (P15 D206)
- [x] A15 (done 2026-12-24) `ui_demo` script parser: case-insensitive modifiers, digit keys, strict `frame:` and `type:` parsing (P15 D206)
- [x] A16 (comments and empty tree done; headers and short hex are meant to pass) `ui_widget_style_check`: comments, short hex, `.h` files, fail when it finds nothing (P15 D206)
- [x] A17 (done 2026-12-24) Scene sync: a new `World` clears old objects; an entity changing between mesh and light is re-created (P17 review)
- [x] A18 (declined: only reachable on an out-of-memory abort or through a broken contract) ECS hardening: `EntityTable::Free` order, cache a refused layout, `Validate` covers free list, stamps and removal logs (P17 review)
- [x] A19 (declined: overflowing the key needs about 16 GiB of chunks) `World::StorageOrder` checks its 24/20/20-bit limits (query indices D2)
- [ ] A20 A load with `Merge` that fails leaves the world unchanged (P19 D260, D265) (`Replace` done 2026-12-25)
- [x] A21 (done 2026-12-24) Check `EntityRef` fields of user components on load and report dangling ones (P19 D260)
- [x] A22 (already fixed; a test now covers it) Incremental save rewrites a child when its parent gains or loses a key (P19 D261)
- [x] A23 (done 2026-12-25 on Linux, differently: SQLite's own file systems, so a second process shares the database instead of being refused; the user) A second process is refused a database in use (file lock in the io layer) (P19 D254, review)
- [x] A24 (done 2026-12-25: SQLite's file system does the read-only fallback; declined: the empty `-wal`) Read-only open of a WAL database: no empty `-wal`, a read-only fallback; `Commit` failure contract for every SQLite code (P19 review)
- [x] A25 (done 2026-12-24) `Socket::Connect` while connecting returns one status on POSIX and Windows (P20 D281)
- [x] A26 (done 2026-12-25, by inspection: the path needs a failing `epoll_ctl` inside a race, so no test) A wait that fails to re-arm keeps the other direction's waiter (P20 D281)
- [ ] A27 Terrain: more than 1024 triangles under a shape, ridge push-out, mesh colliders' 256-triangle query (P25, P28 D491)
- [x] A28 (done 2026-12-24; script ray and overlap; events, rays and the C API did already) Character capsule contacts and rays name the character's entity (P25 D409)
- [x] A29 (already fixed: `SetCollider` disturbs the body; a test now covers it) A resting pair that newly meets by a mask change is tested at once (P25 D395, review)
- [ ] A30 GJK/EPA thresholds scale with shape size; no silent face drop; a capsule lying on a face gets two points (P25 D393, review)
- [ ] A31 Swept shape casts, so a long cast cannot tunnel a thin thing (P25 D403, review)
- [ ] A32 C API physics: body order independent of queries, `Restore` leaves no ghost capsules or duplicates, events survive a frame with no step (P25 review)
- [x] A33 (done 2026-12-25: fixed kinematic velocity refused, kinematic pose and joint components on restore, capsule ids of later characters, unchecked snapshot allocation; declined: refusing a joint between two bodies that cannot move yet, since it waits for one to turn dynamic; held move, restored character state, interpolated follow and naming a character were already so) Check the nine unverified Day 409 findings in `engine_c/runtime.cpp` and fix the real ones (P25 D411)
- [ ] A34 `BlobCache`: hash off the calling thread, append instead of rewriting the index, indexed lookup, check on read (P22 D332, D341)
- [ ] A35 `ResourceServer` does not rescan on every list; `FilesystemBackend` does not hold its lock for a whole rescan (P22 D315, D341)
- [ ] A36 Apply a material blob's render-state overrides, or refuse them at mint (P22 D329)
- [x] A37 (already fixed) `renderer.joint_palette_bytes` sizes the joint buffer (P22 D322)
- [ ] A38 Remaining raw pointers into other classes on the `shared_unit_check` allow list (P22 D329)
- [ ] A39 `asset_mint mint` knows heightmap, hull, collider, instance, script and audio sources (P28 D486, P26 D418)
- [ ] A40 One import per skin for a mesh with two skins; JPEG files stb rejects (libjpeg-turbo fallback) (P22 D337, D338)
- [ ] A41 `model_viewer` plays every skin of a character (P34 D631)
- [ ] A42 Script budgets and sandbox: a long C-library call, `Value` map lookup cost, destructors over a raising Lua call, `pairs` over library views (P27 D449, D477)
- [ ] A43 Script command overlay and `count`/`limit` queries: linear and sort-all costs (P27 D477)
- [ ] A44 Audio backends: COM apartment thread, PipeWire loader globals, retry not blocking the control thread (P26 review)
- [ ] A45 Audio formats: finiteness at mint, `OutOfMemory` instead of abort or `TooShort`, ignored `Seek` failure, strict WAV streaming (P26 review)
- [x] A46 (done 2026-12-24) `MusicPlayer` retried fades keep their order (maintenance D08)
- [ ] A47 A device resize changes every effect's frame count and re-inserts the bus effects (P26 D427)
- [ ] A48 Surfaces: a re-read font set, a failed rebuild reports it, a one-shot clip does not loop in a cross-fade, skeleton replacement (P24 closing)
- [ ] A49 Phase 23 review leftovers: import ticket kept on a failed add, NULL callbacks on rebind, host log callback re-entry, `exit()` with a live engine, handle wrap, string length above `INT_MAX` (P23 D357)
- [ ] A50 GCC Release build stops on GCC-only warnings (two fixed 2026-12-25; the rest are reports from inlined `Vector` code) (P26, maintenance)
- [x] A51 (done 2026-12-25) Bootstrap with GCC fails three `tests/vsebuild` tests (P29)
- [ ] A52 `vsebuild`: kill running commands on a second Ctrl-C; a no-change build under 1 s on the Mac (P29 D513, D536)

## B. Missing tests

- [ ] B1 Fixes of the last two batches: mount removal race, cancelled-load follower, fallback loader key, blob size limit, clip rotation, refill of a damaged column, text field re-add
- [ ] B2 Death tests for the `ENGINE_ASSERT` sites in `KNOWN-ISSUES-untested-aborts.md` (838 of 847), largest groups first: Vulkan and DX12 command lists, render scene, render graph, mesh
- [ ] B3 RHI fault injection: the failed bind-group rebuild, a hung or failing wait during recovery (P5 D77, P8 D111)
- [ ] B4 Device reset: with worker jobs queued, every transform and light compared, `ApplySettings` under TSan, a real `DeviceHost` asset reload (P8, P22 D329)
- [ ] B5 Surfaces: two at once, reset mid-stream, ten reset points, minimize and restore, five-thousand-frame fault sweep (P24 D366, D368, D380)
- [ ] B6 Crash layer: a fault inside the crash library's handler, a crash mid-frame showing gpu, window and frame lines, `OnCrashEvent` allocation count (P7)
- [ ] B7 Wayland: pointer, keyboard, clipboard and drag paths (needs a test compositor seam) (P15)
- [ ] B8 `ImportLevel` hostile cases; `level` and `local_transform` version-1 refusal; the 1e12 refusals; a second re-base (double precision review, P24)
- [ ] B9 Zipper noise and Doppler of live voices; the audio loss soak; a C audio API fuzzer (P26)
- [ ] B10 Temporal anti-aliasing across a render-origin move; Vulkan query-misuse death tests (AA review)
- [ ] B11 `asset_mint pack`, `mint-mesh`, `mint-skeleton`, `mint-script` run through their command lines (P22, P27)
- [ ] B12 Two storage layouts and `FindKeys` edge cases; an unexplained `ETIMEDOUT` path stays untested by design (P19, P20)

## C. Flaky and failing tests to investigate

- [ ] C1 X11 window tests that fail under a desktop session or in the full run (focus, keymap, grab, Create, clipboard, XDND): run them on a private compositor or find the race
- [ ] C2 Jobs: `Throughput scales with participant count` (make it serial or change the check); `ASSERT FAILED: jobs/job.h:103` in `engine_c_runtime` (seen on Windows and CI)
- [ ] C3 `engine_c_runtime` stalls under load on Windows (loader lock at thread exit) (P23 D354, P29 D533)
- [ ] C4 `engine_c_acceptance_scene[_asan]`: injected device loss then `line 795` (Linux and Windows)
- [ ] C5 `engine_c_scene[_asan]` returns 12 once in a while (P23, P26, P31)
- [ ] C6 Crash tests: `find-core.sh` finds no core; `assert_family_test.cpp:498` frame name; TSan stack-overflow report (P7, P26 D443, P27 D477)
- [ ] C7 `script_demo` window tests end early or exit 1; windowed and headless worlds end on different hashes (P27 D475, P31)
- [ ] C8 `renderer_demo_crash_after_reset` ends by a signal instead of the expected abort on Linux (2026-12-21)
- [ ] C9 Net: resolver queue and abandoned-lookup timing, reactor signal and close tests, TSan accept loop (P20)
- [ ] C10 Hostile-script short form stalls beside its soak form; TSan LuaJIT sandbox flake; UBSan line 415 (P27)
- [ ] C11 Timing tests under load: wrappers benchmark, snapshot voice cost (fails in Debug on PC and Mac), `script_bench_check`, child-timeout under TSan
- [ ] C12 TSan CHECK in the scene render test and `rhi_tests_tsan` run whole (P16, P17 D235)
- [ ] C13 `Samples:` docgen tests failing together; the FIFO read that hung 74 minutes (give it a time limit) (Mac)
- [ ] C14 Label or shorten the tests over the 30 s / 60 s bar (GPU and golden tests on full runs; not yet in `KNOWN-ISSUES.md`)

## D. Performance: measure, then decide

- [ ] D1 Spatial: moving objects miss the targets (grid for the physics set, margin), parallel static-tree build, pending removals, static rebuild threshold (P18)
- [ ] D2 Incremental save of 1% random of a million entities misses 0.25 s (see F4) (P19 D265)
- [ ] D3 ECS structural churn and hierarchy propagation slower than the baseline; `SetParent` is O(world) (P17)
- [ ] D4 Physics: island-parallel solve, parallel broad phase, 10,000 awake boxes, scans in `DestroyBody`, `WakeIsland`, `SyncBodies` (P25, container audit)
- [ ] D5 Renderer: bind-group caching, `GetPipeline` scans, dirty-rectangle atlas upload, per-frame instance compose, joint palette sharing, compute pre-skinning (P5, P14, P22, P28)
- [ ] D6 Asset scans: `Replace`/`Unload`, blob cache, settings registry, `asset_mint` references, level mint lookups (container audit D11, P22)
- [ ] D7 UI: `Callback::Invoke` copies, layer sort, `text/layout` allocations, probe `TextRun`s (P15, container audit)
- [ ] D8 D3D12 committed resources against a sub-allocator; draw recording cost (P13 D165, D171)
- [ ] D9 Navigation: off-mesh relink per tile change, crowd jams at goals, per-call query pools, uncompressed tile layers (P30)
- [ ] D10 Asset and network pass conditions never measured: pak read rate, load rate, residency, bulk load, reactor and UDP load figures (P20 D281, P22 D340)
- [ ] D11 Release figures for the debug-only ones: animation, skinning, BC7 encode, script JIT, particle fill with GPU timestamps

## E. Upkeep of the records

- [x] E1 (done 2026-12-24) Remove entries that later work made obsolete: the CMake-era items (targets, `compare-cmake`, `test_phase_script_*`, root `CMakeLists.txt` notes), "no timestamp queries", "file watching not built", `engine_c.h` not formatted
- [x] E2 (done 2026-12-24) Fold the repeated "not built on the PC / Mac" paragraphs into the lists of G and H and delete the ones later full runs covered
- [x] E3 (done 2026-12-24) Reorganise `KNOWN-ISSUES.md`: flaky entries are under "Unverified by a human", deferred items run into the "Phase 15" tail

## F. Decisions for the user

- [ ] F1 Saved entity bytes depend on component registration order: fix a canonical order (a format change)
- [ ] F2 Script table iteration order differs between runs: provide sorted iteration, or keep the documented rule
- [ ] F3 UDP receive budget can end an honest connection; TCP partial frames have no deadline or per-address cap
- [ ] F4 Incremental save missed target: accept, dirty bit, or sub-chunk stamps (P19 D265)
- [ ] F5 Release default of `ENGINE_C_TEST_EXTENSION`; raise the ABI minor version for appended calls (P23, P28, P30)
- [ ] F6 BC decoder: keep truncating or round (the header already says "up to two steps"; confirm closed) (P22 D324)
- [ ] F7 Asset pipeline pass conditions, spatial targets, ECS 4 ms target: confirm or change (P18, P22)
- [ ] F8 Audio backend on Linux (PipeWire with ALSA fallback) is still recorded as a recommendation (P26 D414)
- [ ] F9 `PLAN.md` assumption #11 (a macOS day per phase) and the side-phase rule (P21)
- [ ] F10 Where the rendered spatial demo and the line-pass gate belong (P18 D248)
- [ ] F11 Unreal EULA review before the Unreal import phase
- [ ] F12 `Kenney Future.ttf`: the bundle says CC0, the file's metadata says CC BY-SA 3.0 (P34 D630)
- [ ] F13 (was A5) How a teleport reaches `TransformHistory::Snap`: `transform.translate` goes through `set_position`, so snapping there would stop blending script-driven movement; a separate `teleport` call, or a distance rule (P32 D601)

## G. By hand (Linux, the user)

- [ ] G1 Play the game: movement, aiming, walls cut by the camera, fights and balance, doors, mouse look, both views, ceiling in first person, F5/F9 and menus (P34; Day 641 task 1)
- [ ] G2 The game window: fullscreen, resize, minimize, focus loss, on the desktop compositor and X11 (P34 D641)
- [ ] G3 Listen to the game, watch its particles and damage feedback; test `scripts/package-game.sh` on another machine (P34)
- [ ] G4 Watch the demos: `script_demo`, `model_viewer` with mouse and keys, navigation demo, terrain seams and layer blend, unlit and converted materials
- [ ] G5 `ui_demo` and renderer at 2x scale, a scaled X11 desktop, a real X11 session; drag and drop with a file manager
- [ ] G6 `crash-report.sh` with Breakpad symbols; stop at the faulting instruction under `gdb` (needs `dump_syms`, `minidump-stackwalk`)
- [ ] G7 `fr`/`de` layouts on a live X server; window tests skipped on a really locked session

## H. Windows PC

- [ ] H1 Full suite, plain and asan, both compilers, unity on and off, since the last closing runs (covers every "not built on the PC" entry: maintenance series, double precision hashes, Phases 26, 29-34)
- [ ] H2 Window tests and `Resets in a loop on a real device` on real hardware (it froze the PC once: run it alone, with that risk accepted) (P25 D410, AA)
- [ ] H3 `vsebuild` leftovers: `bootstrap.ps1`, install layout and `vsebuild vscode`, `types_tests_portable`, shared-library tests, `debug_no_network_*` forms
- [ ] H4 By hand: keyboard, AltGr, dead keys, window dragging, fullscreen, the demos' F keys, a dump in WinDbg, WER LocalDumps (needs administrator)
- [ ] H5 Intermittents seen only there: `D3D12CreateDevice` device-removed, stack-overflow report cut off, handle drift on WARP
- [ ] H6 Not set up there: long paths, symbolic links (Developer Mode), D3D12 validation message 527 in `ui_demo`

## I. Mac

- [ ] I1 Plain suite since the last runs, both architectures (covers every "not built on macOS" entry: maintenance series, hashes, Phases 26, 29-34)
- [ ] I2 Window tests with the console unlocked; Cocoa checks by hand: drag to Finder, Cmd-Q, close button, move between screens, US layout
- [ ] I3 Failing there: four CoreAudio device tests, `test_phase_labels` on a plain-only tree, x86-64 tests that start arm64 tools, Rosetta crash tests
- [ ] I4 MSAA 4x Metal pipeline archive does not serialize (P33 D623)
- [ ] I6 Duplicate-library link warnings on test targets: check whether `vsebuild` still has them (P21 D293)
- [ ] I5 Sanitizers have been skipped by the user's rule; revisit when the slowdown is understood

## J. Hardware or services not available

- [ ] J1 HDR display (scRGB, HDR10 needs a 10-bit RHI format first)
- [ ] J2 A second GPU vendor for golden images, mip rules, particle and BC bit equality; two Vulkan adapters for a GPU switch
- [ ] J3 AArch64: debug-break, fault injection, stack traces, golden hashes, audio hashes on a Linux or arm64 machine
- [ ] J4 A new Mac: the `.metallib` minting route, loading on other macOS versions, an eGPU removal, discrete-GPU managed storage
- [ ] J5 `dxc` on Linux for DXIL (the packaged one aborts)

## K. Planned or deferred features (not defects)

- [ ] K1 Rendering: shadows, sky gradient, orthographic cameras, per-tile light lists, GPU culling, aliasing of transient memory, occlusion and emissive maps, refraction particles, lit mesh particles
- [ ] K2 Text and UI: complex shaping, atlas eviction, IME composition on three systems, file dialogs and docking, menu icons, drag between lists
- [ ] K3 Platform: gamepad and action mapping, lifecycle events, memory-mapped files, Windows ARM64, cross-building from one machine
- [ ] K4 Settings: remote and live reload, list values, migration tool
- [ ] K5 Net and database: QUIC and TLS (deferred by the user), a network `Store`, replication interest slot
- [ ] K6 Levels and storage: terrain and instance references in levels, saved instanced meshes, material resources for C API instances, collider assets through `resource_add`, physics state in saves, `PMAT`
- [ ] K7 Scripts: `event.call`, `wait_all`/`wait_any`, saved coroutines, multi-tick tasks, `script_unload`, loading bytecode, external debugger adapter
- [ ] K8 Audio: diffraction, front-back filtering, occlusion and device selection in the C API
- [ ] K9 Navigation: meshes and levels as bake input, obstacles in the C API, scripted demo walkers, debug panel
- [ ] K10 Game: crowd snapshot, saving effects and sounds, more than one save slot, Windows and macOS packages, prefab spawn in the engine
- [ ] K11 Release notices file with the FreeType credit line; FreeType's optimized size (before the first release)
