# The first playable demo: Blackout Station

Phase 34. Status: **approved** (the user, 2026-12-22). The name is a working title.

## Intent

A small shooter that is really played, built to find what is wrong with the engine when every system is used at once. One level, about ten minutes, two views.

## Non-goals

A second level, a gamepad, multiplayer, a level editor, procedural content, voice acting, cutscenes.

## Decided by the user

One level; two weapons; three enemy types; HUD, menu, pause, winning and losing; keyboard and mouse; top-down and first-person switchable while playing; Kenney assets; C++ core with Lua AI, doors and rules; the game is `game/`, the demos move out (Day 626).

## Proposed

### The station

The power has failed and the station's machines and visitors are loose. Restart the reactor.

```
              [Reactor]
                  |  locked door (needs the key card)
[Storage] ---- [Hub] ---- [Control]
 key card,       |          optional: repeater ammunition, health
 crates          |
             [Airlock]  start, long rifle
```

Rooms are joined by corridors. The repeater is in Storage, beside the key card. Taking the card sets off the alarm: enemies wake in the hub. At the reactor the player holds out for 30 seconds while it starts. **Win:** the reactor is running. **Lose:** health reaches zero; restart from the beginning or from the last save.

### Weapons

| | Long rifle (`blaster-e`) | Repeater (`blaster-p`) |
|---|---|---|
| Hits by | physics ray (instant) | projectile (slow enough to see and dodge) |
| Magazine / reserve | 12 / unlimited | 30 / found as pickups |
| Damage, rate | medium, 3 a second | low, 8 a second |

### Enemies

| | Guard drone | Skitterer | Rogue trooper |
|---|---|---|---|
| Moves | patrols, slow | fast, hunts by hearing | medium, uses cover |
| Attacks | ray, after a visible wind-up | melee | rifle projectiles |
| When hurt | keeps advancing | keeps rushing | retreats to cover |

Senses: sight (distance, angle, a physics ray) and hearing (gunshots as events).

### Controls (both views, rebindable)

WASD move, Shift sprint, mouse aim, left button fire, R reload, 1 and 2 weapons, E use, V switch view, F5 save, F9 load, Esc pause.

- **Top-down:** WASD follows the screen; the player faces the point under the pointer, on a plane at gun height. Walls between camera and player are not drawn: the camera's near plane stands just short of the player and cuts them low (the rooms are single meshes, so a wall cannot be hidden on its own).
- **First-person:** WASD follows the facing; the pointer is locked.
- A switch keeps the facing; first-person pitch starts level.

### Assets

The user chose the station, character and weapon kits, to try (2026-12-22). The sound, music, particle, font and icon rows are candidates only: the user is asked before any is used.

| Use | Pack (CC0) | Scale |
|---|---|---|
| Station, doors | 3D: Modular Space Kit (4 m corridors, 4.25 m high) | 1 |
| Player and enemies | 3D: Mini Characters (`character-male-a`, robot, alien, soldier) | 2.4, giving about 1.8 m |
| Weapons, crates | 3D: Blaster Kit (`blaster-e`, `blaster-p`, chosen by the user) | weapons 1; crates 2.4, about waist high (the user, 2026-12-23) |
| Sounds, music | Audio: Sci-Fi Sounds, Impact Sounds, Interface Sounds, Music Loops | |
| Particle textures | 2D: Particle Pack | |
| Font, reticle, icons | Kenney Fonts, Crosshair Pack, Game Icons | |

Only the files used are copied into `game/assets/`, with each pack's `License.txt`. Expected size: a few megabytes, mostly music.

## Approaches to the look (the user chose the first, to try)

1. **Mini Characters with the Space Kit.** One style, small skeletons (7 joints), an animation set with walk, sprint, holding and shooting, and die. Chunky figures.
2. **Blocky Characters.** The same animation set, a voxel look that sits less well with the station kit.
3. **Animated Characters Survivors with a dungeon or factory kit.** Real 45-joint skeletons, but few animations, and two of the types we want have no model.

## What the import spike found (2026-12-22)

| Tried | Result |
|---|---|
| Station pieces, blasters | import, no warnings |
| `gate-door`, `crate-medium` | import; their `open`, `close`, `open-close` animations are dropped (they move nodes, not skeleton joints) |
| Survivors character mesh | imports; `COLOR_1` dropped with a warning |
| Mini Characters soldier, Survivors `run` | **refused**: rotation error 0.29 and 0.067 degrees, limit 0.05 (translation is within its limit) |

Both gaps are Day 629 work. The refusal is the phase's first risk: the cause (the key reduction, the time quantization or the check itself) is not yet known. If it cannot be fixed within the limit, a per-import error limit is the fallback.

## Engine work the game needs

UI in an application (Day 627); input actions and mouse look (Day 628); clips that play on nodes without a skeleton, or doors animated by the game (Day 629 decides).

## Testing

Every day with behaviour adds scripted-input tests that compare the world hash at 1, 4 and 16 threads; screenshots for both views. The user's playtest is Day 641.
