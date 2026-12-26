# Visual scripting project / Day 26 — Building Generated C++

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 25.
**Checkpoint:** C++ target.

Decisions 5 and 16: generated C++ is build output, chosen per build configuration.

## Tasks

- [ ] A build step that turns a directory's graphs into sources in the build tree (`[step]` with `generated_sources`, or what the build tool needs added for a set of outputs not known before the scan: find out first, record it) and a generated registration function that registers every behavior of the set.
- [ ] The choice of target: a build-wide setting of the configuration (Lua in development, C++ for shipping) and a per-graph override in the graph's source; one world may hold both (decision 5). Where the choice is written until the editor's project file exists is recorded.
- [ ] A program built for C++ does not mint the same graphs as Lua behaviors of the same names (the runtime refuses the clash; the build must not produce it).
- [ ] A change to a graph rebuilds only what depends on it; nothing generated is in the repository (a gate or the ignore rules keep it so).
- [ ] The graph demo of Day 17 builds both ways from one set of graphs.

**Done:** One command builds the demo with its graphs as Lua, another as C++, and both run.

## Post-implementation code review

(To be filled in when the day is done.)
