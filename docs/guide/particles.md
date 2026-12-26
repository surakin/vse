# Particles: effects as data

Status: written.

**Audience:** engine programmers who add an effect to a game, and tool authors who write emitter assets. Read [Math](foundation-math.md) first.

The particle module (`engine/particles`, namespace `particles`) is the one place that knows how effects are described. An effect is made of **emitters**: each
says where particles appear, how fast they move, how long they live and how they look as they age. An emitter is plain data, so it can be read from an asset,
built by a host or changed by a script, and it is checked before anything runs. Design and the numbers that chose it:
`docs/superpowers/specs/2026-12-19-particles-design.md`.

## The mental model

Think of an effect in four layers:

1. **The description** (`EmitterDesc`, in an effect asset) is plain data: it never changes while it plays.
2. **The schedule** says, step by step of a fixed clock, how many particles are born. Each gets the next **spawn index**.
3. **The state** of a particle follows from the description, the seed, its spawn index and the steps since its birth. It is kept in a fixed-size **ring buffer**, one per emitter, by whichever **simulator** runs it.
4. **The draw** reads that ring and turns each live particle into a quad, a mesh or a piece of ribbon.

So there is nothing to save and nothing to move: after a device reset or a switch of simulator, the newest steps are computed again (a **replay**).

Tutorials: [Your First Effect](../tutorials/your-first-effect.md), [Fire, Smoke and Sparks](../tutorials/fire-smoke-and-sparks.md), [Rain That Splashes](../tutorials/rain-that-splashes.md), [Which Simulator Runs](../tutorials/which-simulator-runs.md).

## One description, two simulators

The same description runs on the GPU when the device can and on the CPU otherwise (`particles.simulation`, default `auto`). The CPU simulator is the
reference: it is what runs without a GPU and the one whose state has a hash that is equal at any thread count. A particle is a **pure function** of the
description, the emitter's seed, its spawn index and the time, so neither simulator needs to save particles: after a reset or a switch of simulator an emitter is
replayed from its description.

## The parts of the module

- **`EmitterDesc`** and its parts (`ShapeDesc`, `SpawnDesc`, `BurstDesc`, `RangeF`): the numbers of one stream of particles. `Validate()` refuses what is not
  finite, a range with `min` above `max`, a lifetime of zero or less, a capacity above `kMaxEmitterParticles`, a burst of four billion, more bursts than
  `kMaxBursts` and a damaged curve, each by returning `Status::InvalidParam`; it never aborts and never allocates. A description from outside is validated before
  it is used.
- **`Curve`** and **`Gradient`**: piecewise-linear functions of the normalised age (0 at birth, 1 at death), at most `kMaxCurvePoints` and `kMaxGradientStops` long.
  An empty curve is 1 and an empty gradient is white, so a description that sets none leaves the particle as it was born.
- **`Random`**: a counter-based generator. `Random::U32(seed, index, stream)` is a function of its three arguments and has no state, so any thread, a replay and
  the GPU shader get the same bits; `Random::Unit` gives a number in `[0, 1)` from 24 of them, exactly in `f32`.
- **`ParticleHandle`** names a playing emitter and goes stale when the emitter is destroyed; `EmitterId` names an emitter inside an asset.
- **The settings**, `particles.*`, declared with the settings registry (`RegisterParticleSettings`, `ParticleConfigFromSettings`):

| Setting | Default | Meaning |
|---|---|---|
| `particles.simulation` | `auto` | `auto`, `gpu` or `cpu` |
| `particles.enabled` | true | false plays nothing |
| `particles.max_particles` | 1,000,000 | live particles of a world on the GPU simulator |
| `particles.max_particles_cpu` | 100,000 | the same on the CPU simulator |
| `particles.max_trail_points` | 1,000,000 | the most remembered trail positions of a world's emitters (capacity times points, summed) |
| `particles.max_per_emitter` | 100,000 | the most capacity one emitter may have (the particle world enforces it when it creates the emitter) |
| `particles.quality` | `medium` | `low` halves the spawn rates |
| `particles.steps_per_second` | 60 | the fixed step is its inverse |
| `particles.max_steps_per_update` | 4 | a longer frame drops the rest, so a hitch cannot spiral |
| `particles.max_replay_steps` | 600 | the bound of a replay |

## Authoring an emitter

An effect is a text file, `NAME.particles.src`, that `asset_mint bake-particles` turns into a `PRTC` blob (`asset_mint particles-info` lists one, `particles-verify` opens it and checks its hash). The blob is the same bytes for the same source, at any thread count, and a load by asset id gives a checked `ParticleBlobView` (`RegisterParticleLoader` adds the loader to a resource manager).

The source is line oriented: `#` starts a comment, fields are separated by blanks. The `id` line (written by `asset_mint adopt`) comes first, then one block per emitter, each starting with `emitter NAME` (1 to 15 printable characters, distinct in the file; at most 32 emitters). Every line below may appear once unless it says it repeats; what a block leaves out keeps the description's default.

| Line | Meaning |
|---|---|
| `capacity N`, `seed N` | the most live particles; mixed into every random draw |
| `lifetime MIN MAX` | seconds a particle lives |
| `rate R` | particles per second |
| `burst T N [INTERVAL REPEATS]` | repeats: `N` particles at time `T`, repeated `REPEATS` more times every `INTERVAL` |
| `loop on\|off`, `duration S`, `delay S`, `prewarm on\|off` | looping, the loop's length, the start delay, starting as if already run |
| `shape point`, `sphere R`, `hemisphere R`, `box X Y Z`, `disc R [ARC]`, `cone ANGLE R`, `edge HALF`, `mesh` | where particles appear (`mesh`: the surface of a mesh the host gives the emitter); a trailing `surface` puts them on the surface |
| `speed MIN MAX`, `spread RAD`, `spin MIN MAX`, `size MIN MAX`, `rotation MIN MAX` | the start values |
| `colour R G B A [R G B A]` | the start colour, or its low and high ends |
| `space world\|local`, `inherit F`, `offset X Y Z` | whether particles follow the emitter, the share of its velocity they take, where the emitter sits in the effect |
| `size_curve T V`, `speed_curve T V`, `alpha_curve T V` | repeats: one point of a factor over the normalised age; ages increase, at most 16 points |
| `stop T R G B A` | repeats: one stop of the colour factor over the normalised age, not negative, at most 8 |
| `lit on\|off` | lit by the frame's lights (quads only) |
| `trail POINTS SECONDS [WIDTH ALPHA]` | a ribbon behind each particle instead of its square: how many positions (2 to 32), the seconds between them, and the tail's width and alpha as factors (both 0 if left out) |
| `texture ID`, `mesh ID` | the 16-digit hex id of a texture or mesh asset; left out means a plain square or quad |
| `blend alpha\|additive\|premultiplied` | how the particles are drawn over the picture |
| `events birth death collision finished` | the events the emitter raises for the game, any of the four |
| `sub death\|collision CHILD COUNT [PROBABILITY [INHERIT [colour]]]` | where a particle dies or hits, spawn COUNT particles of the emitter CHILD; INHERIT is the part of the particle's velocity they take, `colour` gives them its colour |

A line the parser does not know, a number that is not finite, a repeated line, a point out of order, or a value outside the limits stops the bake with the file name and the line (a value outside the limits is reported at the emitter's line). A link that breaks a rule of sub-emitters (below) stops the bake at its `sub` line.

The blob holds a header, the emitter table (988 bytes each, every size and index checked on open), pools of the distinct curves and gradients (equal ones are stored once) and a checksum of those sections. The textures and meshes an emitter names are the container's dependencies, so a manager loads them with the effect and fails the whole load when one is missing: there is no fallback. Opening a blob never aborts and never sizes an allocation by a number the blob holds; a truncated, flipped or oversized blob is refused by value (`Corrupt`, or `Unsupported` for a type or version this build does not read).

The samples `assets/particles/fire`, `smoke`, `sparks` and `rain` are minted by every build and verified by the tests.

## Simulating on the CPU

`CpuEmitterState` holds one emitter's particles in a `ParticleBuffer`: a ring of the description's capacity, one array per field, allocated once (`CpuEmitterState::Create` refuses an invalid description and returns `Budget` when the memory is not there). The live window is `[first, first + count)` modulo the capacity, in spawn order.

- **A step** (`StepEmitter`) ages every particle, flags the ones whose age reached their lifetime as dead, integrates the others, retires dead particles from the front of the window and spawns the step's new particles at the back. The integration is semi-implicit Euler: the velocity changes first (`gravity * dt`), then the position moves by the velocity times the speed curve times `dt`. After `n` steps a particle that started with speed `v` and fell under gravity `g` is `v*n*dt + g*dt*dt*n*(n+1)/2` away, which is `g*dt*t/2` off the continuous parabola; a test pins the exact sum. A dead particle that has a live one before it stays in the window until the ones before it retire; it is not drawn and not hashed.
- **Fixed steps.** `AdvanceEmitter` takes a frame in nanoseconds, runs the whole steps that are due and keeps the remainder, so the state at a given simulated time is the same at any frame rate. When more than `max_steps_per_update` steps are due the oldest are dropped and counted in `stats.skipped_steps`.
- **The rate** is carried in whole units of 1/65536 of a particle (rounded to the nearest), so no fraction is lost between steps: 10 particles a second at 60 steps a second spawns on every sixth step. A rate that is not a multiple of 1/65536 per second is off by less than that.
- **A full ring** drops the step's spawns, never its oldest particle, and counts them in `stats.dropped`.
- **The state hash** (`StateHash`) covers every live particle's fields bit for bit in spawn order.
- **The look** of a particle (`EvaluateLook`) is its start size and colour times the size curve, the gradient and the alpha curve at its normalised age.

### Emission

- **Shapes.** `SampleShape` gives a new particle's position and direction from the emitter's `ShapeKind` with `+ - * /` and `Sqrt` only. Angles go through `SinCosTurn`, a table of 128 steps per quarter turn with linear interpolation (an error below 2e-5), so every machine and the shader get the same bits. A point in a ball takes the largest of three draws as its radius (an exact cube-root law); a disc takes the square root of one; a cone picks the cosine of its angle uniformly, which is uniform over the solid angle. A shape emits along its outward direction (+y for a box, a disc and an edge); `surface_only` puts the point on the surface (the faces of a box in proportion to their areas, the rim of a disc, the ends of an edge).
- **Spread** deviates the direction within `spread` radians of it, uniformly over that cone's solid angle; a spread of 0 leaves it alone.
- **A mesh surface** (`ShapeKind::Surface`, `shape mesh` in a source) samples the triangles of a mesh by area: `SurfaceSampler::Build` takes the positions and the indices, builds the cumulative area table and refuses a mesh with an index out of range, a position that is not finite, no area or more than a million triangles; `CpuEmitterState::surface` holds it and the particle starts on a triangle, moving along its normal. An emitter without a table emits from its origin. The host builds the table from the mesh it loaded; skinned meshes are not sampled.
- **The schedule** runs in whole steps (times are rounded to the nearest step): nothing spawns during `start_delay`; the rate and the bursts run for `duration`, then stop (a non-looping emitter) or start the loop again. A burst spawns its `count` in one step at its `time`, and `repeats` more times every `interval`. A burst's `time` is below the loop's `duration` (a description with a later one is refused). Bursts that do not fit in the ring are dropped like any spawn, and a frame longer than `max_steps_per_update` steps loses the spawns of the steps it drops, bursts included.
- **Prewarm** (`PrewarmEmitter`) runs an emitter that has not stepped yet for its longest lifetime (bounded by the caller, `particles.max_replay_steps`) with the delay skipped, so the effect is settled on the first frame; the result is what running those steps by hand gives.
- **Space.** A world-space particle starts at `StepParams::emitter_position` and takes `inherit_velocity` of `emitter_velocity`; a local-space particle starts in the emitter's frame, ignores the velocity and moves with the emitter when it is drawn. The inherited velocity is part of the particle's velocity, so the speed curve scales it too.

### Forces and noise

An emitter lists up to eight forces (`force` lines in a source). A step ages the particles, then applies each force **in the order listed** to every live particle's velocity, then moves them; the kind of a force is decided once per force, not per particle. All of it is `+ - * /` and `Sqrt`.

| Force | Does |
|---|---|
| `gravity X Y Z` | adds `vector * strength` metres per second squared |
| `drag LIN [QUAD]` | the velocity loses `(LIN + QUAD * speed) * dt` of itself per step, **at most all of it**: a large coefficient stops a particle and never reverses it, so any coefficient is stable |
| `wind X Y Z COUPLING [GUST [HZ]]` | pulls the velocity towards the air's velocity at COUPLING per second (capped at 1 per step); GUST is the fraction the air's speed swings by at HZ gusts a second |
| `attractor X Y Z STRENGTH RADIUS` | accelerates towards the point, fading as `radius^2 / (radius^2 + distance^2)`; a negative strength repels; the point itself is finite |
| `radial X Y Z STRENGTH RADIUS` | accelerates away from the point, falling linearly to 0 at RADIUS |
| `vortex AX AY AZ X Y Z SPEED RADIUS RATE` | pulls the velocity across the axis through the point towards a swirl of SPEED metres per second at RATE per second, fading over RADIUS; the velocity along the axis is left alone, so the speed across it stays within the larger of SPEED and what the particle had, and the radius grows no faster than that |
| `noise AMPLITUDE FREQUENCY [SX SY SZ]` | a curl-noise acceleration: the curl of three value-noise potentials (the lattice values are the random hash of the lattice point, no table), by central differences, so the field has almost no divergence and the particles swirl without gathering; each component is within about 6 times the amplitude; the field scrolls along (SX, SY, SZ) lattice units per second |

The centre of an attractor, radial force or vortex is relative to the emitter: a world-space emitter's particles feel it where the emitter is, a local one's in its own frame. A drag or a wind with a negative strength is refused (it would add energy); gravity, an attractor and a radial force may be negative. The stepper's own `StepParams::gravity` is applied before the listed forces. Besides the size, speed and alpha curves, `rotation_curve` is a factor on the rotation rate and `size_y_curve` a further factor on the height of the quad (the aspect); a particle's colour is its start colour times the gradient at its normalised age. Curl noise is the costly force: 100,000 particles with gravity, drag, wind and noise take about 20 ms a step on one thread in an optimized build, against 0.5 ms for the same without noise, so a CPU emitter that needs noise keeps its capacity small.

## The world of emitters

`ParticleWorld` holds the emitters of a scene on the CPU simulator and steps them together. `Create` checks the description and the budgets (the capacity against `particles.max_per_emitter`, the capacities together against four times `particles.max_particles_cpu`, at most 65,536 emitters) before it allocates anything, and gives a generational `ParticleHandle`; a destroyed handle is stale, even when its slot has been reused (the lowest free slot is). `Play`, `Stop` (live particles finish their lives), `Burst`, `SetTransform` and `SetParameter` (a new description with the same capacity, validated again) return a status and change nothing on a stale handle or bad input.

`Update(frame_nanos)` takes the caller's clock; a frame longer than `particles.max_steps_per_update` steps loses the rest per emitter and counts it. Each emitter's steps are one job, so the hash of the world (`Hash`) is the same at any thread count. The throttle is decided before the steps: emitters are ranked by priority (higher first), then by age, the live particles are added up in that order and every emitter past `particles.max_particles_cpu` drops its spawns for the update, counted in `throttled`. The low quality level halves the spawn rates. The world is owner-thread-only, and the collision worlds it was given must answer from many threads at once.

## Where the particles live on the GPU

`particles_render::GpuParticleBuffer` is one storage buffer per emitter holding the ring: eighteen arrays of one 32-bit value per slot (position, velocity, age, lifetime and its inverse, size, rotation, angular velocity, colour, spawn index, flags), each array the capacity times four bytes rounded up to the device's storage alignment (`GpuParticleLayout`). The slot of a particle is its spawn index modulo the capacity. Creation refuses a capacity above `particles.max_per_emitter` and an allocation the device refuses, by value.

The CPU tells the shader what to spawn each step through a `SpawnRecord` of twelve words in the per-frame uniform ring: the first spawn index and the count, the seed, the step's time, and the live window. A few dozen bytes per emitter and step go to the device, never particles. The window is tracked by the CPU alone: a group of spawns leaves it when the longest lifetime has passed, so a particle that died sooner stays in it (drawn with size 0) and the ring may drop a spawn a little sooner than the CPU simulator would; drops are counted.

The reset rule: the buffer never holds the only copy of anything. A particle is a function of the description, the seed, its index and the time, so the CPU keeps the seed and the schedule of spawns. A device reset releases the buffer and `Recreate` allocates it again, empty, with `NeedsReplay` set while the window is not empty; the particles are then regenerated by replaying the schedule. Nothing is read back from the device.

## The simulation on the GPU

`particles_render::GpuParticleSimulator` runs one fixed step of one emitter as one compute dispatch (`particles_sim.comp`, 64 threads per group, one thread per index of the live window). A thread whose index is in the step's spawn range makes the particle; any other thread ages and moves its particle. Every particle is independent, so there are no atomics on particle data and the same scene gives the same bytes twice on one device.

The shader is the CPU reference written again: the random source, the shape sampling, the spread, the sine table, the seven forces (the curl noise included) and the speed and rotation curves, with the operations in the same order. On Vulkan and Direct3D 12 it is minted with `-fp-mode precise` (no fused multiply-add; the Metal output needs the equivalent switch before it makes the same claim), and a scene whose steps are made of `+ - *` only (a wind, a drag, a gravity, the shapes without a root) is equal to the CPU's bits. A scene with a square root or a division (a cone, a sphere, noise, a vortex, the curves) agrees within 1e-4 m and 1e-4 m/s, which is also the bound across vendors.

What the GPU does not simulate: an emitter with a mesh-surface shape stays on the CPU (`MakeGpuSimParams` returns `Unsupported`; so does an analytic set with more than eight solids of a kind). The collision mode `World` is simulated on the GPU only against a height field the host gives (below); the physics world's bodies stay on the CPU.

What a collision mode can hit:

| Mode | CPU simulator | GPU simulator |
|---|---|---|
| `Off` | nothing | nothing |
| `Planes` | the analytic set (planes, balls, boxes; 64 of each) | the same set, the same code, up to 8 of each |
| `World` | the set and the physics world | not supported: the emitter runs on the CPU |

A hit on the GPU kills, bounces or sticks the particle by the same rules as on the CPU, including the kill of an answer that is not a number; the CPU's statistics (hits, kills) are not kept on the GPU. The GPU copies the analytic set when its parameters are made: a solid added afterwards is seen by the CPU simulator and not by the GPU one until the parameters are made again.

The schedule of spawns (the rate, the bursts, the throttle) runs on the CPU and feeds `PlanStep`. The pass reads its description from a small storage buffer (`GpuSimParams`), kept on the CPU and uploaded again after a reset; the spawn record and the stepper's inputs go as push constants. The simulator sits at the lowest reset tier so that the buffers' bind groups are released before its layout and made after it.

## Drawing order

An emitter has a sort mode (`particles::SortMode`): `None` for additive looks, `Distance` for alpha blending (the farthest first), `OldestFirst` and `YoungestFirst` (the ring's own order, forwards or backwards, free). The mode is an option of the draw and is not stored in an effect's blob; `ParticlePass` applies it (see "Drawing").

`particles::SortParticles` is the CPU sort: a stable radix sort on an integer key made from the particle's depth along the view direction (`SortKeyOfDepth`; a depth that is not finite sorts last, and a zero of either sign is one depth), so equal depths keep the spawn order and the result is the same on every run. `GpuParticleSort` is the GPU sort: a bitonic sort of (key, spawn index) pairs over a power-of-two padding of the window, on a key buffer and an index buffer, never on the particle data; a reader takes the particle at slot `index % capacity` for each sorted index, and the dead ones sort to the end. The keys are made with the CPU's operations in the CPU's order and the spawn index breaks ties, so the GPU's order equals the CPU's exactly. The sort buffers hold nothing between frames and are made again on a reset.

Measured on the development machine (a debug build with validation on, from submit to idle, best of 20): 4,096 keys 0.16 ms, 16,384 keys 0.21 ms, 65,536 keys 0.35 ms, 262,144 keys 1.1 ms. Most of the small sizes is the dispatch count (one per merge step: 171 at 262,144 keys); a sort every frame is affordable up to a few tens of thousands of blended particles per emitter, and an additive look needs none.

The rule for emitters: they are drawn in a fixed order, by priority and then by creation order, and are not interleaved: the particles of one emitter are in front of or behind those of another as a whole. Two looks that must interleave (smoke and sparks that cross) belong in one emitter.

## Drawing

`ParticlePass` draws the particles of the frame's emitters after the lighting and the sky and before the tone map. It adds into the light accumulation target (blending in linear HDR) and tests against the G-buffer's depth without writing it, so a particle behind a wall is hidden and a later pass still sees the scene's depth. The test is the fragment shader's: the render graph has no read-only depth attachment, so the pass reads the depth as a sampled texture and discards a pixel whose particle is farther than the scene (the same rule as a `LessEqual` depth test). A host that owns the pass declares it from the scene frame's `after_lighting` hook (`SceneFrameCompose`), which hands over the G-buffer targets and the accumulation target; a host with its own graph calls `Prepare` and `AddToGraph` itself. Leaving the pass out leaves the frame as it was.

Every emitter is one `ParticleDraw`: its description (the size, aspect, alpha and colour curves are applied in the vertex shader, as `EvaluateLook` does on the CPU), a blend mode (`Alpha`, `Additive`, `Premultiplied`) and exactly one source: the GPU simulator's ring with the latest step's record, or the CPU simulator's particles. One vertex shader draws both. It draws six vertices per particle with no vertex buffer, pulls the particle from a storage buffer in the ring's layout, turns the square by the particle's rotation about the view axis and places it with the camera's right and up vectors; a dead particle becomes a degenerate square. A CPU emitter's live particles are put in drawing order and written into a per-frame upload buffer in the same layout (72 bytes a particle: the whole layout, not only what the shader reads), three buffers used in turn; a GPU emitter is drawn from its ring with no copy. An emitter's offsets travel in push constants, never through the instance base (Direct3D 12 has none).

The order is `DefaultSortMode(blend)` unless the draw says otherwise: back to front for `Alpha` and `Premultiplied` (the GPU sort of the emitter when it has one, else the ring's order; the CPU sort for a CPU emitter), none for `Additive`. Emitters are drawn by priority (lowest first), then in the order they are given, one after the other; the particles of two emitters are never interleaved. The pass takes at most 32 emitters a frame and counts what it leaves out. `Stats` reports the draws, the quads submitted, the emitters sorted and the bytes the CPU wrote for the GPU, for the overlay.

A `ParticleDraw` also carries the emitter's `look` and its sprite texture, described in the next section.

A GPU emitter's ring must be in a known state: `ParticleDraw::ring_state` points at the owner's record of it, and the pass moves the ring to `ShaderRead` and writes that back, so the next simulation step starts from the right state. After a device reset the pass makes its pipelines and buffers again; nothing it holds is the only copy.

Measured on the development machine (debug build, validation on, a whole 1080p frame from submit to idle, best of 10, one-square-metre-at-a-time layers that each cover the picture): a frame with no particles takes 0.53 ms, and the pass adds 0.06 ms for one layer, 0.5 ms for ten and 5.2 ms for one hundred, additive and alpha alike (about 0.05 ms for each full-screen layer, 40 gigapixels a second).

## Looks

`particles::LookDesc` (a field of an effect's emitter entry, `EmitterEntry::look`, and of a `ParticleDraw`) says how the quad is drawn beyond the curves of the description. The defaults draw a plain white square facing the camera, as before. The source file lines are `flipbook`, `soft`, `align`, `stretch`, `tint` and `intensity` (`asset_mint`'s particle source).

| Field | Meaning |
|---|---|
| `flipbook` | `columns` by `rows` frames in the sprite texture, counted row by row from the top left; the frame is `floor(t * cycles * frames)` modulo the frame count for the normalised age `t`, and the last frame holds at the end (`FlipbookAt` is the exact function, the shader does the same arithmetic). `blend` mixes the frame with the next by the fraction of the frame passed; after the last cycle there is no next. |
| `soft_distance` | Metres over which a particle fades in from the surface behind it: the alpha is multiplied by `saturate((scene distance - particle distance) / soft_distance)`, zero where the particle touches the surface and one at the distance. 0 is a hard edge. The distances are along the view direction of a perspective camera (the pass needs the projection's near and far planes, which `MakeParticleView` takes from the camera). |
| `alignment` | `Camera` faces the camera and turns by the particle's rotation about the view axis; `Horizontal` lies in the world's horizontal plane, turned about the vertical axis; `Vertical` stands upright and turns about the vertical axis to face the camera (no rotation); `Velocity` runs its long side along the velocity's projection on the view plane (no rotation). |
| `stretch`, `stretch_limit` | With `Velocity`: the long side is `1 + stretch * speed` times the size, never more than `stretch_limit` times (at least 1). A particle at rest, or moving along the view axis, keeps an upward long side. |
| `tint`, `intensity` | The colour is multiplied by the tint and the intensity after the gradient; above 1 it is brighter than white, for emissive effects. |

The sprite texture is a `GpuTexture` the draw holds a shared pointer to; the pass reads its current handle each frame, so a reset that makes it again is followed. A draw with no texture, or one that is not loaded, draws white. The texture is sampled with linear filtering and clamped edges: leave a margin of transparent pixels around a frame that must not bleed into its neighbour. The colour of a sprite multiplies the particle's: for `Alpha` the colour is the texel's and the alpha the texel's times the particle's; for `Additive` and `Premultiplied` the colour is also scaled by the texel's alpha. A blob stores the look in its emitter record (the container's type version changed with it, so an older blob is refused by value).

Refraction and distortion are not part of the look.

## Mesh particles

An emitter whose draw carries a `mesh` (`ParticleDraw::mesh`, a `GpuMeshPtr`; the effect blob names it as the emitter's mesh asset) draws that mesh for every particle instead of a square, in one instanced indexed draw of `particle_mesh.vert`. It is the same pass, the same two simulators, the same look, blend modes, order and priority: the vertex shader reads the particle from the same storage buffer and takes the mesh's position and uv from its own vertex buffer.

- **Placement.** The mesh is scaled by the particle's size times the size curve (its height also by the aspect curve) and moved to the particle's position. The rotation turns it about the world's vertical axis, for the `Camera`, `Horizontal` and `Vertical` alignments alike: a mesh is not a billboard, so it stands upright. With the `Velocity` alignment its +Z axis points along the velocity (along +Z when the particle is at rest) and the rotation spins it about that axis; `stretch` and `stretch_limit` grow it along that axis as they grow a square's long side.
- **Colour and texture.** The mesh is unlit: its colour is the particle's colour through the look (gradient, alpha curve, tint, intensity) and the blend mode, multiplied by the sprite texture sampled at the mesh's uv inside the flipbook frame. A mesh without a texture draws in the particle's colour alone. Soft particles fade a mesh against the scene behind it, as they fade a square.
- **Order.** The pass has no depth buffer of its own (the scene's depth is only read), so the meshes of one emitter are drawn in the order of the sort with back faces culled. That is right for convex shapes that do not pass through each other (cubes, spheres, rocks, shards); a concave mesh, or meshes that interpenetrate, show the order's errors. Additive meshes need no order.
- **What a mesh must be.** A triangle list in a vertex layout with a position (`Float3`, location 0) and a uv (`Float2`, location 3) in binding 0, as the standard layout and the colour layout have; not skinned. A mesh that is not valid, not ready, a strip or skinned skips the draw and is counted in `skipped`. The host prepares the mesh as it does for the G-buffer (`GpuMesh::RecordPrepare` in a list before the pass, `MarkReady` after the submit); a mesh that is not ready is skipped, so two emitters may share one mesh and the barriers are recorded once.
- **Cost.** One draw per emitter, as for squares; the pass builds three pipelines (the blend modes) for each distinct vertex stride and attribute offsets of the meshes it is given, at most eight such layouts, and builds them again after a reset. `ParticleFrameStats::mesh_draws` counts the emitters drawn as meshes.

## Ribbon trails

An emitter with `EmitterDesc::trail.points` above 0 (2 to 32; `trail 16 0.05` in a source) draws a ribbon behind each particle instead of its square.

- **History.** Each particle counts the steps it has run and, every `trail.step` seconds of them (a whole number of simulation steps, at least one), remembers its position in a ring of `points` entries, beginning with where it was born. Both simulators keep it, after the collision, so a ribbon follows a bounce; a stuck particle goes on sampling, so its tail closes up on it. The history is replayed with the particles after a device reset or a switch of simulator, and the state hash covers it. A GPU buffer takes the trail in `GpuParticleBufferConfig::trail`; a draw whose buffer holds another number of positions than the description is skipped.
- **Shape.** The ribbon runs from the particle back through the positions, turned to face the camera about its own direction. Its width is the particle's size through the size curve, scaled towards the oldest end by the look's `trail_tail_width`, and its alpha is scaled by `trail_tail_alpha` (both default 0: it tapers and fades out). The texture's u runs across and v from the particle to the tail, inside the flipbook frame of the particle's age. The alignment, the stretch, the rotation and the aspect curve do not apply.
- **Limits.** A trail cannot be combined with a mesh. A world allows `particles.max_trail_points` remembered positions (capacity times points, summed over its emitters); `SetParameter` cannot change an emitter's trail.
- **Cost.** `points` segments (6 vertices each) per particle, and `1 + 3 * points` further 32-bit values per slot of storage. `ParticleFrameStats::trail_draws` counts the emitters drawn as ribbons.

## Lit and emissive particles

**Emissive** needs no switch: `intensity` above 1 (with `tint`) writes light brighter than white into the frame's light target, and the tone map clips the strong channels and keeps the weaker ones, so a flame's middle is white-hot and its edge keeps its hue.

**Lit** (`LookDesc::lit`, `lit on`) makes each square behave as a ball of its size: every pixel takes that ball's normal and is lit by `ParticleView::lighting`, an ambient colour, one directional light and up to four point lights, with the light wrapped a little past the terminator so that thin smoke is not black. The default lighting is white ambient alone, under which a lit particle looks like an unlit one. `MakeParticleLighting(scene, eye)` takes the scene's summed ambient lights, its first directional light and the point lights nearest the eye; it leaves out spot lights and a sky's ambient light (a host with a sky sets `ambient` itself). Meshes and trails are drawn unlit.

**Shadows.** With `renderer.shadows` on, a lit particle drawn over a `SceneFrame` takes the shadow of the place it is in: its centre is compared with the sun's cascades and with the atlas of each of its point lights, so a whole particle is in or out, softened by the shadow's filter. The data comes with the targets the hook is given (`GBufferTargets::shadows`), so a program that draws particles by its own hook does nothing more; a light in a `ParticleLighting` filled by hand has no `slot` and casts no shadow on particles. A particle whose centre is off screen, in a face of a point light the camera cannot see into, is lit. Particles cast no shadow. The lit variant is its own pair of shaders, so unlit particles pay nothing; `ParticleFrameStats::lit_draws` counts the emitters drawn lit.

## Which simulator runs

Give a world a GPU simulator (`particles_render::GpuWorldBackend`, set with `ParticleWorld::SetGpuBackend` before the first emitter) and record its steps once a frame with `Record`, in the command list submitted before the particles are drawn. Each emitter then runs on the GPU when it can and on the CPU when it must. `ParticleWorld::Simulator` and `Reason` say which and why, and `Stats` counts both.

| `SimulatorReason` | The emitter runs on the CPU because |
|---|---|
| `Setting` | `particles.simulation` is `cpu` |
| `NoBackend` | the world was given no GPU simulator |
| `NoCompute` | the device runs no compute shaders (`DeviceCaps::compute`), or takes none of the engine's |
| `SurfaceShape` | it emits from a mesh's surface |
| `WorldCollision` | it collides with the physics world |
| `TooManySolids` | the analytic set holds more solids than the shader takes |
| `AllocationFailed` | the device refused its buffers, or could not make them again after a reset |
| `CollisionSet` | it collides with a set of the world's own making, not an `AnalyticCollision` |

`auto` and `gpu` choose alike; `gpu` also logs each emitter it could not place. The CPU simulator is the reference; the GPU one follows it to the bit in scenes of additions and multiplications and within a small tolerance otherwise.

The GPU simulator collides with the set given to `ParticleWorld::SetCollision`, and solids added to it are seen at the next update. `SetParameter` changes a GPU emitter where it is, without a replay. Each simulator has its own budget (`particles.max_particles`, `particles.max_particles_cpu`).

**Switching and reset.** The world keeps each emitter's recent steps (spawn counts, gravity, position and velocity), as many as the longest lifetime needs and at most `particles.max_replay_steps` (600, ten seconds at 60 steps a second). `ParticleWorld::ApplyConfig` moves the emitters to the simulator the new settings choose by running those steps again, and the same happens after a device reset: the particles continue where they were, with the same spawn indices. A particle older than the history is lost, and if no `Record` takes the planned steps for longer than the history, the particles are replayed from it. Moving to the CPU replays on the calling thread, so with many particles it is a visible pause. The step rate and the replay bound are fixed when the world is made. A GPU emitter's particles are not read back: `State` gives its schedule and counters only, and `Hash` covers no more for it. The depth image is not used by emitters run this way.

## Sub-emitters and events

An effect is made of emitters that cause emitters: a spark that lands makes a splash, a shell bursts where it dies.

```
emitter drops
  rate 100
  collide planes kill
  sub collision splash 3 1 0.2 colour
emitter splash
  rate 0
  speed 1 2
  events birth
```

A child has no schedule (no rate, no bursts), one parent, and the links form no cycle and no chain of more than three emitters. It steps with its parent, so its own time scale is not used. `ParticleWorld::Parent` says whose sub-emitter an emitter is. In code the same is `ParticleWorld::Link`; `ParticleSystem` links the emitters of an effect itself.

On the CPU the parent's deaths and hits of a step spawn in the child in the same step, in the parent's order, and a full ring drops the newest. On the GPU the parent notes them in a list that a second pass reads with an indirect dispatch: the counts match, but which slot a particle takes depends on the order the GPU appended, and a full ring overwrites the oldest. A child has no bursts of its own either (`Burst` refuses it), and when its parent is destroyed its particles live out their time. A child is not replayed: after a device reset or a change of simulator it starts empty. A GPU child counts as its whole capacity against the budget while its parent holds particles.

`ParticleWorld::SetEvents` (or the `events` line) chooses what an emitter reports: `Birth`, `Death`, `Collision`, `Finished` (a one-shot that has spawned all it will and emptied). `ParticleWorld::Events` returns them one update later, in emitter order, at most 4096 per update (the oldest are dropped and counted). An emitter that reports events runs on the CPU (`SimulatorReason::Events`), and so do the emitters linked to it (`Linked`).

## Emitters in a world of entities

`ParticleSystem` plays an effect for every entity with a `ParticleEmitter` component and a `WorldTransform`: every emitter of the effect, at its offset, moving with the entity. Make it with the particle world and the resource manager (with `RegisterParticleLoader` done) and call `Update(world, dt)` once a frame; it steps the particle world, so nothing else should. A host with a fixed clock calls `Update(world, dt, nanos)` with the tick's length in whole nanoseconds, so that rounding `dt` loses no step. Register the components with `RegisterParticleComponents` to save them.

- `ParticleEmitter`: the effect's asset id, `seed`, `priority`, `scale` (offsets, shape, speed and size), `time_scale`, `play_on_start`, what the entity's end does (`stop_mode`: `Drain` lets the last particles finish, `Kill` does not), what being out of sight does (`offscreen`), and the distance settings. The system writes `playing` and `age`; both are saved, and a loaded emitter runs its age again (bounded by `particles.max_replay_steps`), so the particles are not stored.
- `ParticleControl`: `Play`, `Stop` or `Burst` once; the system sets it back to `None`. `Play` starts a one-shot from its beginning.
- `ParticleState` and `ParticleBounds` are written by the system. The entity also gets `spatial::SpatialBounds` (unless it has one) in the gameplay set.

An emitter with `remove_when_done` plays its effect once (a looping one runs a single cycle) and has its entity destroyed two updates after every emitter has finished, so that the last events are handled, or when the effect could not be made or was killed out of sight. Scripts drive the same components ([Effects from scripts](scripting.md)). A local-space emitter's particles are drawn around where the emitter is (`ParticleDraw::origin`). An effect minted again and reloaded makes its emitters anew. A missing or refused effect is a status and an event (`Events()`), never a failure of the update. Loading is synchronous. Changing `asset`, `seed`, `scale` or `priority` makes the emitters anew.

**Sight and distance.** `SetView(frustum, eye)` gives the camera; without it everything is in sight and near. An emitter whose box is outside the frustum, or beyond `cull_distance`, is out of sight: it is not listed for drawing, and by `offscreen` it keeps running, sleeps (frozen, then caught up on waking), or is killed after `kill_delay`. `Auto` sleeps a looping effect and keeps a one-shot running. Between `lod_near` and `lod_far` the spawn rate falls to `lod_rate`.

**Drawing.** `Visible()` lists the emitters in sight; `particles_render::CollectParticleDraws` turns them into the particle pass's draws, asking the caller for each emitter's texture and mesh. An entity's rotation turns the emitters' offsets, not their shapes or directions, and GPU emitters drawn this way are not depth sorted.

## Collision

An emitter's `collision` says what its particles hit (`off`, `planes` for the host's analytic set, `world` for that set and the physics world), what happens (`kill`, `bounce` with a restitution and a friction, `stick`), the particle's radius for the test and the share of the lifetime a hit uses up. In a source file: `collide world bounce 0.6 0.1 0.05 0.2`. Only a world-space emitter may collide.

The simulator names no physics type. A step notes the segment each moving particle travelled (lengthened by its radius) and asks the `CollisionWorld` of `StepParams` once per emitter, in one batch; the answers are applied in particle order with `+ - * /` and `Sqrt` only, so the state hash does not depend on the thread count. `AnalyticCollision` holds planes, spheres and boxes (at most 64 of each, validated when added); `particles_physics::PhysicsCollision` casts the segments into a `physics::PhysicsWorld`, terrain included.

A hit moves the particle to the surface plus its radius. A bounce keeps `restitution` of the speed along the normal and `1 - friction` of the rest; a particle already moving away is left alone. A stuck particle stops, stops feeling forces and ages until its lifetime ends. A particle that starts a step inside a solid is killed. The physics world reports a surface met from behind with its normal turned towards the segment, so a particle that is under a height field or a mesh is not known to be inside it: world collision expects particles to start above the surfaces. An answer that is not finite, has a fraction outside 0 to 1 or a normal of the wrong length kills the particle and is counted in `stats.bad_hits`.

### What each simulator can hit

| What | CPU simulator | GPU simulator |
|---|---|---|
| The analytic set (planes, spheres, boxes) | yes, any number (64 of a kind) | yes, up to eight of a kind, a snapshot made with the parameters |
| The physics world's bodies | yes, through `CollisionWorld` | no |
| A height field (the terrain's height texture) | yes, `TerrainCollision` as the `CollisionWorld` | yes, the same texture read in the shader |
| The previous frame's depth image | no | yes, opt in (below) |

The rule for choosing the simulator: an emitter that must hit physics bodies is a CPU emitter. Everything else may take the GPU.

**The height field.** `particles_render::TerrainCollision` reads the terrain's own `R16_UNorm` height texture (the pixels the texture keeps, so a texture made without a registry is refused). The surface is the bilinear interpolation of the samples, `origin.y + range_min + h * (range_max - range_min)`; sample (0, 0) is at the origin the host gives. A segment hits where it goes from above the surface to below it, judged by the heights of its two ends; a segment with an end outside the map hits nothing, and a segment that starts below the surface starts inside and kills. The normal comes from four taps of the height one cell away. The CPU simulator takes the object as `StepParams::world`; the GPU simulator takes its numbers (`TerrainCollision::Collider()`) in `MakeGpuSimParams` and its texture in `GpuParticleBuffer::SetSimulation`, and the shader reads the same texels with the same arithmetic, so the two agree within the same 1e-3 m and 1e-3 m/s as the analytic set. When an emitter hits both the analytic set and the height field, the nearer hit wins and the set wins a tie, on both simulators.

**The depth image.** A GPU emitter may also hit what the camera saw last frame: set `GpuSimParams::depth` (and `depth_thickness`, metres) after making the parameters, and give each step the depth image (`GpuStepInputs::depth`, in the shader-read state) and its camera (`MakeGpuDepthView`). A particle whose step ends just behind the surface at its pixel, by less than the thickness, hits it: the point is the seen surface, the normal comes from the depth of the neighbouring pixels and faces the camera. A particle outside the picture, in front of the surface, behind it by more than the thickness, or over the sky hits nothing, so what is off screen or hidden does not collide; the depth image is the last resort after the analytic set and the height field. It adds a compute-shader texture read per moving particle; on the development machine it lowered the throughput of the step by about 8 per cent (the bench `[.][bench]` "cost of the collision modes" measures it, with the upload and readback of the ring included) against 1 to 3 per cent for the analytic plane and the height field. It is off by default and it is a screen-space approximation: use real colliders where the answer matters.

## Units

Lengths are metres, times are seconds, angles are radians. A colour is linear RGBA and its components may exceed 1 (HDR), which is how an effect glows.

A host of the engine library plays effects through the C API (`particles_*`; [Particles in the engine library](engine-library.md#particles)).

## Seeing what is going on

**Lines.** `particles::DebugDraw` (`particles/particle_debug.h`) appends `spatial::DebugLine` segments for a world: each emitter's spawn shape, a box round its live particles (round all they could reach for a GPU emitter, whose positions the CPU does not have), an upright bar of 1 m whose coloured part is the live count against the capacity, the velocity of a sample of particles (CPU emitters only) and the planes, spheres and boxes they collide with. `ParticleDebugOptions` turns each on and off; the colour says which simulator runs the emitter. The program draws the lines with its line pass.

**Figures.** `GatherStats` takes the figures of a frame from the world, what `Stats()` said a frame earlier and a `ParticleRenderNumbers` the program fills from `GpuWorldBackend::Record` (the steps recorded) and `ParticlePass::Stats()` (draws, sorted emitters and particles, bytes uploaded). `StatsText` writes them as four lines for an overlay drawn with the text renderer.

**Fill rate.** `ParticlePass::SetDebugView(true)` draws every quad as its outline over a sum of how often each pixel is shaded: dim red for once, through yellow to white. Quads the scene hides are counted too, since they are paid for. Meshes and ribbons are drawn as usual.

**The minter.** `asset_mint particles-info EFFECT.blob` lists the emitters with the most particles each can hold as authored and the memory their particles take on either simulator. `asset_mint particles-verify EFFECT.blob [TEXTURE_OR_MESH.blob...]` opens the effect, checks its hash and, when the blobs of its textures and meshes are given, that each one it names is among them, of its kind and whole. Both exit with 0, or 1 for a failure (64 for a wrong command line).


## The demo

`particles_demo` is a night scene on both simulators: a campfire (emissive flames, lit smoke, stretched embers that leave ash), sparks where a ball hits the floor (`--impact`), rain with splashes on the ground (planes) and on a mound (a physics height field, so those emitters run on the CPU), and a glowing orb with a ribbon. `--simulation auto|gpu|cpu` chooses the simulator, `S` switches it while running, `D` shows the overdraw view; `--headless` prints the live counts and the state hash, and `--headless --compare` also runs the scene on the CPU beside the chosen one and reports the farthest any particle outside the sub-emitters is from it (a failure above 1 cm).

On the CPU, 600 steps with `--impact` give the state hash `0xb25288c2c9616447` at 1, 2, 4 and 16 threads, with the live counts `153 99 32 41 1794 1151 342 271 1 1 31` emitter by emitter. The GPU holds the same counts. Its particles are not in the hash, and a sub-emitter's particles differ from run to run in which parent event each one started from.

## Cost

Measured with `particles_bench` in a release build on an AMD Ryzen 9 7950X3D and an NVIDIA GeForce RTX 3060 (driver 620.85.02), Linux, Vulkan. GPU times are wall times of submitting the work and waiting for the device.

One step of ballistic particles (gravity only) in 16 emitters:

| particles | CPU, 1 thread | CPU, 4 threads | CPU, 16 threads | GPU |
|---|---|---|---|---|
| 10,000 | 0.035 ms | 0.021 ms | 0.018 ms | 0.055 ms |
| 100,000 | 0.341 ms | 0.122 ms | 0.063 ms | 0.086 ms |
| 1,000,000 | 3.88 ms | 1.17 ms | 0.77 ms | 0.32 ms |

At 1,000,000 particles that is about 260,000 particles a millisecond on one thread, 1,300,000 on 16 and 3,200,000 on the GPU. An emitter is one job, so threads help only an effect with several emitters.

| Sorting one emitter back to front | CPU | GPU |
|---|---|---|
| 10,000 | 0.06 ms | 0.22 ms |
| 100,000 | 0.69 ms | 0.52 ms |
| 1,000,000 | 6.6 ms | 9.6 ms |

The draw pass at 1920x1080, with every particle covering the whole picture, costs about 0.05 ms a layer: 0.06 ms for 1 layer, 0.49 ms for 10, 4.8 ms for 100. Overdraw, not the particle count, is what to watch.

Switching the simulator of 16 emitters holding 100,000 particles with 2 s of life costs one frame of about 20 ms towards the GPU and 27 ms towards the CPU (one thread): the newest steps are computed again.

A particle takes 69 bytes on the CPU and 72 on the GPU; with a 16-point trail, 265 and 268.

## Troubleshooting

| Symptom | Likely cause |
|---|---|
| nothing appears | the entity has no `WorldTransform`, the asset did not load, `particles.enabled` is false, or nothing draws the world (a `ParticlePass` in the frame) |
| an emitter is on the CPU although the GPU was expected | `ParticleWorld::Reason` says why: the setting, no compute, the physics world, mesh-surface shapes, events read by the game, a link to such an emitter, or a refused allocation |
| fewer particles than expected | the ring is full or the world is over its budget: compare the `dropped` and `throttled` figures of `Stats` |
| a burst at time 0 is missing | the first frame was longer than `particles.max_steps_per_update` steps |
| an effect starts empty after a device reset or a switch | it is a sub-emitter (not replayed), or the world did not `KeepHistory` |
| blended particles of two emitters are in the wrong order | emitters never interleave; put looks that must cross in one emitter, or set the priority |
| the frame rate falls with few particles | overdraw: large quads over each other; turn on the debug view |
