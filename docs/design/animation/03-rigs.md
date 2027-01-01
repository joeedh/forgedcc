# 3. Skeletons and rigs

What a character is in a document, what an animator moves, how a rig's graph becomes a program, and how that
program runs. Decision 14 puts this in coredcc: "The skeletal system lives in coredcc, and the code that
deforms geometry in UberTopo."

Part of [the animation and rigging design](README.md). Nothing here is built.

## A character in a document

| Record | Kind | What it holds | How many |
|---|---|---|---|
| `coredcc.Skeleton` | block | joints: names, parents, rest transforms | one for each kind of character |
| `coredcc.Rig` | block | a skeleton, controls, a graph, named inputs and outputs | one for each kind of character |
| the rig's graph | `coredcc.GraphDef` of kind `rig` | what turns control values into joint transforms | one for each rig |
| `coredcc.Pose` | attachment on an object | that character's control values and input bindings | one for each character |
| `coredcc.Animation` | attachment on an object | its layers of actions ([part 2](02-curves-and-actions.md)) | one for each character |

- **A character is an object whose data is a rig.** The scene sees one object, with one transform.
- **Two objects with the same rig are two characters.** They share the compiled program, and each has its own
  pose and animation.
- **A mesh that the character deforms is an object of its own,** bound to the character's object
  ([part 4](04-deformation.md)).
- **A rig without a graph is allowed:** each joint then has a control of its own. An imported glTF character
  is this, and plays without anyone building a rig.

## Why joints are not objects
coredcc could hold a joint as an object with a parent, as Maya does. This design doesn't, for these reasons:

- **The scene pass costs about 0.2 µs for each object** when the time changes (21.3 ms for 100,000,
  `scene-evaluation.md`). A hero of 600 joints and 300 controls is 900 objects. A crowd of 100 such
  characters is 90,000 objects and 19 ms a frame before any rig math. A joint in a flat array costs one matrix
  product.
- **Everything between objects would go through `graph/`.** An IK chain or a constraint would be a driver
  graph. That evaluator takes about 0.8 µs for a node, on the main thread only, and a matrix on a socket is a
  block of heap memory (`graph-evaluation.md`; `graph/value.h`). Decision 10 keeps it "for the small graphs that
  drive a scene".
- **Every joint would be a block:** an id, relations, an entry in the scene's BVH, a row in an outliner, a
  candidate for a pick and for undo. An `Object` may take 384 bytes, and a file may hold 1,048,576 blocks.
- **A character couldn't be one thing to copy, link or cache.**

What is lost is that a joint can't be parented, selected or keyed as an object. Controls and sockets (below)
give those back where they are needed.

## A skeleton
- **Joints are in one list, each after its parent.** The commands keep that order. So joint transforms in the
  rig's space come from one loop over the list.
- A joint has:
  - a name, unique in the skeleton, and its **former names**;
  - a parent's index, or none;
  - a rest transform from its parent: a translation, a rotation as a quaternion, and a scale, in doubles;
  - a flag for not inheriting the parent's scale. FBX rigs and stretchy limbs need it, and it is what the
    `Rrs` inherit type of `core.transform.fbx` means.
- **Former names** are why a rig can be updated under finished animation: a renamed joint or control still
  answers to its old name in actions and skin bindings. Files do the same for renamed fields.
- **The rig's space** is the space of the character's object. Every transform inside a rig is relative to it.
- Commands: `core.skeleton.addJoint`, `removeJoint`, `reparent`, `rename`, `setRest`, `mirror`, `orient`.

## Controls
A control is what an animator selects, moves and keys.

| Field | What it is |
|---|---|
| name | unique in the rig, with former names |
| parent | another control, a joint, or the rig's root: the space its channels are in unless the graph says otherwise |
| transform type | `core.transform.trs` by default |
| offset | where it rests in its parent, so that channels at their defaults mean the rest pose |
| defaults, limits, locks | for each channel |
| custom channels | property definitions: `ikFk` from 0 to 1, `space` as an enum, `footRoll` |
| shape | what is drawn and picked: a named outline, a size, a color, an offset |

- **A control's channels are those of a transform type.** So rotation orders and quaternions exist already, and
  a gizmo can move a control with the type's `applyDelta` and `setWorld`, as it moves an object.
  - The program has fast code for `core.transform.trs` and `core.transform.matrix`.
  - Another type is evaluated through `TransformModel::evaluate`, which is pure: `EvalContext` has "no
    Library, Runtime or Context". A model written in a script is bound to its thread, so a rig that uses one
    runs on the main thread.
- **Named sets of controls** belong to the rig: for selecting, for keying, and for a layer's mask.

## A pose
The attachment on a character's object.
- The stored value of each control's channels, in doubles, and of its custom channels.
- What each of the rig's named inputs is bound to (below).
- Values for controls that the rig no longer has, kept as they were read, so that a rig can be changed and
  changed back.

Its members are datapaths, and `Animatable`:
`objects["hero"].pose.controls["hand_L"].location`, `…controls["hand_L"].custom["ikFk"].value`.

- A character without animation is posed by its stored values.
- With animation, the evaluated value of a channel is the curve's, or the stored value while the channel is
  held ([part 1](01-driven-values.md), "Editing a driven value").

## The rig's graph
- **It is a coredcc `GraphDef`,** edited with the commands and the editor that graphs have. No second graph
  editor is built, as decision 11 says for procedural graphs.
- **It is of a compiled kind,** `rig`, as a shading network is of kind `render.shader`. Its node types have no
  kernel for `graph/`, and `GraphInstance` never evaluates it.
- **Sockets:** the built-in float, int, bool, vec3, quat and mat4, enums, and one named payload type,
  `rig.transform`: a translation, a rotation and a scale.
- **Groups are components.** An arm, a leg or a spine is a group with an interface, and a character's graph
  places several. Components are made by people, by scripts and by kits.
- **`graph.foreach` doesn't apply,** as for every compiled kind. Five fingers are five group nodes.

### Node families
The lists are proposals, and a plan would fix them. The point is what kinds of node exist.

| Family | Nodes | What they do |
|---|---|---|
| Sources | `rig.control`, `rig.joint.rest`, `rig.input`, `rig.time` | a control's transform and channels, a joint's rest transform, a named input from outside, the time |
| Transforms | `rig.compose`, `rig.invert`, `rig.blend`, `rig.split`, `rig.join`, `rig.swingTwist` | products, inverses, weighted mixes, parts of a transform |
| Constraints | `rig.aim`, `rig.parent`, `rig.point`, `rig.orient`, `rig.scale`, `rig.limit` | each with an offset and a weight |
| Chains | `rig.fk`, `rig.ik.twoBone`, `rig.ik.chain`, `rig.ik.spline`, `rig.twist`, `rig.ribbon` | forward chains, a limb with a pole and stretch, a chain of any length, joints along a curve, twist spread over joints |
| Numbers | `rig.math`, `rig.remap`, `rig.curve`, `rig.rbf`, `rig.switch` | arithmetic, a range to a range, a curve as a function, a reader of poses, a choice |
| Spaces | `rig.space` | a control's transform in the space that an enum channel names |
| Sinks | `rig.joint.set`, `rig.output`, `rig.socket` | a joint's transform, a named number, a named place to attach to |

- **A solver with iterations has a fixed count of them,** so a pose is the same wherever it is computed.
- **`rig.curve` is the curve of part 2,** kept in a node's parameter. It is what Maya calls a driven key.
- **`rig.switch` evaluates only the side it takes.** The compiler can do that, though `graph/` has no lazy
  inputs.
- **`rig.time` marks a program as depending on the time.** A program without it is computed again only when
  its inputs change.

## From graph to program
The rig's compiler is the third user of compiled kinds, after forgedcc's shader compiler and UberTopo's bridge
to its procedural evaluator.

1. **Flatten.** `flattenGraph(def, roots)` gives the nodes in dependency order, with groups expanded and
   conversions named. The roots are the sinks.
2. **Lower.** Each node type has a function that turns a node into one or more operations on typed registers.
3. **Improve.**
   - Fold what is constant.
   - Drop operations that no sink needs.
   - Merge equal operations.
   - Fuse runs. A chain of products along joints becomes one operation over a range of joints, and the
     skeleton's pass from local to rig space is one operation.
   - Mark the side of each `rig.switch`, so that the side not taken is skipped.
4. **Place.** Registers go into flat arrays by type, and a register is used again once its value is dead.
5. **Split into phases,** if the rig names any ([part 5](05-evaluation-and-speed.md), "Cycles").

What makes this cheap to keep up to date is what `flattenGraph` already gives a compiler:
- **`structureHash()` names the program.** Two rigs with the same structure share a program, and a program
  is made again only when the structure changes.
- **`values()` are the numbers that may change without a new program:** value parameters and the literals of
  sockets. They fill the program's table of constants. Dragging a parameter compiles nothing.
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

The sketch shows the shape, not the final layout.

- **A node type for the kind can come from a kit or a C++ plugin,** with its lowering and, if it needs one,
  a new kernel. At forgedcc's pin, node types of compiled kinds can be replaced and removed, and a plugin can
  have parts besides commands.
- **A script builds a rig out of nodes. It doesn't run inside one.** A kernel written in a script would be
  bound to its thread and slow. That is the same line as for shading networks.

## Running a program
- **The loop is `for (op : ops) kernels[op.kernel](op, registers)`.**
  - A kernel is a plain function over registers.
  - A step has no virtual call for each value and no boxed value, and allocates nothing.
- **Registers are flat arrays:** floats, vectors, quaternions, transforms (a translation, a quaternion and a
  scale: ten floats), and 3×4 matrices where shear has to survive.
- **Numbers inside a rig are 32-bit floats,** relative to the character's object.
  - A character is a few metres across, and a float resolves well under a micrometre at that size.
  - The character's own place in the world stays in doubles, in the scene's evaluator.
  - An input from outside (a target 2 km from the origin) is brought into the rig's space in doubles before
    it enters a register.
- **Control channels come in as doubles** and are converted by the first operations that read them.
- **Target:** a hero of 600 joints and 1,500 operations in 0.5 ms on one thread
  ([part 5](05-evaluation-and-speed.md)). The loop's own cost is a few nanoseconds for an operation, so the
  kernels decide.

## An instance
What one character has, beside the shared program:
- its inputs: the evaluated values of its control channels, and its inputs from outside;
- its registers;
- its results:
  - each joint's local transform;
  - each joint's transform in the rig's space, as a 3×4 matrix of floats;
  - each control's parent space and its own transform, for the gizmo and for drawing;
  - the named numbers;
  - a version that moves when any of these do.

- A hero's instance is about 100 KB.
- **Instances of one program can be evaluated side by side.** Each needs only its own buffers, so a crowd of
  one rig is a parallel loop over instances. The layout also leaves room to run one operation over several
  instances with SIMD, which is not planned.

## What a rig reads from outside
- **A rig names its inputs:** `ground`, `weapon`, `lookAt`, each a transform or a number. The names are in the
  rig, because the program is shared.
- **A pose binds each input** to an object, to a joint or socket of another character, or to nothing, which
  means the input's default.
- Each binding is a dependency between two things that are evaluated ([part 5](05-evaluation-and-speed.md),
  "Units").

## What a rig gives
- **Joint transforms,** to whatever deforms by them ([part 4](04-deformation.md)).
- **Named numbers.** A pose may bind one to any `Animatable` member by datapath. The rig is then the second
  source of driven values ([part 1](01-driven-values.md)): a shape's weight, how wet a material is.
- **Sockets:** named places, each a joint and an offset. An object is attached to one by an attachment,
  `coredcc.Attach`, which names the character's object and the socket.
  - The attached object is a child of the character's object.
  - The rig's source drives its channels: each frame it finds them with the object's transform type,
    `setWorld(…, Closest)`, from the socket's transform.
  - So a prop in a hand is an ordinary object to the scene, to picking and to a renderer. Nothing in `scene/`
    has to change for it.
  - Shear doesn't survive `core.transform.trs`. An object that needs it uses `core.transform.matrix`.

## Working with controls
- **Drawing:** the rig module gives an `OverlayDrawable`, which writes each control's shape into the DrawList
  from the instance's results.
- **Picking and selecting:** controls are parts of the character's object. A pick gives the object and a
  control's number. The selected controls are kept with the pose.
  - Two characters may share a rig and differ in pose, so these questions are answered for the object, not
    for its data block. How the capabilities are hung on the object is for a plan.
- **Moving:** today's `TransformableElements` moves points only: it gathers positions and sets positions. A
  control also turns and scales, and has channels of a transform type.
  - Proposed: a capability `TransformableParts`. A block lists its selected parts, each with a transform
    type, its channels and its parent's state. The tool applies a `TransformDelta` with the type's
    `applyDelta`, which is what `core.object.applyDelta` does for objects.
  - The parent's state of each control comes from the instance's results.
- **Writing:** a move writes the pose's stored channels and holds them ([part 1](01-driven-values.md)). While
  a drag runs, the writes go through the command's interactive slot, so a drag is one undo step.
- **Commands on poses:** `core.rig.pose.reset`, `mirror`, `copy`, `paste`, `matchIkFk`, and `matchSpace`,
  which changes a control's space and keeps it where it is.
- **A stored pose is an action with one key for each channel,** so a library of poses needs no record of its
  own.

## Building a rig
- By commands on the blocks: `core.skeleton.*`, and `core.rig.control.add`, `remove`, `rename`, `setShape`,
  `core.rig.input.add`, `core.rig.output.add`.
- By the graph commands that exist, on the rig's graph.
- **An agent builds a rig as it builds a shading network:** it edits blocks and a `GraphDef` from a script.
- Ready-made parts (a limb, a spine, a face) are groups in a library file, which a kit can supply. They are
  not part of coredcc.
- coredcc's task list has commands to copy, paste and group nodes as "tracked, without a plan yet". Rigs
  would use them as much as procedural graphs do.
