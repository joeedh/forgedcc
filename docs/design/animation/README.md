# Animation and rigging for coredcc: a design

This document is a design for a fast production animation and rigging system. The system's home is coredcc,
its deformation code is in UberTopo, and its GPU side is in forgedcc. The document is a design only: it has
no stages, no order of work and no plan.

## Status
- **Written 2026-12-31 in forgedcc's session, at the owner's request.** Nothing in it is built.
- **The design proposes changes to coredcc and UberTopo.** Neither coredcc's session (`forge-planner`) nor
  UberTopo's sessions have read or agreed to these proposed changes. If the design is accepted, its
  coredcc parts should move to coredcc's `docs/`.
- **The owner has answered the twelve decisions** that the design asks for
  ([Decisions this asks of the owner](#decisions-this-asks-of-the-owner)). The work on all three
  repositories will be done from a forgedcc session.
- **The design fills in what the strategy left open.** Strategy §6 places animation as "a new optional
  coredcc module, an `OverrideProvider` asked before drivers", and says "the real design work is driving any
  property by datapath". Decision 14 says "the skeletal system lives in coredcc, and the code that deforms
  geometry in UberTopo", with the owner's note that the exact system would be designed later.
- **The code was read, not run.** Facts about today's code come from coredcc at `75f90cf` and UberTopo at
  `5dfa5b89`, the commits in forgedcc's main checkout when this was written.
  - forgedcc's master pins later commits of both: coredcc `b9d3b75` (15 commits on) and UberTopo `09df50e7`
    (130 commits on).
- **The design was changed after four pressure tests,** in which fresh subagents tried to prove the design's
  claims false. [What was checked](what-was-checked.md) lists what broke and what was never verified.
- **Two other code bases were then studied:** ozz-animation and Blender, from the owner's checkouts. Both
  studies changed the design. After the study of Blender the owner changed decision 5, on 2027-01-01.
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
- A changed number in a rig's graph compiles nothing. A change of the graph's structure compiles that one
  rig again, with a target of 50 ms for a hero.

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

[What was checked](what-was-checked.md) records the three pressure tests: what each broke, how the design
changed, and what was never verified.

## Where the code would go

### In coredcc
| Module | May use | Holds |
|---|---|---|
| `animrun/` | `base`, and the transform models of `scene/` | the run part: curve math, clip and bind programs, the decoder of a channel's columns, the rig interpreter and its kernels, pose buffers, the pose cache. No Library, no Context |
| `anim/` | `animrun`, `api`, `command`, `scene` | `coredcc.Action`, the `coredcc.Animation` attachment, binding, the key and curve commands, holds, the animation source |
| `rig/` | `animrun`, `anim`, `graph`, `command`, `scene`, `draw`, `tool` | `coredcc.Skeleton`, `coredcc.Rig`, the `coredcc.Pose`, `coredcc.SkinBinding` and `coredcc.Attach` attachments, the rig compiler, the rig source, drawing and moving controls |
| `api/` (additions) | | the `DrivenValues` table, `getEvaluated` and `setEvaluated` |
| `scene/` (additions) | | an ordered list of providers, held channels in the scene's commands, a frame range, the `Deformable` capability |
| `tool/` (addition) | | the `TransformableParts` capability |

- **`animrun/` resembles the run part that decision 12 asks of a procedural system, but it is not that run
  part.** Decision 12's run part is "on litestl and UberTopo only". `animrun/` is inside coredcc and uses
  coredcc's `base`.
- **`animrun/` calls transform models** (`TransformModel::evaluate`, `setWorld`): for a control of another
  transform type, for an object that a rig reads, and for an attached object. The models are pure, and they
  are in `scene/`. If `scene/` can't be linked without the Library, the models have to move to a module of
  their own. That is coredcc's to decide.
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
- `scene/`: a bound object's box comes from the rig module and is moved by the character's world transform,
  so that the box follows the character and its pose ([part 4](04-deformation.md), "Picking and bounds").
- `scene/` and `api/`: a picture of another frame, by a visit or by an evaluation into a state of its own
  ([part 6](06-hosts-and-agents.md), "forgedcc").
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
- `graph/`: nothing. A name set on a group node reaches the node inside the group
  ([part 3](03-rigs.md), "Names inside components").

**litestl**
- Dual quaternions. SIMD helpers, if measurements ask for them.

**UberTopo**
- Two column types registered for streams and for scripts: four floats, and four integers of 16 bits.
- A mixing rule for the influence columns.
- Storage for sparse shapes.
- The kernels, the adaptor and the commands.
- Skin attributes in the complex's render geometry.
- For mechanisms: a joint's value as an `Animatable` member, and a generated block that runs again when the
  evaluated value moves ([part 6](06-hosts-and-agents.md)).

**forgedcc**
- A time in `forgedcc::render`, and everything in [part 6](06-hosts-and-agents.md), "forgedcc".
- The `skin` pass and its CPU fallback ([part 4](04-deformation.md)).
- The mesh pages: storage usage on the vertex buffers, a range of every stream for each deformed object, and
  rest streams that the `skin` pass can read while it writes.
- The search that decides whether the sun's map is split counts a deformed object with its box.
- The extractor reads evaluated values, and names the range that changed.

## Decisions this asks of the owner
Each item is a choice that the design made and that the owner could decide differently.

**The owner answered on 2026-12-31:**
- Decisions 1 to 4 and 6 to 11 stand. Decisions 1 and 8 each have a note with what the owner added.
- Decision 5 stood at first. The owner changed it on 2027-01-01, after the study of Blender's code.
- Decision 12 has the owner's answer in place of the design's.

1. **Joints are elements of a skeleton block, not objects.** The choice gives up parenting to, selecting and
   keying a joint as an object. It gains speed, and a character is one block. ([Part 3](03-rigs.md))
   - The owner added two points. Objects may need to follow joints later, which a graph node could do: the
     design has sockets for that, and names the node as a later option ([part 3](03-rigs.md), "What a rig
     gives"). A rig should also have a node that makes a part follow an object, with an inverse matrix as
     an input, like Blender's Child Of constraint: that is `rig.childOf` ([part 3](03-rigs.md), "Node
     families").
2. **Rigs get their own compiler and interpreter,** beside coredcc's graph evaluator and UberTopo's procedural
   evaluator. Decision 10 keeps coredcc's evaluator "for the small graphs that drive a scene", and decision 14
   keeps the skeletal system out of UberTopo. A rig's graph is still a `GraphDef`, so decision 11 (one graph
   that people edit) still holds. ([Part 3](03-rigs.md), [part 5](05-evaluation-and-speed.md))
3. **Evaluated values are never written into blocks,** and `Animatable` becomes a promise that a member's
   readers use the evaluated value. Every kit with animatable members has to keep it.
   ([Part 1](01-driven-values.md))
4. **An edit of a value that curves drive goes into a hold,** until the value is keyed or the time changes.
   The design adds `setEvaluated` for such edits, and `setValue` keeps writing the stored value.
   ([Part 1](01-driven-values.md))
   - Today a write to a path changes the stored value of a driven channel and nothing on screen moves, and a
     drag leaves a driven channel out. The other choice is to keep that for animated values too.
5. **The compiler finds the phases that resolve a cycle between characters,** and a rigger names none.
   The order is worked out for whole joints, and for nothing smaller. A joint that depends on itself is
   not supported: the binding that closes the cycle is left out.
   ([Part 5](05-evaluation-and-speed.md), "Cycles")
   - The design first had phases that a rigger named, and the owner confirmed those on 2026-12-31. The
     study of Blender's code then showed that two characters that look at each other were a cycle unless
     their rigger foresaw it, and that one rig couldn't serve two shots that need opposite orders.
   - The owner chose phases that the compiler finds, on 2027-01-01. A fourth pressure test then tried
     them. The argument for them held, and four claims around it broke and were changed
     ([what was checked](what-was-checked.md), "The fourth test").
6. **A frame has no state from the frame before.** This animation system leaves out springs, cloth and other
   simulation. A simulation would be a cached bake applied on top of the animation system's result.
   ([Part 5](05-evaluation-and-speed.md))
7. **Rig math is in 32-bit floats** relative to the character, with the character's place in doubles.
   ([Part 3](03-rigs.md))
8. **Influences are a fixed number for a mesh** (4, 8 or 16), in columns of four.
   ([Part 4](04-deformation.md))
   - The owner agreed, and pointed to the page states of UberTopo's attribute columns: a page whose
     elements are all equal takes no memory. The design now stores the influences in groups of four, so
     that the padding of vertices with few influences falls into such pages.
9. **The GPU deforms in a compute pass into each object's own range of the pages.** This costs 36 bytes for
   each vertex of each character, and every other pass draws the range as it draws any mesh.
   ([Part 4](04-deformation.md))
10. **No animation library from outside,** in line with the rule on third-party code in coredcc and UberTopo.
    ([Part 5](05-evaluation-and-speed.md))
11. **Two compilers need not give the same bits.** The design promises the same result across thread counts
    and cache states. The same bits across compilers are possible with litestl's `detmath` functions, which
    work in doubles. Their cost for a rig is not measured, so the design doesn't promise them.
    ([Part 5](05-evaluation-and-speed.md))
12. **Who takes the design further.** The owner's answer: the work is done as one effort across the
    submodules. A forgedcc session starts agents for the coredcc and the UberTopo parts, and no session of
    those repositories takes them.
    - The design had asked whether Track A (`forge-planner`) takes the coredcc parts and Track B (an
      UberTopo session) the kernels. Neither session was told about the design.

## What the design leaves open
The design names these six questions and doesn't answer them:
- **How a picture of another frame is evaluated:** by a visit to that frame, or into a state of its own
  ([part 6](06-hosts-and-agents.md), "forgedcc").
- **How a host sets the frame while it plays without making undo steps:** through a command's interactive
  slot, or outside undo ([part 6](06-hosts-and-agents.md), "Playing").
- **How the drawing and picking of controls reach a character's object,** when the capabilities that answer
  them belong to data blocks ([part 3](03-rigs.md), "Working with controls").
- **What forgedcc's renderer does with gathered light when geometry moves** ([part 4](04-deformation.md)).
- **How dual quaternions carry a joint's scale in full.** Part 4 splits the scale off and leaves out the
  correction that Blender makes to each translation ([part 4](04-deformation.md), "The kernels").
- **What a rig's number input can be bound to.** Part 3 answers that for transform inputs only, so one
  character's named number can't reach another character's rig today ([part 3](03-rigs.md), "What a rig
  reads from outside").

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
[What was checked](what-was-checked.md) has the full record. In short:
- **The code was read and not run.** Nothing was built, no test was run, no prototype was written, and no
  target was measured.
- **Three pressure tests tried to prove the design false.** A fresh subagent ran each test. The subagent got
  the files and the code, but not the reasoning behind the design.
  - The first test broke eleven claims. The largest were that a held edit could be written to the stored
    value, that the rig's compiler could fold constants, and that sink nodes could be the roots of a rig's
    graph.
  - The second test read the answers to the first, and broke eleven more. The largest were that a rig's
    program depends on the graph alone, that a bound mesh's bounds reach coredcc's scene evaluator, and that
    a generated block notices a driven value.
  - The third test read the answers to the second, and broke seven claims. The largest were that a binding
    could read a joint as an earlier phase leaves it, that two kinds of layer above an edited one can't be
    taken out (there are three), and that a hold fits a Library with two scenes.
- **Two studies compared the design with other code:** ozz-animation's runtime, and Blender's actions,
  curves, constraints, dependency graph and armature deform.
  - The largest findings: normals were wrong on joints with scale, two characters that look at each other
    were a cycle, and the stretch that a key edit makes stale relied on a rule for AUTO tangents that the
    design never stated.
  - The Blender study derived the keying formulas for quaternions again by hand, and they hold.
- **A fourth, narrow test tried the phases that the compiler finds,** after the owner chose them.
  - The argument that such phases form a cycle only when a value depends on itself held.
  - Four claims around it broke. The largest: a binding to another character's joint didn't wait for that
    character's object, and two writes to one joint could land in the wrong order.
- **No test has checked the answers to the fourth test, the other changes after the two studies, or the
  changes that answer the third test.**
