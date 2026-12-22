# navigation_demo

The navigation module's demonstration level, 80 m by 80 m: a ramp at 43 degrees, eight stairs of 0.25 m, a bridge (a deck
over open ground, so two layers), a patch of water, a wall with a gap that a door shuts from world frame 300 to 700, a crate
that moves at frame 450, a 3.5 m gap that an off-mesh link crosses, a crowd of 200 agents that walk round a plaza in two
rings, and eight walkers that cross the door, climb the stairs and use the link.

```bash
build/vse-linux/demos/navigation_demo/navigation_demo                      # a window
build/vse-linux/demos/navigation_demo/navigation_demo --frames 330 --screenshot shot.ppm   # offscreen, no window
build/vse-linux/demos/navigation_demo/navigation_demo --headless --hash --frames 400       # no GPU: prints the state hash
```

The picture is the level's triangles, the mesh's outline (the module's `DebugDraw`: polygon edges in blue, the edges
between tiles in yellow, links in their own colour; redrawn when the tile cache changes the mesh), the door and the crate,
and an agent each as a blob coloured by what it does (crowd: grey idle, yellow waiting, green moving, blue arrived, red
blocked, magenta failed; the walkers are larger, in lighter colours). Keys: Space pauses, Left and Right turn the camera,
Up and Down zoom, O hides the outline.

Options: `--frames N` (world steps, 30 a second, with `--headless` and `--screenshot`; frames drawn in a window), `--screenshot P`, `--threads N` (1 to 16; the result is the same at any
number), `--agents N` (0 to 1000), `--paused`, `--headless`, `--hash`, `--backend B`, and the settings system's `--set` and
`--settings` flags (`--help`).

`DemoWorld` (`nav_demo_world.h`) holds the level and the simulation and no GPU object, which is what the tests and the
benchmark run; `NavScene` (`nav_demo_scene.h`) is the picture and only reads it.
