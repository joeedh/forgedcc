# Notes on the plans: scripting, the headless mode and tools

The long state of the plans on scripting, the headless mode, the MCP server, plugins and path.ux: what each stage built, when, and what was measured.
[The task list](../../tasklist.md#plans) has the short state. The plans on the renderer and its speed, materials, lights, copies and generated objects are in [their own file](rendering.md).

- The text is as it was in the single task list. "Above", "below" and section names in quotes mean that list:
  "For the next UberTopo pin" is [here](../pins/ubertopo-requests.md), "For the next coredcc pin" [here](../pins/coredcc-changes.md),
  "Known failures elsewhere" [here](../known-failures.md), and "Visual design" is in [the task list](../../tasklist.md#visual-design).
- "The next row" means the next plan in the table of the task list.

## SG: UberTopo geometry editable by script
Plan: [UberTopo geometry editable by script](../../plans/2026-12-22-script-geometry.md). Strategy: §7, §8, §10, §14. Depends on: UberTopo and coredcc masters.

- draft 2, pressure-tested; approved, every decision as recommended (2026-12-23);
- **stage 0 done** (2026-12-23): the first build at the branches' pins and its tests;
- **stages 1 and 2 built** (2026-12-23, UberTopo `1985c69`): live members, topology views, the TS iterators and `pickKey`, a 100,000-face walk in 243 ms;
- **stage 3 built** (2026-12-23, UberTopo `90510ed`): `ubertopo.complex.make` from arrays, the spike facades on it with their ids, `hostGate` in the facades, `makeComplex`; all 104 dump files byte for byte the same on both adapters;
- **stage 4 built** (2026-12-23, UberTopo `6ee34a3`): `ubertopo.complex.setPositions` and `Editor::set_positions`, `setPositions` in TS, every input of make and setPositions not remembered (a stage 3 bug);
- **stage 5 built** (2026-12-23, UberTopo `dab957a`): `listColumns`, `addColumn`, `setColumn`, `readColumn`, and in TS `ensureColumn`, `setColumn`, `readColumn`, `uvCoords`;
- **stage 6 built** (2026-12-23, UberTopo `10dd070`): the operators `box`, `prism`, `extrude` and `cutHole` (run part in `ops/`, commands, TS), and a house built and drawn by script;
- **stage 7 built** (2026-12-23, coredcc `a336552`, UberTopo `1fc7b77`): a script's object types saved with the document through `save` and `load`, the strict-kit check first in script registrations (G30), and the doc faults;
- **stage 8 built** (2026-12-23, coredcc `d27b842`): `undoGroup`, `withInteractive` and `recover`, `core.group` registered by core under strict kits, and the guide [`scripting-geometry.md`](../../scripting-geometry.md). **Done** (2026-12-23): reviewed by the owner and merged to the masters, UberTopo `943f5e7` and coredcc `ee1aa47`, the strategy's edits with them (D11)

## H1: Headless mode with a remote protocol
Plan: [Headless mode with a remote protocol](../../plans/2026-12-23-headless-mode.md). Strategy: §10. Depends on: SG.

- done: approved by the owner (2026-12-23); all stages built (2026-12-23): documents, commands, paths, undo, scripts, checkpoints, restarts, the time limit, `render`, `document.summary`, [the guide](../../headless.md), cutting objects that share a complex, and the document's collection `scenes`;
- merged (2026-12-23), [forgedcc#66](https://github.com/joeedh/forgedcc/pull/66)

## H3: Large scenes: faster headless requests
Plan: [Large scenes: faster headless requests](../../plans/2026-12-23-large-scene-speed.md). Strategy: §10. Depends on: H1.

- done: asked for by the owner (2026-12-23); draft 2, pressure-tested; stages 1 and 2 merged (2026-12-23), [coredcc#17](https://github.com/joeedh/coredcc/pull/17) and [UberTopo#6](https://github.com/joeedh/UberTopo/pull/6);
- stage 4 (lists, hiding, cut lists) merged, [forgedcc#69](https://github.com/joeedh/forgedcc/pull/69);
- stage 3 (the headless mode's copies) merged, [forgedcc#70](https://github.com/joeedh/forgedcc/pull/70).
- **The plan is done**; what is left is drawing, see [the report on packing meshes](../../research/2026-12-24-mesh-gpu-packing.md)

## H6: forgedcc as an MCP server
Plan: [forgedcc as an MCP server](../../plans/2026-12-24-mcp-server.md). Strategy: §10. Depends on: H1.

- done: the owner approved stages 1 to 3 and the official SDK (2026-12-24); stages 1 (#83) and 2 (#84: cancelled calls, three ends in a row, unsaved work) are merged;
- stage 3 (`guide` and `script_api`) and stage 4 (a trial with Sonnet: three modeling tasks, all done right, and what it changed in the guide) are merged (#85).
- **The plan is done**

## H7: C++ plugins
Plan: [C++ plugins](../../plugins.md), stages 4 and 5 of [coredcc's plan](https://github.com/joeedh/coredcc/blob/master/docs/plans/2026-12-26-cpp-plugins.md). Strategy: §10. Depends on: coredcc's and UberTopo's plugins (pinned below).

- stages 4 and 5 built (2026-12-26). Stage 4: `forgedcc.node` exports its symbols, and scripts build, load, replace and remove plugins. Stage 5 (branch `forgedcc/plugin-methods`): `plugin.load`, `list`, `remove` and `info` in the headless mode and as MCP tools, `cancel`, plugins loaded again after a crash, and the guide for clients;
- merged, [forgedcc#116](https://github.com/joeedh/forgedcc/pull/116). The trial with a model worked, and the guide was corrected by it, [forgedcc#118](https://github.com/joeedh/forgedcc/pull/118).
- **The plan is done**

## H8: Nodes of procedural graphs from C++ plugins
Plan: [Nodes of procedural graphs from C++ plugins](../../plans/2026-12-31-plugin-graph-nodes.md). Strategy: §10. Depends on: H7.

- asked for by the owner, who also decided that a saved document may need a plugin (2026-12-31); draft 2, pressure-tested;
- stages 1 and 2, coredcc: [coredcc#35](https://github.com/joeedh/coredcc/pull/35), merged. Stages 3 and 4, UberTopo: [UberTopo#101](https://github.com/joeedh/UberTopo/pull/101), merged;
- stage 5, forgedcc, built (2026-12-31, branch `plugin-graph-nodes`): nodes in the answers of `plugin.load`, `list` and `remove`, `missingNodeTypes`, `warnings` of generated blocks, what a client is told after a crash, [the guide](../../plugins/graph-nodes.md) with new topics of the MCP server's `guide`, and a viewer that waits after a crash;
- stage 6, the trial in which a fresh session wrote a node from the guide alone, is done (2026-12-31). Open: the merge of [forgedcc#187](https://github.com/joeedh/forgedcc/pull/187).

## D1: path.ux: model hook, drag signals, unit text
Plan: [path.ux: model hook, drag signals, unit text](../../plans/2026-12-15-d1-pathux-model-hook.md). Strategy: §12. Depends on: —.

- done (2026-12-16): [path-controller#4](https://github.com/joeedh/path-controller/pull/4) and [path.ux#29](https://github.com/joeedh/path.ux/pull/29) are merged; the spike uses `formatAs`, with the path.ux fix it needed, [path.ux#30](https://github.com/joeedh/path.ux/pull/30), merged too; not a design task ("Visual design" below)
