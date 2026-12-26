# Future project — Replication

**Status: a future project, not scheduled (the user, 2026-12-26: "a plan for replication (prioritized by distance) of different data types").** Written from the guides
and headers on 2026-12-26; nothing was built or spiked. It was one line of the feature-parity push (`plans/future/feature-parity.md`) and is now its own project. It takes
the next phase number and the next free day numbers when it is scheduled, and `PLAN.md`'s roadmap and the references to it are updated then. No code is written until the
decisions below are taken and the outline is expanded into day files (`CLAUDE.md`, planning policy).

**The sender is a role, not a program (the user, 2026-12-26: the decisions also extend to "a client acting as a server, for p2p play").** The same module serves the
headless server and a player's game that hosts the world; the host's own player is a viewer that needs no packets.

**Depends on:** Phase 17 (ECS), Phase 18 (spatial), Phase 19 (storage's component registry and identities), Phase 20 (networking). It can be built and tested between two
worlds in one process on `net::SimulatedTransport`; a real server is the dedicated server project (`plans/future/dedicated-server.md`).
**Goal:** one module (`engine/replication`) that sends the state of a world to each connected viewer inside a byte budget, choosing what to send by how far it is from
that viewer and by what kind of data it is, and rebuilds it on the other side.
**Definition of done:** a client world follows a server world of many thousand entities under loss, reordering and a fixed bandwidth; what is near a viewer is fresh and
what is far is late but never wrong for good; every data type has a declared way to travel; the same server state, seed and calls give the same packets.

## What exists (checked 2026-12-26)

- **The encoding, not the logic.** `net/codec.h`: bit packing, ranged integers, quantized floats, vectors, rotations ("smallest three") and angles with the same bits on
  every machine, `WriteDeltaInt` and `WriteDeltaQuantized` against a baseline. The guide says: "There is no replication logic here, only the encoding."
- **Delivery.** `net::Transport`: `Unreliable`, `UnreliableSequenced`, `ReliableOrdered`, `ReliableUnordered` on independent channels; a 1200-byte MTU with
  fragmentation; congestion control; a simulated network with seeded loss, delay and reordering.
- **What a component is made of.** `storage::ComponentRegistry`: a permanent id, a name, a version and fields by pointer to member (integers, floats, `bool`, vectors,
  quaternions, matrices, `Vec3d`, checked enums, bounded strings, fixed arrays, `EntityRef`), with derived and skipped components declared as such.
- **Names that outlive a process.** `storage::EntityKey` (128 bits), `KeyIndex`, references stored as keys and resolved after every entity exists.
- **What changed, coarsely.** `ecs::Changed<T>` and `Added<T>` stamp a chunk (one store per written column per chunk; a stamp says "may have changed", for the whole
  chunk, not which rows), component versions per type, and the removal log of components that ask for it.
- **Places that already know a change when it is made:** scripts write the world only through command buffers merged at the sync point; the C API writes through its
  own setters; a sleeping physics body is not integrated; the transform system stores a matrix only when it differs.
- **What is near.** `engine/spatial`: `Overlap`, `Nearest` and the entity queries over the spatial world, fed by its sync system.
- **A world as of the tick start**, and events that deliver at sync points (the scripting model), plus state hashes to compare two worlds.

## What "prioritized by distance, of different data types" means here (the plan's reading)

- **A viewer** is a connection's point (or points) of interest in the world. Every replicated entity gets, for each viewer, a priority from its distance to that
  viewer, and the priority grows while the entity waits unsent, so nothing starves. Each tick the sender fills that viewer's byte budget from the highest priority down.
- **A data type** is a kind of replicated data with its own rules: how it is encoded, how reliably it travels, how often at most, and how its priority falls with
  distance. The kinds the plan sees:

| Kind | Examples | Proposed travel |
|---|---|---|
| Existence | spawn, destroy, the prefab or archetype of an entity | reliable; sent when the entity enters a viewer's range and when it leaves |
| Fast state | position, rotation, velocity | unreliable, quantized, delta against the last acknowledged state; rate falls with distance |
| Slow state | health, a door's state, a weapon held, a script's fields | sent when changed, until acknowledged; lower rate with distance, never dropped for good |
| Events | a shot, a hit, a sound or particle cue | sent once, with a range beyond which they are not sent at all; reliable or not by declaration |
| Calls | a client's request, a server's command to one client | reliable ordered |
| Large data | terrain edits, an inventory, text | reliable, in pieces, low priority |

  Whether these are the right kinds is decision 2.

## How the sender learns what changed (no comparison in a shipped game)

**The user, 2026-12-26: "Automatic detection of changed data should be the last option since it's the most CPU consuming. We need better methods", then: "I
would go as far as forbidding it for a shipped game."** So the sender never finds changes by comparing replicated values with what it last sent, in a shipped game:
the comparing code is not in that build at all. Every replicated component declares one of the methods 1 to 5 below (the design studies and measures each; none is
built), and comparison exists only as the development check of point 6.

1. **Not state at all.** What happens once is an event, sent once (a shot, a hit, a cue). What the receiver can work out is not sent: a particle effect is a pure
   function of its description, seed and time, so only its start travels; a projectile or a door in motion can travel as its start, its law and a tick.
2. **The writer says so.** The code that changes a replicated value marks it: a setter or `MarkChanged(entity, field)` sets a bit per field. The cost is at the
   write and is paid only for real changes; sending reads the bits and clears them per viewer on acknowledgement.
3. **The choke point says so.** Where writes already pass through one place, that place marks them and the writer does nothing: the merge of the scripts' command
   buffers, the C API's setters, spawn and destroy, the removal log.
4. **The producer's own list.** A system that already knows what it moved hands that list over: physics its awake bodies (a sleeping body is never looked at), the
   transform system the matrices it stored, navigation its moving agents. Fast state of awake bodies is not "detected" at all: it is sent by priority and rate.
5. **Stamps that narrow.** The ECS chunk stamps and component versions cost one store per chunk and can say "nothing here was written"; they select chunks, not rows.
6. **Comparison: a development check only, forbidden in a shipped game.** In development and test builds a verifier compares what was sent with the world and
   fails on a change that no method reported; it is how a forgotten mark is found. It is compiled out of a shipped build, a replicated component cannot declare
   comparison as its method, and a component with none of methods 1 to 5 is refused at registration.

Open in the design: where the bits live (a column beside the component, or a set per world), how they are kept per viewer without a copy per viewer (a change
sequence number per field against each viewer's acknowledged one is the candidate), what a forgotten mark costs (a value that never arrives), and **what "a shipped game" is in the build**: today the build types are `debug`, `release`,
`relwithdebinfo` and `minsizerel` and the only switch of this kind is `ENGINE_DEBUG_CHECKS` (`log/assert.h`); whether the verifier follows that switch or the shipping type of
the build-types project (`plans/future/build-types.md`), and the gate or link check that proves it is absent, are to be settled.

## Authority modes (candidates, to be studied in the design; none chosen)

"Authority" is who decides an entity's state. The plan treats it as a property the module carries per entity (or per world), so that more than one mode can exist.

| Mode | Who decides | Needs from the engine | Known cost or risk |
|---|---|---|---|
| A. One authority | the headless server, or the hosting player, for everything | what this plan already outlines | the host can cheat; the world ends when it leaves |
| B. One authority that moves | as A, and another peer takes over when the host leaves | every peer holds enough state to continue; an election rule | a gap at the hand-over; state the old host never sent is lost |
| C. Ownership per entity | each peer for the entities it owns (its character, what it spawned); ownership can be asked for and handed over | an owner per entity on the wire, a hand-over protocol, rules for an owner that vanishes | each peer can cheat about its own; two owners interacting (a collision) need a rule |
| D. Authority by interaction | as C, but ownership of a physics body goes to whoever touches or moves it, and returns when it rests | C, plus a tie-break and a hand-over inside the physics step | disputes when two peers touch the same body within the latency |
| E. Authority by region | each peer for a part of the space; entities are handed over at the borders | regions from `engine/spatial`, border hand-over, a peer per region at all times | interactions across a border; a region whose peer leaves |
| F. Everyone simulates, inputs only | no one: every peer runs the same deterministic tick on the same inputs, and hashes are compared | a bit-equal tick on every peer; input delay, or save and re-run for late input (rollback) | one differing bit splits the game; the slowest peer sets the pace; late joining needs a whole state |
| G. Checked by the others | an owner as in C, with other peers re-running or bounding what it claims | C, plus the checks and what happens on a disagreement | cost on every peer; only catches what can be checked |

What the engine has for each, as checked 2026-12-26:

- **F** rests on determinism. Built: physics gives equal state hashes on Linux, Windows and macOS on x86-64; navigation's bake and queries use `+ - * /` only; scripts and
  the game's world give the same result at any thread count; `GameWorld::Save` and `StateHash` exist for save, re-run and compare. Not established: equal hashes between
  x86-64 and arm64, and between machines for scripts (LuaJIT) and for the game's whole tick. A spike has to measure those before F is offered.
- **C, D, E, G** need an owner per entity and a hand-over, which nothing has today; D and the collision rule of C reach into `engine/physics`, E into `engine/spatial`.
- **A and B** need only the session layer of the dedicated server plan; B also needs replication to send what a successor needs, not only what a viewer sees.

Questions the study answers: which modes can share one wire format and one declaration per component; whether authority is per world, per entity or per component;
what a mode costs in bytes and latency on the simulated network; which the engine's game would use.

## Decisions for the user, before day files

1. **The model: who has authority.** The user wants several modes of shared authority looked at for peer-to-peer play (2026-12-26: "finding different modes to handle
   shared authority of the game world"). The candidates are in "Authority modes" below; which are built, and whether a game picks one or mixes them, is open.
2. **The data kinds** of the table above, and whether a kind is declared per component or per field.
3. **Where a component says how it replicates:** an extension of `storage::ComponentRegistry`'s field descriptions (one description for saving and sending; proposed, with
   per-field options for quantization, kind and range), or a registry of its own.
4. **Distance.** Plain distance to the viewer, or also direction of view, the entity's size and speed, and an owner bonus (a player's own character first). Whether
   visibility (walls, the physics ray) cuts replication or only lowers priority. Proposed first version: distance, size and owner only.
5. **Identity on the wire:** the 128-bit `EntityKey`, or a short per-connection id mapped to it at spawn (proposed: short ids; 16 bytes per entity per packet is too much).
6. **Prediction, interpolation and lag compensation:** in this project, or a later one. Proposed: interpolation of remote entities here (the client must draw something
   smooth); prediction of the own player and lag compensation as a later project, because they reach into physics and the game's rules.
7. **Scripts.** Whether script fields and script events replicate through the same declarations (the scripting model allows writes only through command buffers at sync
   points, so applying received state has to enter there).
8. **The bandwidth target** per client and the entity count the benchmarks hold it at.

## Rules the design has to keep (from what is built)

- Changes are told, not searched for: comparison against the last sent value is forbidden in a shipped game and exists only as a development check (section above).

- Received bytes are untrusted input: every length, id, range and reference is checked and a bad packet is refused, never trusted (as blobs, saves and scripts are).
- Interest queries go through `engine/spatial`; no private grid in the replication module.
- The sender's choices are deterministic: the same world, viewers, acknowledgements and budget give the same packets at any thread count (ordered merges, as everywhere).
- The module sits above `ecs`, `spatial`, `storage` and `net` and below the programs; physics, scripts and audio reach it through declarations, not includes upward.
- Applying state on a client never writes the world in the middle of a tick.

## Outline (to be expanded into day files, not before)

1. **Design and spikes.** A spec under `docs/superpowers/specs/`, with the study of the authority modes. Spikes: the game's tick hashed on two machines and two
   processors from the same inputs (mode F); bytes per entity per tick for fast state with the existing quantized deltas; the cost of
   priorities for 10,000 entities and 64 viewers on the scheduler; acknowledgement-based baselines over `UnreliableSequenced`; the cost per tick of each
   change method (marks, the command-buffer merge, physics' awake list, chunk stamps), with comparison measured as the figure to beat, on the same 10,000-entity world.
2. **Declarations.** How a component and its fields say their kind, their change method, quantization, rate and range; the checks at registration; generated documentation of what replicates.
3. **Identity and existence.** Wire ids, spawn and destroy, entity references and parents across the wire, the order in which a client makes entities.
4. **Fast state.** Snapshots per viewer, baselines and acknowledgements, quantized deltas, the packet writer inside the byte budget.
5. **Slow state and large data.** The change marks and their sources (writers, choke points, producers' lists), the development-only verifier that finds a missing mark and the check that it is not in a shipped build,
   changed-until-acknowledged fields, pieces of large values, the reliable channels.
6. **Interest and priority.** Viewers, ranges per kind, the priority function of decision 4, starvation tests, entering and leaving range, the per-kind rate limits.
7. **Authority.** The owner per entity, hand-over, a vanished owner, and the modes the user chose from the study; a day file per mode.
8. **Events and calls.** Declared events with a range, calls to and from one client, their checks.
9. **The client side.** Applying state at the sync point, interpolation between received states (`scene::TransformHistory` is the existing blend), entities that leave range.
10. **Scripts and the C API** (decision 7): script-visible replication declarations and events; what a host of `engine_c` sees.
11. **Tools and measurements.** Counters per kind and per viewer, a recorded-traffic view, benchmarks at the target of decision 8, a fuzz of the packet reader, a soak on
    the simulated network at 0 to 30 percent loss.
12. **Closing.** A demo of two worlds in one process and over real sockets, the guide page and tutorial (the closing day, not before), Windows and macOS runs, the
    full-suite run and the phase review.

## Not in this project

Matchmaking, NAT traversal, encryption (assumption #26's deferred decision), voice, replays (a recorded packet stream may make them cheap later), and
anti-cheat beyond checking what is received.

## Notes / open questions

- World streaming (feature-parity push) and interest management ask the same question, "what is near this viewer"; whichever is planned second reuses the first's answer.
- `storage`'s `Merge` load mode replaces the stored components of entities that exist; whether applying a snapshot can share its code is a question for the design spike.
- Instances (`InstanceSet`, `InstanceTree`) are not entities; if their state has to replicate it needs a kind of its own, not one entity per instance.
- Physics' positions are `f64` (`Vec3d`); quantizing them relative to the viewer or to a cell is a design question for fast state.
