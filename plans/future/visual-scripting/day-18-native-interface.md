# Visual scripting project / Day 18 — Engine: Native Behaviors, the Interface

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 3.
**Checkpoint:** Native behaviors.

Decision 15. The spike's 172-line hook, done properly in `engine/script`.

## Tasks

- [ ] `script::NativeBehavior`: a behavior registered by name with C++ callbacks for the lifecycle, an instance type the partition creates and destroys, and the registry on `ScriptRuntime` (register, unregister between ticks; a name that is also a Lua behavior is refused).
- [ ] The partition's job runs an instance by kind in the one loop, in entity-id order, with the same `PartitionContext`, overlay, command buffer, random seeding and stats as a Lua instance; the callback is found once when the instance is made, not by comparing names per call (the spike did).
- [ ] Instances and what they own are allocated by the partition (the spike used `operator new`); nothing of a native behavior is shared between partitions.
- [ ] A world with no Lua script at all still runs native behaviors (no partition state is made for a partition that has none: decide and test).
- [ ] `///` documentation, `docs/reference/` regenerated, the guide's "Behaviors and the script system" gains the native kind.

**Done:** A hand-written C++ behavior runs lifecycle callbacks in a partition beside Lua instances; equal hashes for all-Lua, all-C++ and mixed at 1, 2, 3, 7 and 16 threads.

## Post-implementation code review

(To be filled in when the day is done.)
