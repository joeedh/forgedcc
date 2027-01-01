# Animation and rigging for coredcc: a design

This document is a design for a fast production animation and rigging system. The system's home is coredcc,
its deformation code is in UberTopo, and its GPU side is in forgedcc. The document is a design only: it has
no stages, no order of work and no plan.

## Status
- **Written 2026-12-31 in forgedcc's session, at the owner's request.** Nothing in it is built.
- **The design proposes changes to two other repositories.** coredcc's session (`forge-planner`) and
  UberTopo's sessions have not read the design and have not agreed to it. If the design is accepted, its
  coredcc parts should move to coredcc's `docs/`.
- **The design fills in what the strategy left open.** Strategy §6 places animation as "a new optional coredcc module,
  an `OverrideProvider` asked before drivers", and says "the real design work is driving any property by
  datapath". Decision 14 says "the skeletal system lives in coredcc, and the code that deforms geometry in
  UberTopo", with the owner's note that the exact system would be designed later.
- **The code was read, not run.** Facts about today's code come from coredcc at `75f90cf` and UberTopo at
  `5dfa5b89`, the commits in forgedcc's main checkout when this was written. forgedcc's master pins a later
  coredcc (`b9d3b75`, 15 commits on). [What was checked](#what-was-checked) says how far that goes.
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
- An edit never waits for a compile of the whole character.

[Part 5](05-evaluation-and-speed.md) has the numbers.

## What exists today
| What | Where | What it gives this design |
|---|---|---|
| Channels of an object's transform that a provider overrides | coredcc `scene/overrides.h` | the rule that a driven value never replaces a stored one, and the place where animation plugs in |
| Driver graphs | coredcc `drive/` | the third source, and `setInner`, which is too little for a second one |
| Transform types with channels | coredcc `scene/transform.h` | a control's channels, rotation orders, gizmo math |
| A scene's frame and a rational frame rate | coredcc `scene/scene.h`, `props/unit_settings.h` | time |
| `PropAccess::Animatable` | coredcc `props/kind.h` | a flag that nothing reads yet |
| `kDrivenAspect` | coredcc's ChangeBus | a notification that says "the stored data didn't change" |
| Compiled graph kinds and `flattenGraph` | coredcc `graph/` | a rig's graph, edited like any graph and compiled by its own compiler |
| Commands with their own undo | coredcc `command/` | key edits that cost what they touch |
| Render geometry with named float attributes | coredcc `scene/` | skin weights reach a renderer with no new slot |
| A work-stealing pool | litestl `util/task.h` | threads |
| Columns of any plain type on a complex | UberTopo, litestl | weights that follow vertices through edits |
| Joints of generated parts | UberTopo's placement record | mechanisms, which are not skinning |
| Meshes as ranges of shared GPU buffers | forgedcc `render/pages/` | deformed copies that every pass draws unchanged |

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
3. **An edit of an animated value holds it** until it is keyed or the time changes, so posing an animated
   control works as animators expect. ([Part 1](01-driven-values.md))
4. **Key times are whole ticks,** 705,600,000 to a second, so frames are exact at every common rate.
   ([Part 1](01-driven-values.md))
5. **Curves live in actions, which know nothing of what they animate.** An attachment binds actions to a
   block in layers. Channels name their targets by datapath. ([Part 2](02-curves-and-actions.md))
6. **Joints are not objects.** A skeleton is one block with joints as its elements, a rig is one block with
   controls and a graph, and a character is one object with a pose. ([Part 3](03-rigs.md))
7. **A rig's graph is a coredcc graph of a compiled kind.** A compiler turns the graph into a flat program,
   and a small interpreter runs the program over arrays of floats. Characters with one rig share the
   program. ([Part 3](03-rigs.md))
8. **Deformation never writes the geometry.** UberTopo has the kernels over plain arrays, coredcc hands it
   a palette of matrices, and a renderer may do the same work on the GPU. ([Part 4](04-deformation.md))
9. **Programs are compiled on the main thread and can run on any thread.** Programs are immutable and read
   no block, so characters evaluate in parallel and frames can be computed ahead into a cache.
   ([Part 5](05-evaluation-and-speed.md))
10. **No frame depends on an earlier frame.** So caching, scrubbing, rendering frames out of order and an
    agent's checks all use the same call. ([Part 5](05-evaluation-and-speed.md),
    [part 6](06-hosts-and-agents.md))

## The parts
1. [Driven values and time](01-driven-values.md): stored, driven and evaluated values; the table; who may be
   driven; editing a driven value; ticks; what the scene evaluator has to change.
2. [Curves and actions](02-curves-and-actions.md): keys, segments, rotations, samples, layers, binding, the
   compiled form, keying, undo, files.
3. [Skeletons and rigs](03-rigs.md): the records of a character, why joints are not objects, controls, the
   graph and its nodes, the compiler, the interpreter, inputs, sockets, working with controls.
4. [Deformation](04-deformation.md): the binding, what crosses to UberTopo, the kernels, weights and shapes
   on a mesh, the CPU and GPU ways, forgedcc's renderer.
5. [Evaluation and speed](05-evaluation-and-speed.md): a frame, units, cycles, what is computed again, the
   pose cache, threads, determinism, targets, what is measured today, what was turned down.
6. [Hosts, scripts and agents](06-hosts-and-agents.md): what a host decides, playing, forgedcc, the script
   API, what an agent needs, other hosts, interchange, generated mechanisms.

## Where the code would go

### In coredcc
| Module | May use | Holds |
|---|---|---|
| `animrun/` | `base` only | the run part: curve math, clip and bind programs, the rig interpreter and its kernels, pose buffers, the pose cache. No Library, no Context |
| `anim/` | `animrun`, `api`, `command`, `scene` | `coredcc.Action`, the `coredcc.Animation` attachment, binding, the key and curve commands, the animation source |
| `rig/` | `animrun`, `graph`, `command`, `scene`, `draw`, `tool` | `coredcc.Skeleton`, `coredcc.Rig`, the `coredcc.Pose`, `coredcc.SkinBinding` and `coredcc.Attach` attachments, the rig compiler, the rig source, drawing and moving controls |
| `api/` (addition) | | the `DrivenValues` table and `getEvaluated` |
| `scene/` (additions) | | an ordered list of providers, a frame range, the `Deformable` and `TransformableParts` capabilities |

- **`animrun/` follows the split that decision 12 asks of a procedural system:** a run part that needs almost
  nothing, and author parts that link the rest of coredcc.
- **`anim/` and `rig/` don't need each other.** A control's channel is a kind of target that `rig/` registers
  with the binder. A host may have property animation without rigs, or posable characters without curves.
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
- `scene/`: a frame range on a scene.
- `api/`: the driven table, `getEvaluated`, a watcher's option to follow the evaluated value.
- `api/` and `command/`: a write to a driven target asks its source whether to hold or refuse.
- `props/`: the members that get the `Animatable` flag also get their aspects (A7's stage W3, for those
  members), so that animating one doesn't post every aspect.
- `scene/`: the `Deformable` capability, and an optional slot for shapes in `RenderGeometry`.
- `tool/`: a capability for parts that turn and scale, beside `TransformableElements`.
- `drive/`: a node that drives a property, and one that reads an evaluated value.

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
4. **An edit of an animated value is held until keyed or until the time changes.** The other choice is to
   refuse the write, as today. ([Part 1](01-driven-values.md))
5. **Cycles can be resolved only by splitting rigs into phases,** not joint by joint. A dependency that
   phases can't express is not supported. ([Part 5](05-evaluation-and-speed.md))
6. **A frame has no state from the frame before.** Springs, cloth and other simulation are left out of this
   system, and would be a cached bake on top of it. ([Part 5](05-evaluation-and-speed.md))
7. **Rig math is in 32-bit floats** relative to the character, with the character's place in doubles.
   ([Part 3](03-rigs.md))
8. **Influences are a fixed number for a mesh** (4, 8 or 16), in two array columns.
   ([Part 4](04-deformation.md))
9. **The GPU deforms in a compute pass into each object's own buffers.** This costs memory for each
   character and leaves every other pass unchanged. ([Part 4](04-deformation.md))
10. **No animation library from outside,** in line with the rule on third-party code in coredcc and UberTopo.
    ([Part 5](05-evaluation-and-speed.md))
11. **Two compilers need not give the same bits.** The design promises the same result across thread counts
    and cache states. It doesn't promise the same result across compilers, because that would need coredcc's
    own sine and cosine. ([Part 5](05-evaluation-and-speed.md))
12. **Who takes the design further.** The coredcc parts belong to Track A (`forge-planner`), and the kernels
    belong to Track B (an UberTopo session). This session has told neither session about the design.

## Not in this design
- A plan, stages, or an order of work.
- A graph editor for rigs, a curve editor, a dope sheet or a timeline: those are UI on path.ux.
- Simulation: cloth, hair, rigid bodies, springs.
- Muscles and other deformers that need a solver.
- Retargeting motion between different skeletons, beyond renaming targets.
- A non-linear editor's strips and transitions (the layer record leaves room for them).
- Crowds with behaviour. Many characters are in, and deciding what they do is not.
- Audio.
- Motion matching, state machines and other game runtime machinery.
- Compression of animation for shipping.

## What was checked
- **By reading, before the design:** four surveys of coredcc, UberTopo, litestl and forgedcc, and first-hand
  reads of `scene/overrides.h`, `drive/drive.h`, `tool/elements.h`, `command/undo_strategies.h`,
  `api/resolve.h`, `props/unit_settings.h`, `scene/scene.h`, `scene/transform.h` and the strategy's §4, §6,
  §7 and §16.
- **Not done:** nothing was built, no test was run, no prototype was written, and no target was measured.
- **Commits:** coredcc `75f90cf` and UberTopo `5dfa5b89`. The 15 later coredcc commits that forgedcc's master
  pins add plugin parts, replaceable node types and API structs; they were listed and not read in full.
