# Visual scripting project / Day 21 — Engine: Saving, Errors and Limits of Native Behaviors

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 20.
**Checkpoint:** Native behaviors.

A native instance must look like a Lua one to everything around the runtime.

## Tasks

- [ ] Saved fields: a native behavior declares them; `CapturePersistent` and `ResolveLoaded` write and read the same `script_persist` record, so **a save made with a Lua behavior loads into its native form and the reverse**; `on_load` exists.
- [ ] Errors: a binding that raises a script error inside a native callback fails the instance through the same path (`on_script_error`, the record, `script.on_error`); what cannot be caught (a fault in compiled code) is stated in the guide.
- [ ] `ScriptRuntimeStats`, the profiler's report and the debugger's pause-all gate treat native instances sensibly: counted, timed per behavior, and not stopped by a Lua breakpoint except at the gate.
- [ ] Unregistering a native behavior with live instances (a game library unloading): the instances are closed first, their coroutine frames dropped; tested.

**Done:** A session saved on one kind continues on the other to the same hash as an uninterrupted run.

## Post-implementation code review

(To be filled in when the day is done.)
