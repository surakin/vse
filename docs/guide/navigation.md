# Navigation: walking through a world

Status: in progress (the vocabulary and the geometry helpers are written; the builder, the mesh and the queries follow).

**Audience:** engine programmers who make something walk from here to there, and tool authors who bake a level for it. Read [Math](foundation-math.md)
first.

The navigation module (`engine/navigation`, namespace `nav`) is the one place that knows where agents can walk. A level is baked offline into a mesh of
convex polygons; queries find routes over it; agents follow the routes and avoid each other. No game writes a private A\* or a "walk to" scan. Design and the
numbers that chose it: `docs/superpowers/specs/2026-12-16-navigation-design.md`.

The module runs on the CPU only and is deterministic: the baked bytes and the paths are the same at any thread count and on every platform the design names
(Linux, Windows, macOS x86-64). It uses `+ - * / Sqrt`, integer arithmetic and fixed orders in the baker and the queries, so a replay or a lockstep game can
rely on a path.

## Statuses

Every call that can fail returns a `nav::Status` (`navigation/status.h`) and never aborts on a bad number, a stale reference or a damaged blob. `Ok` is the
only success; `InvalidParam`, `OutOfNodes`, `PartialPath`, `Stale`, `Corrupt`, `Unsupported`, `NotFound` and `Budget` say what went wrong. The numbers are
stored and sent: they are never renumbered. `nav::StatusName` gives a name for a log line.

## References

A place on the mesh is named by a **generational reference** (`navigation/refs.h`):

| Type | Names | Packed as |
|---|---|---|
| `TileRef` | a tile of the mesh | salt (16 bits), tile index (24 bits) |
| `PolyRef` | a polygon | salt (16 bits), tile index (24 bits), polygon index (24 bits) |
| `NodeRef` | a node of one running search | run (32 bits), node index (32 bits) |

A tile's **salt** starts at 1 and changes each time the tile is replaced or removed, so a reference into a replaced tile compares unequal to the new one and a
query that is given it answers `Stale`; it never reads whatever took the old tile's place. The all-zero value is the null reference. References order by value, so a
sorted list of them has one answer on every machine. `Make` returns `InvalidParam` for a field out of range and leaves the output null.

## Agents, areas and filters

`nav::AgentType` (`navigation/nav_types.h`) is the shape of a walker: radius, height, the tallest step it climbs, the steepest slope it walks and how far it
drops. `nav::Validate` states what is accepted (a finite radius from 1 cm to 100 m, a height from 5 cm to 1 km, a climb up to the height, a slope below
90 degrees). A mesh is baked for each agent type it serves, at most eight (`kMaxAgentTypes`). `nav::WalkableCosine` turns the slope into the cosine a bake
compares a triangle's normal with, computed once with `Cos` (libm as it is, as in physics): a triangle exactly at the slope limit may fall either side on two machines, and the baker's other stages use integers.

An **area** (`nav::AreaId`, 0 to 63) is a kind of ground. Area 0 is not walkable and never appears in a mesh; `kAreaGround`, `kAreaWater`, `kAreaRoad`,
`kAreaDoor` and `kAreaJump` are the engine's; ids from `kFirstUserArea` are the game's. A polygon also carries 16 **flags** (`kFlagWalk`, `kFlagSwim`,
`kFlagDoor`, `kFlagJump`, `kFlagDisabled`, and eight bits from `kFlagUser` for the game).

A `nav::Filter` says what a query may cross and what it costs: a polygon is used when it has an included flag and no excluded one (`Passes`), and each area
has a cost per metre (`SetAreaCost`, `AreaCost`; costs are finite and positive, one by default). The filter names the agent type whose mesh the query uses.
`MinAreaCost` is what the search divides its heuristic by so that a cheap road cannot make the search inadmissible.

## Geometry on the ground plane

`navigation/nav_math.h` holds the small geometry the baker and the queries share. The navigation surface is read in the XZ plane (Y is up), so the `XZ`
functions ignore the height: twice the signed triangle and polygon area (`TriangleArea2XZ`, `PolygonArea2XZ`), point in polygon (any polygon, and a convex form that counts the boundary), the closest
point on a segment and on a triangle, and segment intersection. Each takes finite numbers; a function that can fail returns `InvalidParam` and leaves its output
alone, and a predicate answers false for a number that is not finite.

## Settings

| Setting | Default | Meaning |
|---|---|---|
| `nav.query_budget_nodes` | 2000 | the most node expansions the path queries share in one frame |
| `nav.max_agents` | 1024 | the most agents one crowd holds |
| `nav.tile_rebuilds_per_frame` | 2 | the most tiles rebuilt in a frame after an obstacle changes |
| `nav.tile_memory_mb` | 256 | the memory the mesh's tiles may take before unneeded tiles are dropped |
| `nav.debug_draw` | off | draw the mesh, the paths and the agents' radii |

`RegisterNavSettings` declares them (each with an environment variable `ENGINE_NAV_...` and a flag `--nav-...`); `NavConfigFromSettings` reads them back.
