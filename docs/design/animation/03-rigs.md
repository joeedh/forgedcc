# 3. Skeletons and rigs

This part describes what a character is in a document, what an animator moves, how a rig's graph becomes a
program, and how the program runs. Decision 14 places the skeletal system in coredcc: "The skeletal system
lives in coredcc, and the code that deforms geometry in UberTopo."

Part of [the animation and rigging design](README.md). Nothing here is built.

## A character in a document

| Record | Kind | What it holds | How many |
|---|---|---|---|
| `coredcc.Skeleton` | block | joints: names, parents, rest transforms | one for each kind of character |
| `coredcc.Rig` | block | a skeleton, controls, a graph, named inputs and outputs | one for each kind of character |
| the rig's graph | `coredcc.GraphDef` of kind `rig` | the nodes that turn control values into joint transforms | one for each rig |
| `coredcc.Pose` | attachment on an object | that character's control values and input bindings | one for each character |
| `coredcc.Animation` | attachment on an object | its layers of actions ([part 2](02-curves-and-actions.md)) | one for each character |

- **A character is an object whose data is a rig.** The scene sees one object with one transform.
- **Two objects with the same rig are two characters.** They share the compiled program, and each has its own
  pose and animation.
- **A mesh that the character deforms is an object of its own,** bound to the character's object
  ([part 4](04-deformation.md)).
- **A rig may have no graph.** Each joint then has a control of its own. An imported glTF character gets such
  a rig and plays without anyone building a graph.

## Why joints are not objects
coredcc could hold a joint as an object with a parent, as Maya does. This design doesn't, for these reasons:

- **The scene pass costs about 0.2 µs for each object** when the time changes (21.3 ms for 100,000 objects,
  `scene-evaluation.md`). A hero with 600 joints and 300 controls would be 900 objects. A crowd of 100 such
  characters would be 90,000 objects and 19 ms a frame before any rig math. A joint in a flat array costs one
  matrix product.
- **Every relation between joints would go through `graph/`.** An IK chain or a constraint would be a driver
  graph. The graph evaluator takes about 0.8 µs for a node, runs on the main thread only, and allocates heap
  memory for a matrix on a socket (`graph-evaluation.md`, `graph/value.h`). Decision 10 keeps that evaluator
  "for the small graphs that drive a scene".
- **Every joint would be a block.** A block has an id, relations, an entry in the scene's BVH and a row in an
  outliner, and it is a candidate for picking and for undo. An `Object` may take 384 bytes, and a file may
  hold 1,048,576 blocks.
- **A character would be hundreds of blocks.** Copying, linking or caching one character would mean finding
  all of its blocks first.

The cost of this choice is that a joint can't be parented to, selected or keyed as an object. Controls and
sockets (below) provide those abilities where they are needed.

## A skeleton
- **Joints are kept in one list, and each joint comes after its parent.** The commands keep that order. So one
  loop over the list computes every joint's transform in the rig's space.
- A joint has:
  - a name, unique in the skeleton, and its **former names**;
  - the index of its parent, or none;
  - a rest transform relative to its parent: a translation, a rotation as a quaternion, and a scale, in
    doubles;
  - a flag that stops the joint from inheriting its parent's scale. FBX rigs and stretchy limbs need the
    flag. The `Rrs` inherit type of `core.transform.fbx` has the same meaning.
- **Former names let a rig change under finished animation.** A renamed joint or control still answers to its
  old name in actions and skin bindings. Files do the same for renamed fields.
- **Transforms inside a rig are relative to the character's object.** This document calls that space the
  rig's space.
- Commands: `core.skeleton.addJoint`, `removeJoint`, `reparent`, `rename`, `setRest`, `mirror`, `orient`.

## Controls
A control is the thing that an animator selects, moves and keys.

| Field | What it is |
|---|---|
| name | unique in the rig, with former names |
| parent | another control, a joint, or the rig's root. The control's channels are in the parent's space unless the graph says otherwise |
| transform type | `core.transform.trs` by default |
| offset | where the control rests in its parent, so that channels at their defaults mean the rest pose |
| defaults, limits, locks | for each channel |
| custom channels | property definitions: `ikFk` from 0 to 1, `space` as an enum, `footRoll` |
| shape | what is drawn and picked: a named outline, a size, a color, an offset |

- **A control has the channels of a transform type.** So controls get the existing rotation orders and
  quaternions, and a gizmo can move a control with the type's `applyDelta` and `setWorld`, as it moves an
  object.
  - The program has fast code for `core.transform.trs` and `core.transform.matrix`.
  - A control of any other type is evaluated through `TransformModel::evaluate`. That function is pure:
    `EvalContext` has "no Library, Runtime or Context". A model written in a script is bound to the script's
    thread, so a rig that uses such a model runs on the main thread.
- **A rig has named sets of controls,** which are used for selecting, for keying, and for a layer's mask.

## A pose
A pose is an attachment on a character's object. It holds:
- The stored value of each control's channels, in doubles, and of each control's custom channels.
- The binding of each of the rig's named inputs (below).
- The values of controls that the rig no longer has. They are kept as they were read, so that a rig can be
  changed and changed back without losing them.

The members of a pose are datapaths, and they are `Animatable`:
`objects["hero"].pose.controls["hand_L"].location`, `…controls["hand_L"].custom["ikFk"].value`.

- A character without animation is posed by its stored values.
- With animation, the evaluated value of a channel is the curve's value, or the stored value while the channel
  is held ([part 1](01-driven-values.md), "Editing a driven value").

## The rig's graph
- **The rig's graph is a coredcc `GraphDef`.** People edit it with the existing graph commands and graph
  editor. No second graph editor is built, in line with decision 11.
- **The graph has a compiled kind, `rig`,** as a shading network has the kind `render.shader`. The node types
  of the kind have no kernel for `graph/`, and `GraphInstance` never evaluates the graph.
- **Sockets use the built-in types** float, int, bool, vec3, quat and mat4, enums, and one named payload type,
  `rig.transform` (a translation, a rotation and a scale).
- **A group serves as a rig component.** An arm, a leg or a spine is a group with an interface, and a
  character's graph uses several groups. People, scripts and kits make them.
- **`graph.foreach` can't be used,** as in every compiled kind. Five fingers are five group nodes.

### Node families
The node names in the table are proposals. The table shows which kinds of node a rig needs.

| Family | Nodes | What they do |
|---|---|---|
| Sources | `rig.control`, `rig.joint.rest`, `rig.input`, `rig.time` | a control's transform and channels, a joint's rest transform, a named input from outside, the time |
| Transforms | `rig.compose`, `rig.invert`, `rig.blend`, `rig.split`, `rig.join`, `rig.swingTwist` | products, inverses, weighted mixes, parts of a transform |
| Constraints | `rig.aim`, `rig.parent`, `rig.point`, `rig.orient`, `rig.scale`, `rig.limit` | each with an offset and a weight |
| Chains | `rig.fk`, `rig.ik.twoBone`, `rig.ik.chain`, `rig.ik.spline`, `rig.twist`, `rig.ribbon` | forward chains, a limb with a pole and stretch, a chain of any length, joints along a curve, twist spread over joints |
| Numbers | `rig.math`, `rig.remap`, `rig.curve`, `rig.rbf`, `rig.switch` | arithmetic, a range to a range, a curve as a function, a reader of poses, a choice |
| Spaces | `rig.space` | a control's transform in the space that an enum channel names |
| Sinks | `rig.joint.set`, `rig.output`, `rig.socket` | a joint's transform, a named number, a named place to attach to |

- **An iterative solver runs a fixed number of iterations,** so a pose is the same on every thread and on
  every run.
- **`rig.curve` holds a curve of the kind that part 2 describes,** in a parameter of the node. Maya calls this
  a driven key.
- **`rig.switch` evaluates only the input it selects.** The rig's compiler can arrange that, although `graph/`
  has no lazy inputs.
- **`rig.time` marks a program as depending on the time.** A program without `rig.time` runs again only when
  its inputs change.

## From graph to program
The rig's compiler is the third user of compiled kinds, after forgedcc's shader compiler and UberTopo's bridge
to its procedural evaluator.

1. **Flatten.** `flattenGraph(def, roots)` gives the nodes in dependency order, with groups expanded and
   conversions named. The roots are the sinks.
2. **Lower.** Each node type has a function that turns a node into one or more operations on typed registers.
3. **Optimize.**
   - Fold constants.
   - Drop operations that no sink needs.
   - Merge equal operations.
   - Fuse runs. A chain of products along joints becomes one operation over a range of joints, and the
     skeleton's pass from local space to the rig's space is one operation.
   - Mark the operations behind each input of a `rig.switch`, so that the interpreter skips the inputs that
     were not selected.
4. **Allocate registers.** Registers go into flat arrays by type, and a register is reused once its value is
   no longer needed.
5. **Split into phases,** if the rig names any ([part 5](05-evaluation-and-speed.md), "Cycles").

`flattenGraph` already gives a compiler what it needs to keep a program up to date cheaply:
- **`structureHash()` identifies the program.** Two rigs with the same structure share a program, and a
  program is compiled again only when the structure changes.
- **`values()` lists the numbers that may change without a new program:** value parameters and the literals
  of sockets. These numbers fill the program's table of constants, so dragging a parameter compiles nothing.
- **`current(root)`** says whether a flattened view is out of date.

```cpp
struct RigOp {                 // 16 bytes
  uint16_t kernel;             // which function
  uint16_t count;              // for a kernel that works on a run of registers
  uint32_t a, b, c;            // registers, or where its operands start
};

struct RigProgram {            // immutable; every instance of the rig shares it
  Vector<RigOp> ops;           // in the order they run
  Vector<uint32_t> operands;
  RegisterCounts registers;    // how many floats, vec3s, quats, transforms, matrices
  Vector<PhaseRange> phases;
  Vector<ControlInput> controls;   // which register a control's channels fill
  Vector<ExternalInput> inputs;
  Hash128 structure;
};

struct RigValues {             // immutable; made again when a value changes
  Vector<float> constants;
};
```

The sketch shows the shape of the program, not its final layout.

- **A kit or a C++ plugin can add a node type of the kind,** with the node's lowering function and, if
  needed, a new kernel. forgedcc's plugins already add, replace and remove node types of procedural graphs
  (`docs/plugins/graph-nodes.md`), and rig nodes would use the same mechanism.
- **A script builds a rig out of nodes, and no script runs inside a rig.** A kernel written in a script would
  be bound to the script's thread and would be slow. Shading networks have the same restriction.

## Running a program
- **The loop is `for (op : ops) kernels[op.kernel](op, registers)`.**
  - A kernel is a plain function over registers.
  - A step makes no virtual call for a value, boxes no value and allocates nothing.
- **Registers are flat arrays:** floats, vectors, quaternions, transforms (a translation, a quaternion and a
  scale, which is ten floats), and 3×4 matrices for the places where shear must be kept.
- **Numbers inside a rig are 32-bit floats,** relative to the character's object.
  - A character is a few metres across, and a float resolves well under a micrometre at that size.
  - The character's own place in the world stays in doubles, in the scene's evaluator.
  - An input from outside (a target 2 km from the origin, for example) is brought into the rig's space in
    doubles before it enters a register.
- **Control channels come in as doubles.** The first operations that read them convert them to floats.
- **Target:** a hero with 600 joints and 1,500 operations in 0.5 ms on one thread
  ([part 5](05-evaluation-and-speed.md)). The loop itself costs a few nanoseconds for each operation, so the
  kernels account for most of the time.

## An instance
An instance is the part that each character has for itself, beside the shared program:
- its inputs: the evaluated values of its control channels, and its inputs from outside;
- its registers;
- its results:
  - each joint's local transform;
  - each joint's transform in the rig's space, as a 3×4 matrix of floats;
  - each control's parent space and its own transform, for the gizmo and for drawing;
  - the named numbers;
  - a version that moves when any of these results moves.

- A hero's instance is about 100 KB.
- **Instances of one program can be evaluated in parallel.** Each instance needs only its own buffers, so a
  crowd with one rig is a parallel loop over instances. The layout would also allow one operation to run over
  several instances with SIMD. This design doesn't include that.

## What a rig reads from outside
- **A rig names its inputs:** `ground`, `weapon`, `lookAt`, each a transform or a number. The names are part of
  the rig, because the program is shared.
- **A pose binds each input** to an object, to a joint or socket of another character, or to nothing. An
  unbound input has its default value.
- Each binding is a dependency between two evaluated things ([part 5](05-evaluation-and-speed.md), "Units").

## What a rig gives
- **Joint transforms,** to the code that deforms by them ([part 4](04-deformation.md)).
- **Named numbers.** A pose may bind a named number to any `Animatable` member by datapath (a shape's weight or
  a material's wetness, for example). The rig then acts as the second source of driven values
  ([part 1](01-driven-values.md)).
- **Sockets.** A socket is a named place on the character: a joint and an offset. An object is attached to a
  socket by a `coredcc.Attach` attachment, which names the character's object and the socket.
  - The attached object is a child of the character's object.
  - The rig's source drives the attached object's channels. Each frame it computes them from the socket's
    transform, with `setWorld(…, Closest)` of the object's transform type.
  - So a prop in a hand is an ordinary object to the scene, to picking and to a renderer. Attaching needs no
    change in `scene/`.
  - `core.transform.trs` can't represent shear. An attached object that needs shear uses
    `core.transform.matrix`.

## Working with controls
- **Drawing:** the rig module implements `OverlayDrawable`. It writes each control's shape into the DrawList
  from the instance's results.
- **Picking and selecting:** controls are parts of the character's object. A pick returns the object and the
  number of a control. The pose stores which controls are selected.
  - Two characters may share a rig and differ in pose, so picking and drawing are answered for the object
    and not for the object's data block. A plan has to settle how the capabilities reach the object.
- **Moving:** today's `TransformableElements` moves points only (it gathers positions and sets positions). A
  control also rotates and scales, and it has the channels of a transform type.
  - Proposed: a capability `TransformableParts`. A block lists its selected parts, each with a transform
    type, its channels and its parent's state. The tool applies a `TransformDelta` with the type's
    `applyDelta`, as `core.object.applyDelta` does for objects.
  - The parent's state of each control comes from the instance's results.
- **Writing:** a move writes the pose's stored channels and holds them ([part 1](01-driven-values.md)). While
  a drag runs, the writes go through the command's interactive slot, so a drag is one undo step.
- **Commands on poses:** `core.rig.pose.reset`, `mirror`, `copy`, `paste`, `matchIkFk`, and `matchSpace`,
  which changes a control's space and keeps the control where it is.
- **A saved pose is stored as an action with one key for each channel,** so a library of poses needs no
  record type of its own.

## Building a rig
- Commands edit the blocks: `core.skeleton.*`, and `core.rig.control.add`, `remove`, `rename`, `setShape`,
  `core.rig.input.add`, `core.rig.output.add`.
- The existing graph commands edit the rig's graph.
- **An agent builds a rig as it builds a shading network:** it edits blocks and a `GraphDef` from a script.
- Ready-made parts (a limb, a spine, a face) are groups in a library file, which a kit can supply. They are
  not part of coredcc.
- coredcc's task list has commands to copy, paste and group nodes as "tracked, without a plan yet". Building
  rigs would use those commands as much as building procedural graphs does.
