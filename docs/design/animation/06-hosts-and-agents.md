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
- **When time moves.** coredcc has no clock. A host sets `scene.frame` and calls `evaluateScene`.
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
  outside undo. A plan has to choose between the two.
- **Sound** is outside this design. A host that plays sound makes its clock follow the sound.

## forgedcc
forgedcc has no notion of time today. `forgedcc::render` draws the document as it is, and the headless
`render` method makes one still picture.

- **`render` gets a `frame` setting** (and `time`, in seconds, as an alternative). With the setting,
  `render` evaluates the scene at that frame, draws, and leaves the document's own frame unchanged.
- **A sheet can show several frames.** `renderSheet` puts several views into one picture today. With a list of
  frames, it puts several times into one picture, so a model can see a motion without a video.
- **One call writes a run of frames to numbered picture files.** forgedcc doesn't encode video, because that
  would need a third-party encoder.
- **Ghosts and paths of motion are render settings.** A ghost is the character drawn at another frame in a
  flat color, and a path of motion is a joint's path drawn as a line. Both use "Poses at other times"
  ([part 5](05-evaluation-and-speed.md)).
- **`compareRenders` already works across frames,** because it compares any two results.
- **Motion blur needs nothing new from coredcc.** Each of the renderer's accumulated samples can ask for a
  time inside the shutter.
- **The extractor reads evaluated values** for the members it draws from: a light's brightness, a camera's
  focal length, a material's values ([part 1](01-driven-values.md), "How a reader gets the evaluated value").
- **`document.summary`** lists actions, rigs and characters, with the frame range.
- **The viewer gets a timeline with a play button.** The viewer is a thin client of the headless mode, so the
  timeline needs little more than the `frame` setting.

## Scripts
The TS names are proposals. They are verb-first, as in coredcc's TS layer.

| Function | What it does |
|---|---|
| `get(ctx, path, {evaluated: true})` | the evaluated value at a path |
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

## Agents
forgedcc is "a DCC host for agents". A model can't watch a timeline and has no hand on a gizmo, so the
system has to offer a model other ways to work.

- **A model reads state as numbers.** It checks a motion by asking where things are, with `evaluatePoses` and
  `sampleValues` at chosen frames. A check such as "the left foot is on the ground from frame 12 to 20"
  becomes a comparison of numbers and needs no judgement of a picture.
- **A model sees many times in one picture.** A sheet over frames and ghosts show a motion in a single image.
- **A model can ask for any frame in any order.** No frame depends on an earlier one, so frame 30 can be asked
  before frame 10, and asking twice gives the same answer. A system that carries state from frame to frame
  can't promise that.
- **A model gets problems as data.** A channel that didn't bind, a write that was refused and a cycle between
  two rigs each produce a record with the paths involved, which a model can read and fix. No problem is
  skipped silently, and no problem is only a line in a log.
- **A model edits in bulk.** It writes a curve as arrays in one call. Setting 300 keys one by one would cost
  300 tool calls.
- **A model builds rigs from scripts.** A rig is blocks and a graph, and a model builds it as it builds a
  shading network. When no node offers a kernel that the rig needs, the model writes a C++ plugin, which
  forgedcc compiles and loads while it runs (`docs/plugins.md`).
- **A model can pose a character by stating goals.** Saying where a hand should be is easier for a model than
  finding four joint angles. A rig's IK controls already take goals. A command that solves several controls for several goals at
  once (a full-body solve) could be added later, and is not part of this design.

## Other hosts
- **An Unreal host registers neither module.** Sequencer owns animation in Unreal, and Control Rig owns rigs.
  - An Unreal host takes data from a document: a skeleton, a binding, curves. It reads them as it reads any
    block, with the kit registered or from the placeholder's schema.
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
| Influences | `JOINTS_n`, `WEIGHTS_n`, four at a time | clusters, any number | `jointIndices`, `jointWeights` | `skin.joints`, `skin.weights`, K for a mesh |
| Shapes | morph targets | blend shapes, with stages | `UsdSkelBlendShape`, with stages | shapes of the mesh |
| Curves | samplers: STEP, LINEAR, CUBICSPLINE | curves with tangents and weights | time samples | keys, or samples |
| Rotations | quaternions | Euler, with pre- and post-rotation | quaternions | either; `core.transform.fbx` has the pre- and post-rotations |

- **An imported character gets a rig without a graph:** a control for each joint ([part 3](03-rigs.md)). The
  character plays at once, and a rigger can add a graph later.
- **Rig logic can't be exchanged.** No exchange format carries constraints and solvers in a form that another
  program understands. On export, a rig is baked: its joint transforms are sampled at each frame.
- **glTF is the first format,** because forgedcc can read JSON and buffers with its own code.
- **Files may have different frame rates.** Keys are stored in ticks, so a clip made at 30 frames a second
  keeps its keys at the same times in a scene that runs at 24.

## Mechanisms that a graph generates
UberTopo's procedural graphs can place parts with joints of one degree of freedom (`fastened`, `revolute`,
`slider`). The values of those joints are inputs of a run.

- **Such a value is animated as a driven member.** A curve or a rig's number drives the input, as it drives
  any `Animatable` member.
- **Each frame is then a changed run of the graph.** A changed run is fast for small results and slow for
  large ones: UberTopo measured 0.2 to 0.6 s for an operation over 100,000 rows.
- So this works today for a door, a crane or a drawbridge, and not for a scene with thousands of moving
  parts.
- **A faster way would be UberTopo's to design.** If a run gave each moving part as a copy with a transform,
  a changed value would change only transforms and no geometry would be made again. This design asks only
  that the values of the joints can be driven.
