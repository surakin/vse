# Visual scripting project / Day 13 — The Lua Back End: Events, Waits and Functions

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 12.
**Checkpoint:** Lua target.

The whole behavior.

## Tasks

- [ ] One `behavior('<name>', {...})` per graph: the lifecycle callbacks from the event chains; named events subscribed in `on_create` with `event.on`.
- [ ] Latent nodes as `wait`, `wait_frames`, `wait_event`, `after`, `every`, `tween`; a chain that waits runs as the behavior host's coroutines do today.
- [ ] Functions as local functions; libraries as their own script with `require` (the minter's dependency lines); the request-and-reply pair.
- [ ] Saved variables through `persist(...)`; exposed ones read from `self.params` with their defaults.
- [ ] The 200-locals limit of a Lua function (checked for the pinned LuaJIT here): a chain or function that would pass it is split into functions by the back end, with a fixture that needs it.

**Done:** The lamp and door reference graphs emit Lua with committed expected text, and a fixture with more than 200 temporaries in one chain compiles.

## Post-implementation code review

(To be filled in when the day is done.)
