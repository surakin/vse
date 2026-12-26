# Future project — Dedicated Server Mode

**Status: a future project, not scheduled (the user, 2026-12-26: "a dedicated server mode. This will run a game world without rendering, accepting remote clients").**
Written from the guides and headers on 2026-12-26; nothing was built or spiked. It takes the next phase number and the next free day numbers when it is scheduled, and
`PLAN.md`'s roadmap and the references to it are updated then. No code is written until the decisions below are taken and the outline is expanded into day files
(`CLAUDE.md`, planning policy).

**The same decisions cover a client acting as the server, for peer-to-peer play (the user, 2026-12-26: "Decisions made here will also extend to a client acting as a
server, for p2p play").** So the server is a role, not only a program: the session layer, the players and input, and the feeding of replication are built once and run
either in the headless program or inside a player's game, which then hosts the world for the other players.

**Depends on:** Phase 20 (networking), Phase 32 (main loop and simulation tick). Clients see the world only through the replication project
(`plans/future/replication.md`); the first two checkpoints below need nothing of it.
**Goal:** a program that runs a game world with no window, no graphics device and no sound output, at a fixed tick, accepts remote clients over the network layer, takes
their input and keeps running without a person at it.
**Definition of done:** the game's server runs on Linux with no display and no GPU; several clients on other machines join, play in one world and leave; the server
survives hostile and vanishing clients, shuts down cleanly on a signal, and its world hash equals a local run given the same inputs.

## What exists (checked 2026-12-26)

- **The loop needs no window.** `loop::MainLoop` knows no window, renderer or system; `sim::Tick` runs the one order of a tick; the clock is fixed ticks.
- **A program can already run without drawing.** `app::Application` has `window = false`, `--headless` and a graphics mode `None` (no device). But the module
  `engine/app` depends on the renderer, the RHI and the platform's window layer (`ARCHITECTURE.md`), so a server built on it links all three.
- **The game is split in a world and a program** (`docs/guide/game.md`): the world takes `PlayerControls` and gives state and `Cue`s, with no window, keyboard or view,
  and gives the same result at any thread count. But `game/game_world.h` includes renderer and RHI headers (its tests give it a null graphics device), and it has one player.
- **Connections exist.** `net::Transport` (UDP with four reliabilities and channels, TCP, the simulated transport), connection caps (`net.max_connections`, per address),
  a cookie handshake against spoofed floods, timeouts and keep-alives.
- **Null devices exist:** the audio `Null` device, `engine/rhi/null`.
- **Determinism:** physics, navigation and scripts give equal state hashes at any thread count, and physics across Linux, Windows and macOS on x86-64.
- **Saving:** `engine/storage` saves and loads a world, also on another thread, to SQLite.
- **Resources over the network:** `asset::ResourceServer` and `asset::NetworkBackend`.

## What is missing

1. A program shape with no window, device or sound in its link, not only in its run.
2. A world with more than one player: input per player, a player joining and leaving a running world.
3. A session layer over `net::Transport`: who is connected, in which state (connecting, loading, playing, leaving), with which player, and the protocol version check.
4. Client input over the network: stamped with ticks, buffered, checked (it is untrusted input), with a rule for late and missing input.
5. Service behaviour: a tick budget and what happens when a tick is late, shutdown on a signal (save, tell the clients, close), a console or command channel, logs and
   counters for an operator, a crash that leaves a dump and a restart that loads the last save.
6. The client side of the same game: connect, load, send input, draw what replication delivers.
7. **Encryption and authentication.** The transports are for trusted networks only (`PLAN.md` assumption #26, deferred by the user on 2026-11-12). A server reachable
   from the internet needs that decision taken first.

## Decisions for the user, before day files

1. **The program's base.** (a) Split `engine/app` so that the loop, settings, jobs and crash set-up are one module and the window and graphics another, and a server
   derives from the first (proposed: the link then proves there is no renderer); (b) keep `app::Application` with `window = false` and no device, and accept that the
   renderer is linked but unused.
2. **Where the server role lives.** Both forms are wanted (the user, 2026-12-26): the headless program, and a player's game hosting. Open: which is built first
   (proposed: the headless program, then the hosting client as the same session layer with one local player), and whether the headless program is a separate executable
   or the game's own with an option.
3. **Trust.** LAN and trusted networks only until encryption is decided, or the encryption decision of assumption #26 reopened as the first step.
4. **Platforms.** Linux first (the rule). Whether Windows and macOS servers are in the definition of done.
5. **Scale target:** clients per world and worlds per process (one, or several worlds in one process sharing the job scheduler). It sets the session layer's shape and
   the benchmarks.
6. **Persistence:** whether a server's world is saved and restored (autosave through `engine/storage`), or every start is a fresh level.
7. **Reaching a hosting player.** A player's machine is usually behind a router; NAT traversal and matchmaking are out of scope of the network layer (`PLAN.md`
   assumption #26). Either peer-to-peer play is for LAN and forwarded ports at first, or a traversal step (and the service it needs) becomes part of a project.
8. **When the host leaves, and who has authority.** Part of the study of authority modes (`plans/future/replication.md`, "Authority modes": one authority, one that
   moves, ownership per entity, by interaction, by region, everyone simulating, checked by the others). The session layer here must not assume one fixed server.
9. **The game.** Whether the engine's game (`game/`) becomes multiplayer for this project, or a demo under `demos/` proves the mode and the game stays single-player.
10. **Content checks:** whether a client must have the server's pak (compared by hash at join), or may fetch resources from the server (`asset::ResourceServer`).

## Outline (to be expanded into day files, not before)

1. **Design and spikes.** A spec under `docs/superpowers/specs/`. Spikes: the game's world built and ticked with no renderer or RHI in the link (what has to move);
   a tick loop with 64 simulated clients on `net::SimulatedTransport` to measure the session layer's cost.
2. **The headless program.** The base of decision 1; a server program that loads a level and ticks it with no window, device or sound; the tick budget, overrun
   counters and a sleep to the next tick; signals and a clean shutdown; the gate or link check that keeps the renderer, the RHI and the platform window out.
3. **Sessions.** The session state machine over `net::Transport`; the protocol version; join, load, play, leave; kick and ban by address; limits and timeouts as
   `server.*` settings; hostile-client tests on the simulated transport (garbage, floods, a client that stops reading).
4. **Players and input.** More than one player in a world; input messages stamped with ticks, an input buffer per player, the rule for late and missing input, checks on
   every field; the determinism test: recorded inputs replayed locally give the server's hash.
5. **Replication joins** (`plans/future/replication.md`): the server feeds each session's view; the client applies it. Prediction and lag compensation are that
   project's or a later one's, not this one's.
6. **The client.** Connect, load, play and disconnect screens in the game or the demo; a lost connection handled; reconnect.
7. **The hosting client.** The server role inside a player's game: the local player joins without a connection, the others through the session layer; the host draws
   the world it simulates; the same tests as the headless server, with one local player.
8. **Operating it.** A console (standard input and a command channel), `server.*` settings, logs and counters (tick time, clients, bytes in and out), a crash dump and
   a restart from the last save, a packaging script.
9. **Closing.** Benchmarks at the scale of decision 5, a soak run, the other platforms of decision 4, the guide page and the tutorial (the closing day, not before),
   the full-suite run and the phase review.

## Not in this project

Matchmaking, lobbies, server browsers, accounts, voice, anti-cheat beyond checking input, orchestration of many server processes, and hosting. Encryption is
decision 3 and NAT traversal decision 7, neither assumed. Peer-to-peer is not only one player's game being the server: the modes of shared authority the user wants
studied (2026-12-26) are in `plans/future/replication.md`, "Authority modes".

## Notes / open questions

- A server-only build may want to leave out GPU-side resources of assets (textures, meshes kept only for drawing) while keeping what the simulation reads (colliders,
  navigation meshes, height maps, animation that moves gameplay). Which loaders a server mounts is a design question for step 1.
- `Cue`s (what is only seen or heard) are made by the world; on a server they are not played but sent. Whether they travel as replication events is settled with the
  replication design.
- A hosting player is trusted by the others with the whole world: it can cheat and it sees every address. That is a property of the form, to be stated in the guide.
- `ARCHITECTURE.md` gets the new modules and their layers in the day that adds them.
