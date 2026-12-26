# Visual scripting project / Day 23 — Engine: Tasks from C++ and the Checkpoint

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 22.
**Checkpoint:** Native behaviors.

The last thing the C++ target needs from the runtime, and a look at the whole.

## Tasks

- [ ] `script::TaskPool` runs a C++ task function (values in, values out, no world) beside source-text tasks: `run`, `map` and `parallel_for` shapes, chunked the same way, results assembled in index order, the seed rule of Lua tasks.
- [ ] `wait_task` for native chains; a result taken once and only by its owner; dropped with the owner.
- [ ] The task tests' cases (`task_test.cpp`) for native tasks; results equal at 1, 2, 7 and 16 threads.
- [ ] The existing behavior tests (`script_system_test`, `parallel_script_test`, `latent_test`, `event_test`, `script_persist_test`) run once per kind where the case makes sense; the list of cases that do not apply is in the day file.
- [ ] The user tries it: a behavior written by hand in C++ beside Lua ones in the script demo. Notes recorded here.

**Done:** Native behaviors pass the script tests' cases for both kinds in all flavors; the checkpoint was tried.

## Post-implementation code review

(To be filled in when the day is done.)
