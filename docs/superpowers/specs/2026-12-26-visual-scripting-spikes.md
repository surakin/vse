# Spikes: visual scripting

The three spikes the design asks for before the day files (`2026-12-26-visual-scripting-design.md`, "Spikes before the day files"). Done 2026-12-26 on Linux x86-64 in a throwaway clone; **no project code changed**. The clone's changes to `engine/script` (172 lines) and the three programs are kept beside this file, in `2026-12-26-visual-scripting-spikes/`, with their outputs.

Machine: a cloud container, 4 virtual processors (Intel Xeon, 2.3 GHz), glibc 2.39, a release build (`vsebuild configure linux --build-type=Release`), Clang 18.1.3 and GCC 13.3.0. It is slower than the machine the guides' numbers come from, so the times below compare with each other, not with the guides.

**Result: none of the three failed. The design stands, with the five changes at the end.**

## Spike 1: do Lua and C++ agree to the bit

23 small computations, each over 65,536 inputs of mixed size (small, large, whole, near zero), run in a LuaJIT state with the JIT off, in one with it on (119 traces compiled), and in C++; the results compared by bit pattern. Output: `spike-1-output.txt`.

| Computation | Lua against C++ |
|---|---|
| `+ - * /` and a chain of them | equal, interpreter and JIT |
| `math.floor`, `ceil`, `sqrt` | equal |
| `math.sin`, `cos`, `tan`, `exp`, `log`, `atan2`, `fmod`, `pow` against the `lang/scalar.h` wrappers | equal (one libm on one machine; another machine was not tried) |
| `x % y` | equal to `x - Floor(x / y) * y`; **not** `Fmod` (42,529 of 65,536 differ) |
| `x ^ y` | equal to `Pow(x, y)` |
| `x ^ 3` | equal to `Pow(x, 3)`; **not** `x * x * x` (14,273 differ) |
| `x ^ 2` | **the interpreter and the JIT disagree with each other: 43 of 65,536 results differ in the last bit.** Once compiled, the JIT's results equal `x * x`; the interpreter's differ from it in 44 |
| `tostring(x)` against `"%.14g"` | equal, all 65,536 |

- **Clang and GCC give the same C++ results**: one digest over all of them, `0e158bbe4bce938b`, from both builds.
- **The `x ^ 2` result is about the engine as it is today**, not only this project: `docs/guide/scripting.md` ("JIT or interpreter") says every script gives the same results in every mode. Recorded in `KNOWN-ISSUES.md`.
- **A whole float crosses the script boundary as an integer**, so the sign of a zero is lost there (`-0` comes back as `0`). The comparison treats the two zeros as equal.
- **`num.*` is small today**: `clamp`, `lerp`, `sqrt`, `sign`, `smoothstep`, `approach` (`docs/reference/script-api.md`). There is no binding for `sin`, `cos`, `pow`, `floor`, a modulo, or a number as text.
- By reading, not measured: many bindings take `f32` (`num.clamp`, `vec3.*`) and `random.float` returns one, so a graph float is narrowed at those pins; both targets narrow in the same registry code only if the C++ target calls through it, or casts the same way.

**Not tried:** another machine or another libm, Windows, macOS, integers beyond ±2^53, text operations, vectors and quaternions.

## Spike 2: a C++ behavior in the partitions

The clone's runtime got a hook (`runtime-hooks.patch.txt`): a behavior registered by name with C++ callbacks, found by `ScriptComponent::behavior` like any other, called by the partition's job in the same loop and order as the Lua instances, with the same `PartitionContext`. A callback that waits is a C++20 coroutine (`jobs/coroutine.h`) whose handle goes into the partition's wait list. Three behaviors were written twice, in Lua and in C++ as a generator would emit them. Outputs: `spike-2-output-clang.txt`, `spike-2-output-gcc.txt`.

**World hashes**, 6,000 entities, at 1, 2, 4 and 16 threads, for a world that is all Lua, all C++, and mixed (every third entity C++):

| Behavior | Result |
|---|---|
| A read, two component writes, a transform write and two `random.int` draws per update, 5 ticks | **all twelve hashes equal** |
| A coroutine that waits 0.25 s in a loop and writes a component, 40 ticks | **all twelve equal** |
| The same with a `random.int` after each wait | **Lua, C++ and mixed give three different hashes** (each the same at every thread count) |
| The same, with the stream of a resumed wait seeded from the instance's own count of waits | **all twelve equal** |

**Found:**

1. **The random stream after a wait depends on the backend.** `ScriptRuntime` seeds a resumed wait from the coroutine id the backend returned, and LuaJIT's id is a counter of every call made into the partition's state (`engine/script/luajit/luajit_backend.cpp`, `next_id_++`). A C++ behavior makes no such calls, so it cannot give the same number, and moving one behavior to C++ shifts the ids, and so the random numbers, of the Lua behaviors that share its partition. Seeding from something the runtime owns (here: how many waits the instance has made) removes the difference. That changes the numbers today's scripts draw after a wait, so tests that commit such hashes would change; which ones was not checked.
2. **The binding functions cannot be called from other code.** They are in anonymous namespaces (`TransformPosition`, `ComponentGet`, `RandomInt`, ...); the spike added exported wrappers for five. The C++ target needs them declared in headers, or it calls through the registry.
3. **The registry is not much slower than a direct call.** Below, two calls through the registry with `Value` arguments cost about 0.3 to 0.65 µs more than two direct calls.
4. **Coroutine frames and instances come from the heap** in the spike (`operator new`); the real thing needs the partition to own that memory.

**Cost per update**, 100,000 entities on one thread, the tick's own work and the merge included (Clang / GCC):

| Behavior | Lua (JIT) | C++ |
|---|---|---|
| Counts in its own instance, touches no world | 4,463 / 5,189 ns | 780 / 918 ns |
| Reads its position and writes it back | 9,493 / 9,564 ns | 1,791 / 1,882 ns direct; 2,442 / 2,219 ns through the registry |
| Component read and write as `Value` maps, a transform write, two random draws | 13,831 / 13,404 ns | 3,807 / 3,613 ns |

The first C++ row is close to what the runtime spends per instance whatever it runs (finding it, the context, the random seed, the callback dispatch). C++ is about 3.5 to 5.7 times faster here; the component access still goes through `Value` maps, which a typed path would avoid.

**Not tried:** events and handlers, `wait_event`, tasks started from C++, destroying an entity whose C++ coroutine waits, saving, errors (a fault in compiled code is a crash), a reload of the game library, sanitizers, Windows and macOS.

## Spike 3: a node canvas on the UI module

One widget that draws every node and wire itself on `ui::Canvas`, with pan and zoom, fed through a `ui::Surface` in the test harness (`ui::Harness`), as `renderer_bench --section ui` measures: the CPU side, without a GPU. A node is a shadow, a body, a title bar, a border, 7 pins and 8 labels; a wire is a cubic curve drawn as 20 line segments. Output: `spike-3-output.txt`; picture (the harness's software rasteriser): `spike-3-node-canvas.png`.

- **It works with the UI module as it is**: a drag pans, the wheel zooms about the pointer, a press finds the node under it, through the surface's ordinary events.
- **A usual view is cheap.** 1600 by 900 at zoom 1 shows 35 nodes and 70 wires: 13,000 vertices in **one** draw command, 0.25 to 0.45 ms a frame while panning, also in a graph of 10,000 nodes (what is out of view is skipped by a plain scan).
- **Everything in view is the costly case:**

  | Nodes in view | Frame | Vertices |
  |---|---|---|
  | 270 | 0.8 ms | 54,000 |
  | 832 | 3.0 ms | 168,000 |
  | 2,475 | 10.9 ms | 499,000 |
  | 8,100 | 38 ms | 1,646,000 |

  At those zooms the labels are already left out (under 5 pixels). A graph of thousands of nodes seen whole needs less detail per node (no pins, no shadow, straight wires).
- **Zooming is fine**: a sweep from 0.3 to 2.5 in 120 steps costs 1 ms a frame on average, the worst frame 18 to 22 ms; the glyph atlas grows from about 30 to about 890 glyphs, still one page, nothing refused. Label sizes were rounded to whole pixels.

**Found:**

1. **The canvas has no transform**, so zoom is the widget's own arithmetic, and ordinary child widgets cannot be zoomed. Nodes are therefore drawn by the canvas widget, not built from labels and panels. Editing a value on a node (a constant, a name) needs an answer: a popup editor at normal size over the node is the one that needs nothing new.
2. **A wire's segments are separate boxes** (`DrawLine`), 80 vertices a wire; the joints are not mitred. Not visible at 2 units wide in the picture.

**Not tried:** the GPU side and a real window (no GPU or display here), a scale of 2, dragging nodes and wires, a selection rectangle, the palette, thousands of wires crossing the view.

## What this changes in the design

1. **Numbers.** `+ - * /` are emitted as operators in both targets. **Lua's `^` is never emitted**; a modulo, powers and every math function are bindings both targets call, which means new `num.*` bindings (there is no `sin`, `pow`, `floor` or modulo today), and a binding for a number as text.
2. **The runtime seeds a resumed wait from its own count**, not from the backend's coroutine id. Without it decision 7 (bit-equal targets) cannot hold for any graph that draws a random number after a wait.
3. **The binding functions are declared for generated code**, or the C++ target calls through the registry; the cost difference is small enough that the registry is a fair first version.
4. **The node canvas is one widget that draws its nodes**; editing on a node is a popup. A canvas transform in the UI module would be the alternative, and is a larger change.
5. **Large graphs need levels of detail** when zoomed out.

Open from the spikes, for the day files: a typed component path for C++ (the `Value` maps are most of its remaining cost), who owns coroutine frames, and the same runs on Windows, macOS and a second Linux machine.
