# 6. Hosts, scripts and agents

This part describes what a host has to do to get animation, what forgedcc adds, what a script and an agent
can do, what other hosts do with the same records, and how animation comes in from other programs.

Part of [the animation and rigging design](README.md). Nothing here is built.

## What a host decides
- **Whether it has animation at all.** The strategy makes the module optional, "because in Unreal Sequencer
  owns animation" (§6). A host that doesn't call the modules' register functions has no animation.
  - Such a host still loads documents that contain animation. A block whose type isn't registered "stays a
    placeholder that keeps its payload and schema" (coredcc `schemas.md`), so an action or a rig survives a
    round trip through that host.
  - Such a host shows every object at its stored values. A character's mesh is drawn in its rest shape, with
    the mesh object's own transform, because nothing reads the binding. A prop that is attached to a socket
    is drawn where its stored channels put it.
  - Two points of that round trip were not verified: whether attachments of unregistered types keep their
    references, and whether a graph of an unregistered kind is saved as it was loaded
    ([What was checked](what-was-checked.md)).
- **The host decides when time moves,** because coredcc has no clock. A host sets `scene.frame` and calls
  `evaluateScene`.
- **How much memory the pose cache gets,** and whether frames are computed ahead.
- **Who deforms:** the host's renderer on the GPU, coredcc's results on the CPU, or both
  ([part 4](04-deformation.md)).

## Playing
The transport belongs to the host, because only the host knows its display and its audio.
- **For each displayed frame,** the host picks the scene's frame from its clock, sets it, evaluates and draws.
- **When evaluation is too slow,** the host chooses between showing every frame late and skipping frames to
  keep time. Skipping needs no special support: no frame depends on the frame before it
  ([part 5](05-evaluation-and-speed.md)), so the host evaluates whichever frame number it wants next.
- **Setting the frame during playback must not make an undo step.** `scene.frame` is a saved member, and
  scrubbing must not fill the undo stack. A host can write the frame through a command's interactive slot or
  outside undo. Which of the two is right is open.
- **Sound** is outside this design. A host that plays sound makes its clock follow the sound.

## forgedcc
forgedcc has no notion of time today. `forgedcc::render` draws the document as it is.

- **`render` gets a `frame` setting** (and `time`, in seconds, as an alternative). With the setting,
  `render` draws the scene at that frame, and the document's own frame is the same afterward.
  - `evaluateScene` takes its time from `scene.frame`, and a Library has one table of driven values. So a
    picture of another frame needs one of two mechanisms. Which of the two is right is open.
  - **A visit:** the host sets the frame without an undo step, evaluates, draws, sets the frame back and
    evaluates again. How a frame is set without an undo step is the open question of "Playing", above.
    Listeners get two rounds of notifications, and the scene's pass runs twice. The host says that the change
    of frame is a visit, so holds stay ([part 1](01-driven-values.md), "When a hold applies and ends").
  - **A state of its own:** the sources and the scene's pass write into buffers that the caller owns, and the
    Library's evaluated state stays as it is. The programs allow this already, because they take a tick and
    scratch memory. The scene evaluator, the table and `SceneDrivers` would have to be changed for it. Asked
    for another time, `SceneDrivers` evaluates its graphs again and posts notifications today
    (`drive/drive.h`).
  - With either mechanism, a picture of the document's own frame is the picture that `render` draws without
    the setting, holds included.
- **A sheet can show several frames.** `renderSheet` puts several views into one picture today. With a list of
  frames, it puts several times into one picture, so a model can see a motion without a video.
- **One call writes a run of frames to numbered picture files.** This design includes no video encoder. The
  rule on third-party libraries would allow one in forgedcc.
- **Ghosts and paths of motion are render settings.** A ghost is the character drawn at another frame in a
  flat color, and a path of motion is a joint's path drawn as a line. Both use "Poses at other times"
  ([part 5](05-evaluation-and-speed.md)).
- **`compareRenders` already works across frames,** because it compares any two results.
- **Motion blur needs nothing new from coredcc.** Each of the renderer's accumulated samples can ask for a
  time inside the shutter.
- **The extractor reads evaluated values** for the members it draws from: a light's brightness, a camera's
  focal length, a material's values ([part 1](01-driven-values.md), "How a reader gets the evaluated value").
- **`document.summary`** lists actions, rigs and characters, with the frame range.
- **A write to the stored value of a driven target gets a notice** that names what drives the target
  ([part 1](01-driven-values.md), "Which call does what").
- **The viewer gets a timeline with a play button.** The viewer is a thin client of the headless mode, so the
  timeline needs little more than the `frame` setting.

## Scripts
The TS names are proposals. They are verb-first, as in coredcc's TS layer.

| Function | What it does |
|---|---|
| `get(ctx, path, {evaluated: true})` | the evaluated value at a path |
| `set(ctx, path, value, {evaluated: true})` | an edit of the evaluated value: a stored write, a hold, or a refusal that names the source |
| `insertKeys(ctx, targets, {frame})` | keys from the evaluated values |
| `readKeys(action, channel)`, `writeKeys(ctx, action, channel, columns)` | a channel's keys as typed arrays, in both directions |
| `evaluatePoses(ctx, object, frames)` | joint matrices and named numbers at those frames, as typed arrays |
| `sampleValues(ctx, paths, frames)` | evaluated values of members at those frames |
| `bakeCurves(ctx, targets, range)` | evaluated values into keys or samples |
| `listAnimationProblems(ctx)` | every diagnostic of binding and evaluation, as records |

- **A script edits data and never runs inside a frame.** No script callback is called for a frame or for a
  channel. Playback therefore stays off the script's thread. For the same reason, a rig's node can't be a
  script ([part 3](03-rigs.md)).
- **Bulk data crosses as typed arrays,** with one call for a channel or for a range of frames.
- **Every edit is a command.** So it is undone like any other edit, and `undoGroup` can group an agent's
  script into one step.
- **`evaluatePoses` and `sampleValues` at another frame don't see holds.** A hold belongs to the current
  time.

## Agents
forgedcc is "a C++ DCC host for agents" (its `CLAUDE.md`). A model can't watch a timeline and has no hand on a
gizmo, so the system has to offer a model other ways to work.

- **A model reads state as numbers.** It checks a motion by asking where things are, with `evaluatePoses` and
  `sampleValues` at chosen frames. A check such as "the left foot is on the ground from frame 12 to 20"
  becomes a comparison of numbers and needs no judgement of a picture.
- **A model sees many times in one picture.** A sheet over frames and ghosts show a motion in a single image.
- **A model can ask for any frame in any order.** No frame depends on an earlier one, so a model can ask for
  frame 30 before frame 10, and two requests for one frame give the same answer. A system that carries state
  from frame to frame can't promise that.
- **A model gets problems as data.** A channel that didn't bind, a write that was refused and a cycle between
  two rigs each produce a record with the paths involved, which a model can read and fix. No problem is
  skipped silently, and no problem is only a line in a log.
- **A model edits in bulk.** It writes a curve as arrays in one call. Setting 300 keys one by one would cost
  300 tool calls.
- **A model builds rigs from scripts.** A rig is blocks and a graph, and a model builds it as it builds a
  shading network. When no node offers a kernel that the rig needs, the model writes a C++ plugin, which
  forgedcc compiles and loads while it runs (`docs/plugins.md`).
- **A model can pose a character by giving goals.** A model usually knows where a hand should be, but
  not the four joint angles that put the hand there. A rig's IK controls already take goals.
  - A solver says whether its goal was in reach ([part 3](03-rigs.md), "Node families"). So a model learns
    from a number, and not from a picture, that a hand didn't arrive.
  - A command that solves several controls for several goals at once (a full-body solve) is not part of this
    design.

## Other hosts
- **An Unreal host registers neither module.** Sequencer owns animation in Unreal, and Control Rig owns rigs.
  - An Unreal host takes data from a document: a skeleton, a binding, curves. It reads them as it reads any
    block, with the kit registered or from the placeholder's schema.
  - The schema gives an action's slots and channels. A channel's keys are one Bytes field, so a host that
    wants the keys needs `animrun/`'s decoder or a description of the format
    ([part 2](02-curves-and-actions.md), "Files").
- **A host with its own renderer** uses the CPU results, or deforms by itself from the palette and the
  mesh's attributes ([part 4](04-deformation.md)).
- **A browser host** runs everything inline when it has no pool of threads, with the same results.

## Animation from other programs
Importers are kits or host code, and not part of coredcc. Most formats need a third-party parser, and the
rule on third-party libraries keeps those out of coredcc.

| What | glTF | FBX | USD | Here |
|---|---|---|---|---|
| Joints | nodes of a skin | limb nodes | `UsdSkelSkeleton` | a `coredcc.Skeleton` |
| Bind matrices | `inverseBindMatrices` | clusters | `bindTransforms` | `SkinBinding.inverseBind` |
| Influences | `JOINTS_n`, `WEIGHTS_n`, four at a time | clusters, any number | `jointIndices`, `jointWeights` | `skin.joints0`, `skin.weights0` and further pairs, four at a time, K for a mesh |
| Shapes | morph targets | blend shapes, with stages | `UsdSkelBlendShape`, with stages | shapes of the mesh |
| Curves | samplers: STEP, LINEAR, CUBICSPLINE | curves with tangents and weights | time samples | keys, or samples |
| Rotations | quaternions | Euler, with pre- and post-rotation | quaternions | either; `core.transform.fbx` has the pre- and post-rotations |

- **An imported character gets a rig without a graph:** a control for each joint ([part 3](03-rigs.md)). The
  character plays at once, and a rigger can add a graph later.
- **Rig logic can't be exchanged.** No exchange format carries constraints and solvers in a form that another
  program understands. On export, a rig is baked: its joint transforms are sampled at each frame.
- **glTF needs no third-party parser.** A glTF file is JSON and buffers of numbers, which forgedcc can read
  with its own code.
- **Files may have different frame rates.** Keys are stored in ticks, so a clip made at 30 frames a second
  keeps its keys at the same times in a scene that runs at 24.

## Mechanisms that a graph generates
UberTopo's procedural graphs can place parts with joints of one degree of freedom (`fastened`, `revolute`,
`slider`). The values of those joints are inputs of a run.

- **Such a value would be animated as a driven member.** A curve or a rig's number would drive the input, as
  it drives any `Animatable` member. Two things are missing for that:
  - The input has to be a member that a datapath reaches and that UberTopo marks `Animatable`. Whether a
    joint's value is such a member today, and not a part of a list value, was not verified.
  - The generated block has to read the evaluated value and run again when that value moves. Today
    `generated_state` decides whether a block is stale. It "looks at `graph`, `output`, the version of each
    graph that the last update used, the stamps of their heights, and ProcOps::revision" (UberTopo
    `dcc/proc/generated_block.h`, at the commit that master pins). A driven change writes nothing stored, so
    none of these moves.
- **Each frame is then a changed run of the graph.** UberTopo measured a changed run at 0.2 to 0.6 s for an
  operation over 100,000 rows. A changed run of a small graph (a door, a crane, a drawbridge) is not
  measured. It has to be far faster for this way to work, and a scene with thousands of moving parts is out
  of reach either way.
- **The block's output sets four limits:**
  - "What the block shows is in memory only: a GeneratedOutput", and "A new one replaces it"
    (UberTopo `dcc/proc/generated_block.h`). So the block shows one time at a time.
  - A render of another frame runs the graph for that frame, and changes what the block shows. The render has
    to run the graph again for the document's own frame afterward.
  - Two objects that share a generated block can't show two different joint values.
  - A run is on the main thread, so the pose cache's background tasks can't compute such an object.
- **A faster way would be UberTopo's to design.** If a run gave each moving part as a copy with a transform,
  a changed value would change only transforms and no geometry would be made again. A generated block can
  already give repeated bodies as copies (`dcc/proc/generated_copies.h`). This design asks UberTopo only for
  the two missing things above.
