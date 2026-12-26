# Visual scripting project / Day 4 — Engine: Describing Value Parameters

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 2.
**Checkpoint:** Language and checker.

Decision 12: a binding may say what is inside a `Value` parameter or result, so that it shows as pins.

## Tasks

- [ ] An optional description beside a binding's registration: for a `Value` parameter or result, its fields (name, type, default, whether required) or that it is an array of a type; kept in `BindingInfo`, ignored when the binding is called.
- [ ] `script_api_doc` prints the descriptions; `docs/reference/script-api.md` regenerated.
- [ ] Descriptions written for the bindings whose `Value` is an options table or a fixed record (`audio.play`, the physics queries and their hits, `entity.spawn`, the navigation calls); the list of bindings left without one is in the day file.
- [ ] A test that a description names no field the binding does not read, for the described bindings (a call with exactly the described fields is accepted; a default is the value the binding uses).

**Done:** The registry can be asked for the pins of a described `Value` parameter, the described bindings are listed, and the documentation shows them.

## Post-implementation code review

(To be filled in when the day is done.)
