# Animation and rigging for coredcc: a design

This document is a design for a fast production animation and rigging system. The system's home is coredcc,
its deformation code is in UberTopo, and its GPU side is in forgedcc. The document is a design only: it has
no stages, no order of work and no plan.

## Status
- **Written 2026-12-31 in forgedcc's session, at the owner's request.** Nothing in it is built.
- **The design proposes changes to coredcc and UberTopo.** Neither coredcc's session (`forge-planner`) nor
  UberTopo's sessions have read or agreed to these proposed changes. If the design is accepted, its
  coredcc parts should move to coredcc's `docs/`.
- **The design fills in what the strategy left open.** Strategy §6 places animation as "a new optional
  coredcc module, an `OverrideProvider` asked before drivers", and says "the real design work is driving any
  property by datapath". Decision 14 says "the skeletal system lives in coredcc, and the code that deforms
  geometry in UberTopo", with the owner's note that the exact system would be designed later.
- **The code was read, not run.** Facts about today's code come from coredcc at `75f90cf` and UberTopo at
  `5dfa5b89`, the commits in forgedcc's main checkout when this was written.
  - forgedcc's master pins a later coredcc (`b9d3b75`, 15 commits on) and an earlier UberTopo (`f3586296`,
    120 commits back).
- **The design was changed after a pressure test,** in which a fresh subagent tried to prove the design's
  claims false. [What was checked](#what-was-checked) lists what broke and what was never verified.
- **Every number called a target is a goal,** not a measurement. Numbers called measured are the other
  repositories' own, with their source.
- **Names are proposals:** block types, commands, modules and functions.

## What "fast" and "production" mean here
Production:
- A hero character: hundreds of joints and controls, thousands of animated channels, a dense mesh with
  shapes.
- Many characters in a shot, most of them sharing a few rigs.
- Curves that animators edit by hand: tangents, weights, layers, Euler angles.
- A rig that changes under finished animation without losing it.
- Undo for every edit, at the cost of the edit and not of the shot.
- A frame always gives the same pose. The pose doesn't depend on which frames were evaluated before, or on
  the number of threads.
- Animation that comes in from other programs and goes out again.

Fast:
- A dragged control shows its deformed character within one frame of the display.
- A shot of 10 heroes and 100 background characters evaluates in a few milliseconds, so playback keeps its
  rate with time left for the renderer.
- A finished shot plays from a cache at almost no cost, and the cache fills in the background.
- A changed value in a rig's graph compiles nothing. A change of the graph's structure compiles that one rig
  again, with a target of 50 ms for a hero.

[Part 5](05-evaluation-and-speed.md) has the numbers.

## What exists today
| What | Where | What it gives this design |
|---|---|---|
| Channels of an object's transform that a provider overrides | coredcc `scene/overrides.h` | the rule that a driven value never replaces a stored one, and the place where animation plugs in |
| Driver graphs | coredcc `drive/` | the third source, and `setInner`, which is too little for a second one |
| Transform types with channels | coredcc `scene/transform.h` | a control's channels, rotation orders, gizmo math |
| A scene's frame and a rational frame rate | coredcc `scene/scene.h`, `props/unit_settings.h` | time |
| `PropAccess::Animatable` | coredcc `props/kind.h` | a flag that nothing reads yet |
| `kDrivenAspect` | coredcc's ChangeBus | the aspect that `SceneDrivers` posts for a driven object. Posted alone, it says that no stored data changed |
| Compiled graph kinds and `flattenGraph` | coredcc `graph/` | a rig's graph, edited like any graph and compiled by its own compiler |
| Commands with their own undo | coredcc `command/` | key edits that cost what they touch |
| Render geometry with named float attributes | coredcc `scene/` | skin weights reach a renderer with no new slot |
| A work-stealing pool | litestl `util/task.h` | threads |
| Deterministic sines, cosines and arc tangents in doubles | litestl `math/detmath.h` | the same bits from every compiler, if a rig uses them |
| Columns of any plain type on a complex | UberTopo, litestl | weights that follow vertices through edits |
| Joints of generated parts | UberTopo's placement record | mechanisms, which are not skinning |
| Meshes as ranges of shared GPU buffers | forgedcc `render/pages/` | a deformed copy that every pass draws as it draws any mesh |

These things don't exist today: keys, curves, actions, a skeleton, weights, deformation, a frame range, a
notion of time in forgedcc's renderer, and any evaluated value other than an object's channels.

## The design in brief

```
 action ──► bind program ─┬─► object channels ──────────────► scene pass ──► world transforms
 (curves)   (per block)   ├─► control channels ─► rig program ─┬─► joint palette ─► deformation
                          │                       (per rig)    ├─► attached objects' channels
                          └─► driven members ◄─────────────────┘   (CPU kernels or a GPU pass)
                              (lights, materials, custom properties)
```

1. **A driven value never replaces a stored one.** Blocks keep what a person set. Curves, rigs and driver
   graphs compute evaluated values beside the stored ones. The position of the playhead doesn't affect saves
   or undo. ([Part 1](01-driven-values.md))
2. **Any member can be driven when its readers read evaluated values.** The member's owner states this with
   the `Animatable` flag. A side table for each Library holds the driven values of such members.
   ([Part 1](01-driven-values.md))
3. **An edit of a value that curves drive goes into a hold,** which is kept beside the stored value until the
   value is keyed or the time changes. Posing an animated control then works as animators expect, and the
   stored value stays what the layers mix with. ([Part 1](01-driven-values.md))
4. **Key times are whole ticks,** 705,600,000 to a second, so frames are exact at every common rate.
   ([Part 1](01-driven-values.md))
5. **Curves live in actions, which know nothing of what they animate.** An attachment binds actions to a
   block in layers. Channels name their targets by datapath. ([Part 2](02-curves-and-actions.md))
6. **Joints are not objects.** A skeleton is one block with joints as its elements, a rig is one block with
   controls and a graph, and a character is one object with a pose. ([Part 3](03-rigs.md))
7. **A rig's graph is a coredcc graph of a compiled kind.** A pose flows along the graph's links. A compiler
   turns the graph into a flat program, and a small interpreter runs the program over arrays of floats.
   Characters with one rig share the program. ([Part 3](03-rigs.md))
8. **Deformation never writes the geometry.** The deformation kernels are in UberTopo and work on plain
   arrays. coredcc passes UberTopo a palette of matrices. A renderer may run the same deformation on the GPU.
   ([Part 4](04-deformation.md))
9. **Programs are compiled on the main thread and can run on any thread.** Programs are immutable and read
   no block, so characters evaluate in parallel and frames can be computed ahead into a cache.
   ([Part 5](05-evaluation-and-speed.md))
10. **No frame depends on an earlier frame.** So caching, scrubbing, rendering frames out of order and an
    agent's checks all use the same call. ([Part 5](05-evaluation-and-speed.md),
    [part 6](06-hosts-and-agents.md))

## The parts
1. [Driven values and time](01-driven-values.md): stored, driven and evaluated values; the table; who may be
   driven; notifications; holds; ticks; what the scene evaluator has to change.
2. [Curves and actions](02-curves-and-actions.md): keys, segments, rotations, samples, layers, binding, the
   compiled form, keying, undo, files.
3. [Skeletons and rigs](03-rigs.md): the records of a character, why joints are not objects, names that
   change, controls, the graph and its nodes, the compiler, the interpreter, inputs, sockets, working with
   controls.
4. [Deformation](04-deformation.md): the binding, what crosses to UberTopo, the kernels, weights and shapes
   on a mesh, the CPU and GPU ways, forgedcc's renderer, bounds.
5. [Evaluation and speed](05-evaluation-and-speed.md): a frame, units, cycles, what is computed again, the
   pose cache, threads, determinism, targets, what is measured today, what was turned down.
6. [Hosts, scripts and agents](06-hosts-and-agents.md): what a host decides, playing, forgedcc, the script
   API, what an agent needs, other hosts, interchange, generated mechanisms.

## Where the code would go

### In coredcc
| Module | May use | Holds |
|---|---|---|
| `animrun/` | `base` only | the run part: curve math, clip and bind programs, the decoder of a channel's columns, the rig interpreter and its kernels, pose buffers, the pose cache. No Library, no Context |
| `anim/` | `animrun`, `api`, `command`, `scene` | `coredcc.Action`, the `coredcc.Animation` attachment, binding, the key and curve commands, holds, the animation source |
| `rig/` | `animrun`, `anim`, `graph`, `command`, `scene`, `draw`, `tool` | `coredcc.Skeleton`, `coredcc.Rig`, the `coredcc.Pose`, `coredcc.SkinBinding` and `coredcc.Attach` attachments, the rig compiler, the rig source, drawing and moving controls |
| `api/` (additions) | | the `DrivenValues` table, `getEvaluated` and `setEvaluated` |
| `scene/` (additions) | | an ordered list of providers, held channels in the scene's commands, a frame range, the `Deformable` capability |
| `tool/` (addition) | | the `TransformableParts` capability |

- **`animrun/` resembles the run part that decision 12 asks of a procedural system, but it is not that run
  part.** Decision 12's run part is "on litestl and UberTopo only". `animrun/` is inside coredcc and uses
  coredcc's `base`.
- **The build target of `animrun/` sets the floating-point flags itself**
  ([part 5](05-evaluation-and-speed.md), "The same result everywhere").
- **`anim/` doesn't need `rig/`, and `rig/` uses `anim/`.** The rig module registers a control's channel with
  the binder as a kind of target, and it stores a saved pose as an action. A host may have property animation
  without rigs. A host with rigs has both modules.
- **A host leaves the modules out by not calling their register functions.** No other part of coredcc links
  the three modules.
- **The `DrivenValues` table is part of coredcc's core and is not optional.** Driver graphs for any property
  need the table whether or not a host has animation.

### In UberTopo
- `deform/`: the kernels over plain arrays.
- The complex's side: influence and shape columns, their mixing rule, the `Deformable` adaptor, the commands
  on weights and shapes.

### In forgedcc
- The renderer's `skin` pass, bounds from joints, and evaluated values in the extractor.
- `frame` in `forgedcc::render`, sheets over frames, and the headless and MCP methods.
- Importers.

## Who owns what
| Question | Owner |
|---|---|
| What is animated, by which curves, in which layers | coredcc `anim/` |
| What a value is at a time | coredcc: the sources and the driven table |
| What a character's joints are at a time | coredcc `rig/`, run by `animrun/` |
| Which vertex follows which joint, and by how much | the geometry's block (UberTopo for a complex) |
| Where a vertex ends up | UberTopo's kernels on the CPU, forgedcc's pass on the GPU |
| When time moves, and what is drawn | the host |

## What existing code would have to change
This list lets each repository's session judge the cost. None of the changes is started.

**coredcc**
- `scene/`: more than one provider of channel overrides, each with `prepare` and its own driven set.
- `scene/`: a transform type says whether it reads the time, and a change of time alone no longer forces a
  full pass.
- `scene/`: `applyDelta`, `setWorld` and drags get a third answer for a channel, "held", beside free and
  driven. Their undo records gain the holds.
- `scene/`: a frame range on a scene.
- `api/`: the driven table, `getEvaluated`, `setEvaluated`, and a watcher's option to follow the evaluated
  value.
- `api/`: a module registers how the evaluated values of its type are read and edited (`addAccess`), for
  object channels and control channels.
- `api/`: `Animatable` is read from a def that a kit registered in this process, and never from the def data
  of a file.
- `props/`: the members that get the `Animatable` flag also get their aspects (A7's stage W3, for those
  members), so that a stored write to one doesn't post every aspect.
- `scene/`: the `Deformable` capability, and an optional slot for shapes in `RenderGeometry`.
- `tool/`: a capability for parts that turn and scale, beside `TransformableElements`.
- `drive/`: a node that drives a property, and one that reads an evaluated value.
- `graph/`: nothing, if the flat view passes a string through a group's interface to an inner node. That has
  to be confirmed in code ([part 3](03-rigs.md), "Names inside components").

**litestl**
- Dual quaternions. SIMD helpers, if measurements ask for them.

**UberTopo**
- Array-valued columns registered for streams and for scripts.
- A mixing rule for the pair of influence columns.
- Storage for sparse shapes.
- The kernels, the adaptor and the commands.
- Skin attributes in the complex's render geometry.

**forgedcc**
- A time in `forgedcc::render`, and everything in [part 6](06-hosts-and-agents.md), "forgedcc".
- The `skin` pass and its CPU fallback ([part 4](04-deformation.md)).
- The mesh pages: storage usage on the vertex buffers, and a range of every stream for each deformed object.
- The extractor reads evaluated values, and names the range that changed.

## Decisions this asks of the owner
Each item is a choice that the design made and that the owner could decide differently.

1. **Joints are elements of a skeleton block, not objects.** The choice gives up parenting to, selecting and
   keying a joint as an object. It gains speed, and a character is one block. ([Part 3](03-rigs.md))
2. **Rigs get their own compiler and interpreter,** beside coredcc's graph evaluator and UberTopo's procedural
   evaluator. Decision 10 keeps coredcc's evaluator "for the small graphs that drive a scene", and decision 14
   keeps the skeletal system out of UberTopo. A rig's graph is still a `GraphDef`, so decision 11 (one graph
   that people edit) still holds. ([Part 3](03-rigs.md), [part 5](05-evaluation-and-speed.md))
3. **Evaluated values are never written into blocks,** and `Animatable` becomes a promise that a member's
   readers use the evaluated value. Every kit with animatable members has to keep it.
   ([Part 1](01-driven-values.md))
4. **An edit of a value that curves drive goes into a hold,** until the value is keyed or the time changes.
   The design adds `setEvaluated` for such edits, and `setValue` keeps writing the stored value.
   - Today a write to a path changes the stored value of a driven channel and nothing on screen moves, and a
     drag leaves a driven channel out. The other choice is to keep that for animated values too.
   ([Part 1](01-driven-values.md))
5. **Cycles can be resolved only by splitting rigs into phases,** not joint by joint. A dependency that
   phases can't express is not supported. ([Part 5](05-evaluation-and-speed.md))
6. **A frame has no state from the frame before.** This animation system leaves out springs, cloth and other
   simulation. A simulation would be a cached bake applied on top of the animation system's result.
   ([Part 5](05-evaluation-and-speed.md))
7. **Rig math is in 32-bit floats** relative to the character, with the character's place in doubles.
   ([Part 3](03-rigs.md))
8. **Influences are a fixed number for a mesh** (4, 8 or 16), in two array columns.
   ([Part 4](04-deformation.md))
9. **The GPU deforms in a compute pass into each object's own range of the pages.** This costs 36 bytes for
   each vertex of each character, and every other pass draws the range as it draws any mesh.
   ([Part 4](04-deformation.md))
10. **No animation library from outside,** in line with the rule on third-party code in coredcc and UberTopo.
    ([Part 5](05-evaluation-and-speed.md))
11. **Two compilers need not give the same bits.** The design promises the same result across thread counts
    and cache states. The same bits across compilers are possible with litestl's `detmath` functions, which
    work in doubles. Their cost for a rig is not measured, so the design doesn't promise them.
    ([Part 5](05-evaluation-and-speed.md))
12. **Who takes the design further.** The coredcc parts belong to Track A (`forge-planner`), and the kernels
    belong to Track B (an UberTopo session). This session has told neither session about the design.

## Not in this design
- A plan, stages, or an order of work.
- A graph editor for rigs, a curve editor, a dope sheet or a timeline: those are UI on path.ux.
- Simulation: cloth, hair, rigid bodies, springs.
- Muscles and other deformers that need a solver, and a list of deformers such as a lattice or a wrap.
- Retargeting motion between different skeletons, beyond renaming targets.
- A non-linear editor's strips and transitions.
- A command that solves a whole body for several goals at once.
- Crowds with behaviour. Many characters are in, and deciding what they do is not.
- Audio, and a video encoder.
- Motion matching, state machines and other game runtime machinery.
- Compression of animation for shipping.
- SIMD over several curves or several characters at once.

## What was checked

### By reading, before the design
- Four surveys of coredcc, UberTopo, litestl and forgedcc.
- First-hand reads of `scene/overrides.h`, `drive/drive.h`, `tool/elements.h`, `command/undo_strategies.h`,
  `api/resolve.h`, `props/unit_settings.h`, `scene/scene.h`, `scene/transform.h` and the strategy's §4, §6,
  §7 and §16.

### The pressure test
- A fresh subagent got the first version of the seven files (commit `1586ebd`) and the code, but not the
  reasoning behind the design.
- Its task was to list the claims that the design depends on and to try to prove each one false, and to
  construct scenarios in which the design fails.
- It read code and documents. It built nothing and ran nothing.
- The session then checked a sample of its findings against the code, and they held.

### What broke, and what changed

| Claim in the first version | What the test found | Change |
|---|---|---|
| A held edit is written to the stored value | Layers mix with the stored value. A key under an ADD layer would record nothing, and the pose would shift at every other frame | A hold kept beside the stored value, and `setEvaluated` ([part 1](01-driven-values.md)) |
| The rig's compiler folds constants, and dragging a parameter compiles nothing | `structureHash()` leaves values out. `graph/flat.h` says a host that folds has to hash the folded values itself | No folding. A constant phase runs once for each table of constants ([part 3](03-rigs.md)) |
| Sink nodes are the roots of a rig's graph, and a node names its joint in a parameter | A root is a node of the def itself, so a sink in a group can't be one. A group's def is shared by the nodes that use it, so it can't hold a name for each of them | A pose flows along links, the output node is the only root, and names are string inputs ([part 3](03-rigs.md)) |
| A write to a driven value is refused today | Nothing is refused today. A path write changes the stored value unseen, and a drag leaves the channel out | "What happens today" in [part 1](01-driven-values.md), and decision 4 |
| A deformed object costs 24 bytes a vertex, and no pass changes | A draw has one `baseVertex`, so a range has every stream. The page buffers have no storage usage | 36 bytes a vertex with one UV set, and storage usage ([part 4](04-deformation.md)) |
| A listener tests `aspects & kDrivenAspect` | An untagged write posts `kAllAspects`, which contains the bit, and no member is tagged | `kDrivenAspect` is posted alone, and a listener tests for equality ([part 1](01-driven-values.md)) |
| The same bits across compilers would need coredcc's own sine and cosine | litestl has them, in `math/detmath.h` | [Part 5](05-evaluation-and-speed.md), and decision 11 |
| The joints' boxes contain every deformed vertex | True for linear skinning only | A margin, and exact bounds from the CPU ([part 4](04-deformation.md)) |
| A bind program copies the stored values of targets under a REPLACE layer below full weight | An ADD layer starts from the stored value too | Every target except one under a REPLACE layer at a constant weight of 1 ([part 2](02-curves-and-actions.md)) |
| A key edit makes the cache stale for the segments beside the key | The command also changes the AUTO tangents of the neighbouring keys | A longer stretch ([part 5](05-evaluation-and-speed.md)) |
| coredcc is built without fused multiply-adds | Only when it is built under UberTopo | `animrun/` sets its own flags ([part 5](05-evaluation-and-speed.md)) |

Smaller errors were corrected as well:
- litestl's solver uses SSE2 and AVX2 intrinsics. The first version named SSE2 only.
- `set_positions` refuses a face that is no longer flat only when the complex doesn't allow projectable
  faces.
- The times of `set_positions` are 3.4 to 3.9 s on a busy machine.
- `core.transform.trs` has `rotationEuler` and `rotationQuaternion`, and no channel named `rotation`.
- The first version didn't say that forgedcc's master pins another UberTopo commit than the one read.
- A Bezier handle with no extent in time can't be stored as a slope, so "without loss" was too strong.
- Keying had no formula for scale channels under an ADD layer, and none for quaternions.
- Two quotations were inexact.
- `poolUsable()` is declared in coredcc (`bvh/parallel.h`). The first version placed it in litestl.
- A hero's instance is about 120 KB before its registers. The first version said 100 KB in all.

### Scenarios that showed gaps

| Scenario | Change |
|---|---|
| A driver graph reads an object that a rig drives | The sources notify before the graphs run, so the graph is not one evaluation late ([part 5](05-evaluation-and-speed.md), "A frame") |
| A stored value is edited while frames are cached | Rules for which cache entries go stale ([part 5](05-evaluation-and-speed.md)) |
| A held edit is redone at another time | The undo record keeps the tick ([part 1](01-driven-values.md)) |
| Two controls swap names | One set of current and former names, and a command that swaps ([part 3](03-rigs.md)) |
| A graph drives the character's own object, or one of its ancestors | The diagnostic covers both ([part 1](01-driven-values.md)) |
| A transform model written in a script is asked for another frame | It runs on the main thread, inside the call ([part 5](05-evaluation-and-speed.md)) |
| The normals of a deformed complex | Normals are computed for each render vertex ([part 4](04-deformation.md)) |
| A layer with a `scale` other than 1 | The action's time is a double and is not rounded ([part 2](02-curves-and-actions.md)) |
| A generated object's joints change on each frame | The limits are listed ([part 6](06-hosts-and-agents.md)) |
| A host without the modules opens a document with animation | What it shows, and what it needs to read keys ([part 6](06-hosts-and-agents.md)) |
| A file's def data claims `Animatable` | The flag is read from the registered def only ([part 1](01-driven-values.md)) |

The test also found statements that contradicted each other, and they were made consistent: "an edit never
waits for a compile" beside a 50 ms compile, "no change in `scene/`" beside the list of providers,
`getEvaluated` with no route to control channels, `anim/` and `rig/` called independent, and a binding with
fixed fields beside a list of deformers. Wording that belonged in a plan was removed.

### What survived
- The other quotations, symbols, limits and measured numbers that the design cites.
- The math: the tick and its divisors, the Hermite coefficients, the Bezier control points, the keying
  formulas for numbers, and the sizes.

### What was never verified
- **No target.** Nothing was built, no test was run, no prototype was written, and no target was measured.
  The test judged two targets to be the least certain ([part 5](05-evaluation-and-speed.md), "Targets").
- **Whether anything in coredcc's undo or save path reacts to a post of `kDrivenAspect`.**
- **Claims about production data:** how many channels of a shot are constant, and how many curves are
  weighted.
- **Two points marked "has to be confirmed in code":** a string passed through a group's interface
  ([part 3](03-rigs.md)), and a Bytes payload shared by a save and a snapshot
  ([part 2](02-curves-and-actions.md)).
- **The 15 later coredcc commits** that forgedcc's master pins. They add plugin parts, replaceable node types
  and API structs. They were listed and not read in full.
- **The parts written after the test.** Holds, the pose that flows through the graph, the keying formulas for
  quaternions and the bounds margin are answers to the test's findings. No second test has tried to prove
  them false.
