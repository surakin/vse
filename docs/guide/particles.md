# Particles: effects as data

Status: in progress (the vocabulary; the simulators and the draw follow).

**Audience:** engine programmers who add an effect to a game, and tool authors who write emitter assets. Read [Math](foundation-math.md) first.

The particle module (`engine/particles`, namespace `particles`) is the one place that knows how effects are described. An effect is made of **emitters**: each
says where particles appear, how fast they move, how long they live and how they look as they age. An emitter is plain data, so it can be read from an asset,
built by a host or changed by a script, and it is checked before anything runs. Design and the numbers that chose it:
`docs/superpowers/specs/2026-12-19-particles-design.md`.

## One description, two simulators

The same description runs on the GPU when the device can and on the CPU otherwise (`particles.simulation`, default `auto`). The CPU simulator is the
reference: it is what runs without a GPU and the one whose state has a hash that is equal at any thread count. A particle is a **pure function** of the
description, the emitter's seed, its spawn index and the time, so neither simulator needs to save particles: after a reset or a switch of simulator an emitter is
replayed from its description.

## What is built so far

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
| `particles.max_per_emitter` | 100,000 | the most capacity one emitter may have (the particle world enforces it when it creates the emitter) |
| `particles.quality` | `medium` | `low` halves the spawn rates |
| `particles.steps_per_second` | 60 | the fixed step is its inverse |
| `particles.max_steps_per_update` | 4 | a longer frame drops the rest, so a hitch cannot spiral |
| `particles.max_replay_steps` | 600 | the bound of a replay |

## Units

Lengths are metres, times are seconds, angles are radians. A colour is linear RGBA and its components may exceed 1 (HDR), which is how an effect glows.
