# 6. Hosts, scripts and agents

What a host has to do to have animation, what forgedcc adds, what a script and an agent get, what other
hosts do with the same records, and how animation comes in from other programs.

Part of [the animation and rigging design](README.md). Nothing here is built.

## What a host decides
- **Whether it has animation at all.** The strategy makes the module optional, "because in Unreal Sequencer
  owns animation" (§6). A host that doesn't call the modules' register functions has none.
  - Its documents still load. A block whose type isn't registered "stays a placeholder that keeps its payload
    and schema" (coredcc `schemas.md`), so an action or a rig survives a round trip through such a host.
- **When time moves.** coredcc has no clock. A host sets `scene.frame` and calls `evaluateScene`.
- **How much memory the pose cache gets,** and whether frames are computed ahead.
- **Who deforms:** its renderer on the GPU, coredcc's results on the CPU, or both
  ([part 4](04-deformation.md)).

## Playing
The transport is the host's, because only the host knows its display and its audio.
- **Each displayed frame,** the host picks the scene's frame from its clock, sets it, evaluates and draws.
- **When evaluation is too slow,** the host chooses between showing every frame late and skipping frames to
  keep time. Both are the same call with another frame number: a frame never depends on the one before it
  ([part 5](05-evaluation-and-speed.md)).
- **Setting the frame during playback is not an undo step.** `scene.frame` is a saved member, and scrubbing
  must not fill the undo stack. A host writes it through a command's interactive slot or outside undo. Which
  of the two is for a plan.
- **Sound** is outside this design. A host that plays sound makes its clock follow the sound.

## forgedcc
forgedcc has no notion of time today: `forgedcc::render` draws the document as it is, and the headless
`render` method makes one still.

- **`render` gets a `frame`** (and `time`, in seconds, as the other way to say it). It means: evaluate the
  scene at that frame, draw, and leave the document's own frame as it was.
- **A sheet over frames.** `renderSheet` puts several views into one picture today. With a list of frames it
  puts several times into one picture, which is how a model sees a motion without a video.
- **A run of frames to files:** one call that writes numbered pictures. Encoding video is not forgedcc's job,
  since it would need a third-party encoder.
- **Ghosts and paths of motion** as render settings: a character drawn at other frames in a flat color, and
  a joint's path as a line. Both come from "Poses at other times" ([part 5](05-evaluation-and-speed.md)).
- **`compareRenders` works across frames** as it is, since it compares two results.
- **Motion blur** needs nothing new from coredcc: the renderer's accumulated samples can each ask for a time
  inside the shutter.
- **The extractor reads evaluated values** for the members it draws from: a light's brightness, a camera's
  focal length, a material's values ([part 1](01-driven-values.md), "How a reader gets the evaluated value").
- **`document.summary`** lists actions, rigs and characters, with the frame range.
- **The viewer** gets a timeline with a play button. It is a thin client of the headless mode, so this is
  the `frame` setting and little else.

## Scripts
The TS names are proposals, verb-first as coredcc's TS layer has them.

| Function | What it does |
|---|---|
| `get(ctx, path, {evaluated: true})` | the evaluated value at a path |
| `insertKeys(ctx, targets, {frame})` | keys from the evaluated values |
| `readKeys(action, channel)`, `writeKeys(ctx, action, channel, columns)` | a channel's keys as typed arrays, both ways |
| `evaluatePoses(ctx, object, frames)` | joint matrices and named numbers at those frames, as typed arrays |
| `sampleValues(ctx, paths, frames)` | evaluated values of members at those frames |
| `bakeCurves(ctx, targets, range)` | evaluated values into keys or samples |
| `listAnimationProblems(ctx)` | every diagnostic of binding and evaluation, as records |

- **A script edits data and never runs inside a frame.** No callback of a script is called for each frame
  or each channel. That keeps playback off the script's thread, and it is why a rig's node can't be a script
  ([part 3](03-rigs.md)).
- **Bulk data crosses as typed arrays,** one call for a channel or for a range of frames.
- **Every edit is a command,** so it is undone like any other, and an agent's script can be grouped into one
  step with `undoGroup`.

## Agents
forgedcc is "a DCC host for agents". A model works without a timeline to watch and without a hand on a
gizmo, which changes what the system has to offer.

- **State as numbers.** A model checks a motion by asking where things are: `evaluatePoses` and `sampleValues`
  at chosen frames. "The left foot is on the ground from frame 12 to 20" is then a comparison of numbers, not
  a judgement of a picture.
- **Many times in one picture.** A sheet over frames and ghosts show a motion in a single image.
- **Any frame in any order.** A frame depends on no earlier one, so frame 30 can be asked before frame 10,
  and twice gives the same answer. Systems that carry state from frame to frame can't promise that.
- **Problems as data.** A channel that didn't bind, a write that was refused, a cycle between two rigs: each is
  a record with the paths involved, which a model can read and fix. None is a silent skip, and none is only a
  line in a log.
- **Edits in bulk.** A model writes a curve as arrays in one call. Setting 300 keys one by one would cost
  300 tool calls.
- **Rigs from scripts.** A rig is blocks and a graph, which a model builds as it builds a shading network.
  A kernel that no node offers is a C++ plugin, which forgedcc compiles and loads while it runs
  (`docs/plugins.md`).
- **Posing by goals.** A model says where a hand should be more easily than it finds four angles. The rig's
  IK controls are that interface. A command that solves several controls for several goals at once (a
  full-body solve) could be added on top, and is not part of this design.

## Other hosts
- **An Unreal host registers neither module.** Sequencer owns animation there, and Control Rig owns rigs.
  - What such a host takes from a document is data: a skeleton, a binding, curves. It reads them as it reads
    any block, with the kit registered or from the placeholder's schema.
- **A host with its own renderer** uses the CPU results, or deforms by itself from the palette and the
  mesh's attributes ([part 4](04-deformation.md)).
- **A browser host** runs everything inline when it has no pool of threads, with the same results.

## Animation from other programs
Importers are kits or host code, not part of coredcc: most formats need a parser from outside, which the
rule on third-party libraries keeps out of coredcc.

| What | glTF | FBX | USD | Here |
|---|---|---|---|---|
| Joints | nodes of a skin | limb nodes | `UsdSkelSkeleton` | a `coredcc.Skeleton` |
| Bind matrices | `inverseBindMatrices` | clusters | `bindTransforms` | `SkinBinding.inverseBind` |
| Influences | `JOINTS_n`, `WEIGHTS_n`, four at a time | clusters, any number | `jointIndices`, `jointWeights` | `skin.joints`, `skin.weights`, K for a mesh |
| Shapes | morph targets | blend shapes, with stages | `UsdSkelBlendShape`, with stages | shapes of the mesh |
| Curves | samplers: STEP, LINEAR, CUBICSPLINE | curves with tangents and weights | time samples | keys, or samples |
| Rotations | quaternions | Euler, with pre- and post-rotation | quaternions | either; `core.transform.fbx` has the pre- and post-rotations |

- **An imported character has a rig without a graph:** a control for each joint ([part 3](03-rigs.md)). It
  plays at once, and a rigger can add a graph later.
- **Rig logic doesn't travel.** No exchange format carries constraints and solvers that another program
  understands. Going out, a rig is baked: joint transforms sampled at each frame.
- **glTF is the first format,** since forgedcc can read JSON and buffers with its own code.
- **Rates differ between files.** Keys are in ticks, so a 30 fps clip in a 24 fps scene keeps its keys
  where they were in time.

## Mechanisms that a graph generates
UberTopo's procedural graphs can place parts with joints of one degree of freedom (`fastened`, `revolute`,
`slider`), whose values are inputs of a run.

- **Animating such a value is a driven member:** a curve or a rig's number drives the input, as it drives any
  `Animatable` member.
- **Each frame is then a changed run of the graph.** That is fast for small results and slow for large ones:
  UberTopo measured 0.2 to 0.6 s for an operation over 100,000 rows.
- So this works today for a door, a crane or a drawbridge, and not for a scene of thousands of moving parts.
- **A faster way is UberTopo's to design:** a run that gives each moving part as a copy with a transform
  would let a value change only transforms, with no geometry made again. This design asks nothing more of it
  than that the joints' values can be driven.
