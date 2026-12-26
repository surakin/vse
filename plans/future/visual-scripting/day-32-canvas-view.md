# Visual scripting project / Day 32 — The Node Canvas: View and Drawing

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 31; the UI module.
**Checkpoint:** Graph editor.

Decision 9: a general widget of the UI module, with nothing of scripting in it. Spike 3 showed one widget drawing everything is cheap for a usual view.

## Tasks

- [ ] `ui::NodeCanvas` over a model interface the owner implements (nodes: position, size, title, pins with names, kinds and colours; wires between pins; comments and groups). The widget keeps no graph of its own.
- [ ] Pan and zoom in the widget's own arithmetic (`ui::Canvas` has no transform): a drag pans, the wheel zooms about the pointer, zoom limits, "fit all" and "fit selection".
- [ ] Drawing: nodes, pins, labels at whole-pixel sizes, wires as curves; what is out of view is skipped; looks from the theme.
- [ ] Levels of detail when zoomed out (spike: 2,475 nodes in view cost 10.9 ms): labels, then pins and shadows, then curves are dropped by zoom, so a whole graph of several thousand nodes stays within a frame. The thresholds are measured and recorded.
- [ ] Tests with the harness and the recording canvas; a `renderer_bench --section ui` case for 300 and 3,000 nodes.

**Done:** A canvas of 3,000 nodes pans, zooms and shows everything at once within the day's recorded frame time, with no allocation in a steady frame.

## Post-implementation code review

(To be filled in when the day is done.)
