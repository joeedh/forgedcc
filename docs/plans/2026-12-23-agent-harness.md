# The agent harness: can agents build models with what exists?

State: **put off by the owner, 2026-12-23**, before its pressure test finished. Nothing was built. First comes
[a headless mode with a remote protocol](2026-12-23-headless-mode.md), which a harness would later use.
- Still useful from here: "What was measured first", the tasks and how to check them, and the two UberTopo changes.
- Only the author has checked this file's figures and claims.

Asked for by forge-planner (strategy §14, milestone 1: "the harness runs a first set of tasks").

## Goal
- A set of modeling tasks with geometric checks, run headless under Node. It shows whether an agent can build and edit
  models with today's commands, where it gets stuck, and which missing operators cost the most.
- The same tasks run without a model, from scripted solutions, so CI can keep the commands and the checks working.
- Not goals:
  - comparing forgedcc with Blender or other apps (`C:\dev\dcc-llm-tests` does related work);
  - an MCP server for users. The one here serves the tests;
  - new modeling operators. The harness says which are missing.

## What was measured first
Run on 2026-12-23 with the addon already built in `C:\dev\forgedcc`, without building anything.

- **A process per script is cheap.** Loading the addon, making a document, eight edits and queries and a save took 0.13 s.
  Loading a saved file in a new process and measuring it took 0.08 s. Bundling a script with esbuild took 0.6 s.
- **Rendering a sheet of three 512² views takes 2.5 s** on WARP, the software adapter.
- **Volume is exact without triangulating:** each face's area vector, summed over its loops, gives the volume of a closed
  surface. A square tube made from arrays, with holes in its end faces, measured 36, the calculated value.
- **Wrong geometry is accepted without a warning.** This decides what the checks must do:
  - two boxes that cross each other in one complex: no warning, and the volume reads 2, as if they were apart;
  - a face wound the wrong way: no warning. The sum of the area vectors isn't zero, which reveals it;
  - `cutHole` in one side of a box: leaves a surface with an opening, not a hole through the solid.
- **`thickness` returns -1 for a solid 4×3×3 block.** At its default corner angle it classes every sample as a corner, so
  there is no wall to report. The description doesn't say so. A 4×3×2 block gives 2.
- **`extrude` refuses to push a whole side of a box inward** (`RadialTie at edge ...`). Pushing in a face that lies inside
  another face, to make a pocket, works.
- **Two boxes that touch and two that overlap both give clearance status 1 and distance 0.** An overlap needs another
  check.
- **Node's permission model works with the addon.** With reads limited to the harness's bundle and the addon's folder,
  and writes to the run's folder, a script couldn't read elsewhere, write elsewhere or start a program.

## The first tasks
All ten can be built with today's commands. Every size is in the prompt, as on a drawing, so a failure is a modeling
failure and not a misread picture.

### Making a model
| Task | What is built | Figures worked out by hand |
|---|---|---|
| `bracket` | An L: base 6×4×1, upright 1×4×4 on it, a 2×2 hole through the base | volume 36 |
| `duct_bend` | A square duct, 2 outside, wall 0.25, one right-angle bend, both ends open | volume 17.5, wall 0.25 |
| `tray` | An open tray 8×5×2, walls and floor 0.25, one divider 0.25 thick | volume 22.90625, wall 0.25 |
| `house` | Outside 8×6, one room, a door and two windows through 0.25 walls, a gable roof | volume 77.4375 |

### Several objects
| Task | What is built | Checked besides shape |
|---|---|---|
| `table` | A top and four six-sided legs, as five named objects | each leg touches the top; none overlap |
| `open_lid` | A box and its lid, turned 35° about the hinge edge by its object's transform | the lid's world position; no overlap |

### Editing a model that is given
| Task | What is changed | Checked besides shape |
|---|---|---|
| `move_window` | In a wall with four unequal windows, move one by 0.35 and widen it | every other element keeps its key and position |
| `raise_tower` | Raise an uneven 14-sided tower by 1.5, then cut an opening in one new side | keys and face weights are kept |
| `fix_gap` | Among seven parts, find the pair closer than 0.3 and move one part to make it exactly 0.3 | the other parts are unchanged |
| `fix_wall` | In a housing, find the one wall thinner than 0.2 and move its outer face to make it 0.2 | everything else is unchanged |

- In the last two, the prompt doesn't say which part or wall. The agent has to use `clearance` and `thickness`.
- The given models are irregular, and their keys are checked, so building them again from scratch fails.
- **An agent may make a model from arrays,** because the command for it is a real one, and today no other command can make
  a hole through a solid. The report says which commands each solution used, so we can see how often agents fall back on it.

### Wanted, but blocked by a missing operator
| Task | Missing |
|---|---|
| Box united with a cylinder tilted 30°, then a face of the result extruded (strategy §7) | Boolean command |
| A bracket with rounded or chamfered edges | bevel, fillet |
| A bore through an existing solid | a hole through two faces, or a Boolean |
| A bottle or a knob | revolve |
| A pipe along a path; a square-to-round duct | sweep, loft |
| A row of 12 equal slots in one body | copying geometry inside a complex |
| Removing a feature from a given part | delete or merge faces |

These go in one data file with the operator each needs. A task moves to the active list when its operator gets a command.

## How a result is checked
The checker runs in its own process on the saved file, after the agent has finished. It never trusts the agent's report.

1. **Structure:** the objects the prompt names exist and no others do; units and transforms are as asked.
2. **Closed:** We call a model closed if each of its edges has exactly two faces and its face area vectors sum to zero (within 1e-9 of the total area).
3. **Valid:** UberTopo's full validation finds nothing. This catches surfaces that cross, and needs the new command below.
4. **Size:** bounds and volume, against the figures worked out by hand, within 1e-4.
5. **Shape, against a reference model:** both ways, so that neither missing nor extra features pass:
   - every vertex, and sample points on every face, lie within 1e-4 of the other model's surface;
   - points on a grid are inside both models or outside both.
6. **Fit:** `clearance` between the named parts, and `thickness`. Overlap is tested with points inside both parts, since
   `clearance` doesn't tell it from touching.
7. **What must not change, in edit tasks:** keys, positions, weights, and the content hash of untouched complexes.

- Element and block ids don't matter except in step 7. Files are never compared byte by byte, because block ids are random.
- Different ways of dividing a flat side into faces all pass.
- **Every task must prove its checks before a model sees it:**
  - the reference passes, and matches the figures worked out by hand. In `dcc-llm-tests` two references were wrong, so the
    figures must come from the prompt's sizes, not from the reference;
  - a second correct solution, built another way, passes;
  - at least five plausible wrong ones fail, each on the expected check. They include a missing hole, a hole of the
    wrong depth, a size off by 0.01, an open surface and crossing parts.

## What the agent is given
- **Three tools:**
  - `run_script`: runs a TypeScript script on the document. It uses the same libraries as any forgedcc script
    (`forgedcc-script`, `coredcc-script`), and returns what it prints;
  - `render`: an `inspect` picture from named views, with options for a cut and for framing one object;
  - `describe`: the full `apiCatalog` entry of a command, or a list of commands matching a word.
- **A guide in the system prompt:** a short version of `docs/scripting-geometry.md`, written for this, then one line for
  each command, generated from `apiCatalog`.
  - The whole catalog is 213 KB for 74 commands, so the list is filtered: UberTopo's commands, objects, blocks and
    materials. The filter is a list in the harness; coredcc doesn't change.
- **Errors as they are.** The harness passes on the ScriptError's code and message, with the script's line. It doesn't
  explain further, because whether an agent can act on our errors is part of what we measure.
- **Surprises in the commands are fixed at the source or documented,** not hidden in the guide. For example, the description
  of `thickness` should say when it returns -1.
- At the end, the agent is asked which command it missed. The answers go in the report, not in the score.

## Running a script safely
- **Each script gets a new process:** load the document, run, save if the script returned.
  - A script that throws changes nothing, and the agent is told so.
  - A kernel abort ends only that script. The document is as it was before, the agent is told, and the run counts one
    abort. This is stricter than the strategy's one process per session, and saves after every step.
  - Undo works inside a script, not from one script to the next.
- Limits: 60 s a script, 40 scripts and 30 minutes a run. All are recorded when reached.
- Scripts run under Node's permission model, limited as measured above. The tasks' references are outside the readable
  folders. **This guards against accidents; it isn't a security boundary:** the network isn't blocked, and an addon could
  get around it. The scripts come from Claude, with prompts we wrote.

## What drives the agent
- **`claude -p`, on the owner's subscription,** as in `dcc-llm-tests`: no built-in tools, no `CLAUDE.md`, memory or skills, only
  the harness's MCP server and system prompt. The options it used are all still in the installed version, 2.1.357.
  - The other way is the Messages API with a key. It would give control over the loop, but costs money per run, and no
    key is set up here.
- **Model:** `claude-opus-5-6` at medium effort first. Then `claude-sonnet-5-6` on the same tasks: if Opus passes everything,
  a second model still shows which tasks are harder.
- **Nothing calls a model unless the owner approves that run.** The driver needs `--approved-runs N` and refuses to start
  more than N runs. CI never calls one.

### Cost
- Basis: the 32 finished runs in `dcc-llm-tests` (Opus 5.5, medium). On average 9,000 output tokens, 162,000 cache reads and
  20,000 cache writes, 13 turns and 1.8 minutes, or **$0.37 a run at API prices**. The dearest was $1.96.
- Opus 5.6 has the same prices as Opus 5.5: $4 input, $20 output, $0.20 cache reads and $8 one-hour cache writes per
  million tokens. Sonnet 5.6 costs half (pricing page, 2026-12-23).

| Step | Runs | At $0.37 a run | At twice that |
|---|---|---|---|
| Pilot: ten tasks, Opus, once | 10 | $4 | $7 |
| Pilot: ten tasks, Sonnet, once | 10 | $2 | $4 |
| Baseline: ten tasks, both models, three times | 60 | $17 | $33 |

- A subscription isn't billed this way, but the runs count against its usage limits.

## Scoring and records
- **Result of a run:** pass, fail, or not scored (usage limit, network). Every check must hold for a pass. A run that reaches
  a limit is graded on its last saved document.
- **Recorded beside it:** the first failing check; scripts, and how many threw, by command and error code; aborts and
  time-outs; commands used; tokens, price equivalent and minutes; the agent's answer about missing commands.
- **Each run's folder** (in `build/harness/runs/`, not committed) holds the prompt, the transcript, every script, the document
  after each one, and `result.json`, which names the model, the CLI version and the commits of forgedcc, UberTopo and coredcc.
  - Scripts can be run again without a model, and finished runs graded again after a check is fixed.
- **Reports are committed** in `docs/harness/`: a table by task and model, what failed and why, and the missing commands.
- With three runs a task, only large differences mean anything. The report gives counts and doesn't rank models.
- An abort is always reported as a kernel bug, with the script that caused it, also when the run passes.

## Changes needed outside forgedcc
- **UberTopo, one read-only command: `ubertopo.complex.check`.** Input: a complex. Output: the issues that full validation
  finds (code, element kind and key, and the total), and the content and topology hashes.
  - All of it exists in C++ (`topo/validate.h`, `topo/io.h`); no script can reach it. The strategy (§10) lists both as feedback for
    agents, so agents get the command too.
  - A thin command in `dcc/` with a native test, on a branch in this worktree's submodule, as a PR.
- **In UberTopo,** add one sentence to the description of `thickness` that explains what a result of -1 means.
- **coredcc and litestl: nothing.**

## Where it goes
- `tools/harness/`: `run/` (documents, scripts, limits), `check/`, `tasks/<id>/` (prompt, figures, given model, reference,
  variants), `agent/` (guide, MCP server, driver), `report/`.
- `tests/node/run.mjs` already bundles and type-checks scripts. That part moves to a file both use.
- CI: one ctest, `forgedcc_harness`, without a model: every reference, second solution and wrong variant, and one task
  driven through the MCP server by a scripted client. Target: under 60 s.

## Stages
A new builder agent for each, with its tests, committed and pushed as it goes.

1. UberTopo: `ubertopo.complex.check` and the `thickness` sentence. PR there.
2. Running scripts: shared bundling, a process per script, saving, limits, aborts, permissions.
3. The checks, with `bracket`, `tray` and `move_window`, their variants, and the ctest.
4. The other seven tasks, and the list of blocked ones.
5. The guide, MCP server, driver, regrading and report, tested with the scripted client.
6. PR in forgedcc. The pin of UberTopo moves once its PR is merged; merging is the owner's decision.
7. Pilot, after the owner approves its runs. Then fix or replace tasks whose failures turn out to be the harness's fault,
   and propose the baseline.

## For the owner to decide
1. The plan itself.
2. Whether runs may use the subscription through `claude -p`, and the pilot's 20 runs. This can wait until stage 5 is done.
3. Whether to fix the old strategy links in forgedcc's docs (`docs/index.md`, `docs/scripting-geometry.md` and others) in the
   same PR. They name a file that is now the folder `docs/plans/strategy/`.

## Pressure test
Not done yet.
