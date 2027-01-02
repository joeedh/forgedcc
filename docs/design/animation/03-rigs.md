# 3. Skeletons and rigs

This part describes what a character is in a document, what an animator moves, how a rig's graph becomes a
program, and how the program runs. Decision 14 places the skeletal system in coredcc: "The skeletal system
lives in coredcc, and the code that deforms geometry in UberTopo."

Part of [the animation and rigging design](README.md). Nothing here is built.

## A character in a document

| Record | Kind | What it holds | How many |
|---|---|---|---|
| `coredcc.Skeleton` | block | joints: names, parents, rest transforms | one for each kind of character |
| `coredcc.Rig` | block | a skeleton, controls, sockets, a graph | one for each kind of character |
| the rig's graph | `coredcc.GraphDef` of kind `rig` | the nodes that turn control values into joint transforms, and the rig's named inputs and outputs | one for each rig |
| `coredcc.Pose` | attachment on an object | that character's control values and input bindings | one for each character |
| `coredcc.Animation` | attachment on an object | its layers of actions ([part 2](02-curves-and-actions.md)) | one for each character |

- **A character is an object whose data is a rig.** The scene sees one object with one transform.
- **Two objects with the same rig are two characters.** They share the compiled program, and each has its own
  pose and animation.
- **A mesh that the character deforms is an object of its own,** bound to the character's object
  ([part 4](04-deformation.md)).
- A rig may have **no graph**. In a rig without a graph, each joint has a control of its own. An imported glTF
  character gets such a rig and plays without anyone building a graph.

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
  outliner, and it is a candidate for picking and for undo. An `Object` may take 384 bytes, and a file loads
  at most 1,048,576 blocks by default (`LoadLimits`).
- **A character would be hundreds of blocks.** Copying, linking or caching one character would mean finding
  all of its blocks first.

The cost of this choice is that a joint can't be parented to, selected or keyed as an object. Controls and
sockets (below) provide those abilities where they are needed.

## A skeleton
- **Joints are kept in one list, in depth-first order:** each joint comes after its parent, and everything
  below a joint follows the joint without a gap. The commands keep that order.
  - One loop over the list computes every joint's transform in the rig's space.
  - A limb is one range of the list. A pass that brings a limb's matrices up to date runs over that range
    and stops at its end. ozz-animation orders its joints this way, and its pass takes such a range
    (`runtime/skeleton.h`, `runtime/local_to_model_job.h`).
  - The first three versions of this design asked only that a joint comes after its parent.
- A joint has:
  - a name, unique in the skeleton, and its **former names**;
  - the index of its parent, or none;
  - a rest transform relative to its parent: a translation, a rotation as a quaternion, and a scale, in
    doubles;
  - a flag that stops the joint from inheriting its parent's scale. FBX rigs and stretchy limbs need the
    flag. The `Rrs` inherit type of `core.transform.fbx` has the same meaning.
- **Transforms inside a rig are relative to the character's object.** This document calls that space the
  rig's space.
- Commands: `core.skeleton.addJoint`, `removeJoint`, `reparent`, `rename`, `setRest`, `mirror`, `orient`.

### Names that change
Actions and skin bindings refer to joints and controls by name, so a rule for renamed parts is needed.

- **Former names let a rig change under finished animation.** A renamed joint or control still answers to its
  old name in actions and skin bindings. Files do the same for renamed fields.
- **The current and former names of a rig's parts form one set, and no name is in the set twice.** A command
  that renames or adds a part refuses a name that is another part's current or former name. `FieldLayout` has
  the same rule for fields: it refuses an `oldName` that is the name of a def (`lib/field_layout.h`).
  - Without the rule a curve could bind to the wrong part with no diagnostic. If `hand_L` were renamed and a
    new control took the name `hand_L`, the old curves would move the new control.
  - A caller can drop a former name on purpose, which frees the name.
- **Two parts swap names through one command that takes a list of pairs.** The command leaves no former
  names. In the same undo step it rewrites everything in the Library that holds one of the names:
  - the string inputs of the rig's graph, and the joint names in the rig's sockets;
  - the poses of the characters that use the rig, and the rig's sets of controls;
  - the poses of other characters that bind an input to one of this rig's joints or sockets;
  - the masks of layers that list names. A mask may also be a list of patterns (`*_L`, for example), and a
    pattern can't be rewritten. The command's result lists the patterns that match a swapped name;
  - the joint lists of skin bindings;
  - the channels of actions. The command rewrites an action that a character of this rig is bound to, and an
    action whose slot's note names the rig. It can't tell whether any other action means this rig, and it
    can't rewrite an action in another file. Its result lists both kinds.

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
- With animation, a channel's evaluated value is the value of its curves, or the held value while the channel
  is held ([part 1](01-driven-values.md), "Editing a driven value").

## The rig's graph
- **The rig's graph is a coredcc `GraphDef`.** People edit it with the existing graph commands and graph
  editor. No second graph editor is built, in line with decision 11.
- **The graph has a compiled kind, `rig`,** as a shading network has the kind `render.shader`. The node types
  of the kind have no kernel for `graph/`, and `GraphInstance` never evaluates the graph.
- **Sockets use the built-in types** float, int, bool, vec3, quat, mat4, string and enums, and two named
  payload types:
  - `rig.transform`: a translation, a rotation and a scale.
  - `rig.pose`: the transforms of all joints. A link of this type carries the pose as it is after the node
    that the link comes from.
- **A group serves as a rig component.** An arm, a leg or a spine is a group with an interface, and a
  character's graph uses several groups. People, scripts and kits make them.
- **`graph.foreach` can't be used,** as in every compiled kind. Five fingers are five group nodes.

### A pose flows through the graph
- **A node that sets joints takes a pose and gives a pose.** A node that reads a computed joint takes the pose
  that it reads the joint from. So the links say in which order joints are written and read, and no node
  depends on another node through a joint's name alone.
  - `rig.rest` gives the rest pose, and the graph's output takes the final pose.
  - `rig.merge` joins two branches that set different joints. Two branches that set the same joint give a
    diagnostic.
- **A pose link costs a running program almost nothing.** An instance keeps its joints in one array, and the
  compiler turns the pose links into an order of operations on that array. Where a node reads a joint's value
  from before a later write, the compiler keeps the older value in a register.
- **The rig's inputs and outputs are those of the graph's interface.** The inputs of the interface are the
  rig's named inputs (`ground`, `weapon`, `lookAt`). The outputs are the final pose and the rig's named
  numbers.
- **The compiler flattens the graph from one root, the graph's output node.** `flattenGraph` accepts as a
  root "a kernel node …, a foreach node, or the `graph.output` node" of the def itself (`graph/flat.h`), so a
  node inside a group can never be a root. Everything that a component contributes therefore leaves the
  component through the component's outputs.
  - An earlier version of this design used sink nodes as roots. The first pressure test showed that a sink
    inside a group can't be one.

### Names inside components
- **A joint's or a control's name is a string input of the node that uses the name.** Five fingers are five
  nodes of one group, so the group's def can't hold their names. Each finger's node passes its names in
  through the group's interface.
- **`flattenGraph` treats a string as structure:** "a program can't take one as a uniform", and a string is
  part of the structure key (`graph/flat.h`). A changed name therefore compiles a new program. That is right
  for a rig, because the compiler turns each name into an index.
- **A name set on a group node reaches the node inside the group.** The flat view describes such an input as
  "A literal set on the node at `origin`: this node, or a group node it sits under whose input feeds this
  one" (`graph/flat.h`). So `graph/` needs no change for names.

### Node families
The node names in the table are proposals. The table shows which kinds of node a rig needs.

| Family | Nodes | What they do |
|---|---|---|
| Sources | `rig.rest`, `rig.control`, `rig.joint.get`, `rig.time`, `rig.bound` | the rest pose, a control's transform and channels, a joint's transform in a pose, the time, whether a pose binds an input |
| Transforms | `rig.compose`, `rig.invert`, `rig.blend`, `rig.split`, `rig.join`, `rig.swingTwist` | products, inverses, weighted mixes, parts of a transform |
| Constraints | `rig.aim`, `rig.parent`, `rig.childOf`, `rig.point`, `rig.orient`, `rig.scale`, `rig.limit` | each with an offset and a weight |
| Chains | `rig.fk`, `rig.ik.twoBone`, `rig.ik.chain`, `rig.ik.spline`, `rig.twist`, `rig.ribbon` | forward chains, a limb with a pole and stretch, a chain of any length, joints along a curve, twist spread over joints. Each takes a pose and gives a pose |
| Numbers | `rig.math`, `rig.remap`, `rig.curve`, `rig.rbf`, `rig.switch` | arithmetic, a range to a range, a curve as a function, a reader of poses, a choice |
| Spaces | `rig.space` | a control's transform in the space that an enum channel names |
| Poses | `rig.joint.set`, `rig.merge` | a joint's transform set in a pose, two poses joined |

- **`rig.childOf` makes a control or a joint follow a parent that the graph chooses,** as Blender's Child Of
  constraint does. Its result is `parent · inverse · child`.
  - The parent is usually an input of the rig that a pose binds to an object ("What a rig reads from
    outside", below). So a hand can follow a prop, a vehicle or another character's socket.
  - The child keeps its own channels under the parent, and curves on them still work. `rig.parent` differs:
    it puts its target at a fixed offset from the parent.
  - `inverse` is an input of the node. A command sets it to the inverse of the parent's transform at the
    current pose, so the child doesn't jump when the node starts to act.
  - The node has a switch for each axis of the parent's location, rotation and scale, as Blender's
    constraint has. A part that is switched off is taken out of the parent's transform and out of
    `inverse`. So a prop can follow a hand's place and not its turning.
  - A rig that wires `inverse` to an input of the graph's interface gets a value for each character, which
    the character's pose holds. A literal on the node is one value for every character of the rig.
- **`rig.ik.twoBone` has an output that says whether its goal was in reach.** A rig can give that output out
  as a named number, and a model that poses by goals reads it ([part 6](06-hosts-and-agents.md)).
  - The node also has an input that softens the end of the limb's reach, so that an arm doesn't snap
    straight when its goal moves away. ozz-animation's solver has both (`runtime/ik_two_bone_job.h`).
- **An iterative solver runs a fixed number of iterations,** so a pose is the same on every thread and on
  every run.
- **`rig.curve` holds a curve of the kind that part 2 describes,** as a value parameter of the node
  (`NodeTypeDef::valueParam`). The curve's segments go into a table of the rig's values, so an edit of the
  curve compiles nothing. Maya calls this a driven key.
- **`rig.switch` evaluates only the input it selects,** where the program is sure to compute the selector
  first ("From graph to program", step 4). The rig's compiler can arrange that, although `graph/` has no
  lazy inputs. Any other operation behind the switch runs every time, and the switch ignores its result.
- **`rig.time` marks a program as depending on the time.** A program without `rig.time` runs again only when
  its inputs change.

## From graph to program
The rig's compiler is the third user of compiled kinds, after forgedcc's shader compiler and UberTopo's bridge
to its procedural evaluator.

1. **Flatten.** `flattenGraph(def, roots)` gives the nodes in dependency order, with groups expanded and
   conversions named. The root is the graph's output node.
2. **Lower.** Each node type has a function that turns a node into one or more operations on typed registers.
   Names become indices in this step.
3. **Optimize.**
   - Merge operations that have the same kernel and read the same registers.
   - Move the operations that read only constants into a phase of their own. That phase runs once for each
     table of constants, and not on each frame.
   - Fuse runs. A chain of products along joints becomes one operation over a range of joints, and the
     skeleton's pass from local space to the rig's space is one operation.
   - Mark the operations behind each input of a `rig.switch`, so that the interpreter skips the inputs that
     were not selected.
4. **Find the phases** ([part 5](05-evaluation-and-speed.md), "Cycles").
   - Work out the set of the rig's inputs from outside that each operation depends on. An operation that
     reads a joint's local transform depends on the operation that last wrote it. An operation that reads
     a joint's matrix in the rig's space depends also on the operations that wrote the joints above.
   - Put the operations that have the same set into one run of the program, a phase. Order the phases so
     that each comes after every phase whose set is a part of its own.
   - An operation is sure to run before another when both are in one phase, or when its phase's set is a
     part of the other's. The scheduler may run two phases in either order when neither set is a part of
     the other.
   - Cut an operation over a range of joints where the range crosses into another phase. The pass from
     local space to the rig's space becomes one pass for each phase.
   - Keep the mark of an operation behind a `rig.switch` only when the selector is sure to run before the
     operation.
   - Record the phase that computes each joint's final matrix, and the phase that computes each named
     number. The constant phase is no unit, so what it computes is recorded with the phase whose set is
     empty.
5. **Allocate registers.** Registers go into flat arrays by type, and a register is reused once its value is
   no longer needed.
   - A register is reused only inside a phase. A value that one phase writes and another phase reads keeps
     its register to the end of the program.
   - The joints' arrays hold each joint's final transform and matrix. A value of a joint that the graph
     writes over further along goes to the array only when its write and every read of it are sure to run
     before the operation that writes over it. Otherwise the value goes to a register, and a value that
     nothing reads is not written.
   - With these rules, a program gives the same result in every order that the scheduler may choose.

`flattenGraph` already gives a compiler most of what it needs to keep a program up to date cheaply:
- **`structureHash()` identifies the graph's part of a program.** A host "that adds its own inputs … hashes
  them with this" (`graph/flat.h`).
- **The rig's compiler adds the rig's own structure to that hash,** because it turns names into indices. The
  rig's own structure is:
  - the skeleton's joints: their names, their parents and their order;
  - the rig's controls: their names, parents, transform types and custom channels;
  - the rig's sockets.
- **A program is compiled again only when the combined hash changes.** Two rigs with equal graphs and equal
  structure share a program.
- **`values()` lists the graph's values that may change without a new program:** value parameters, the
  number literals of sockets, and the defaults of the interface's inputs. They fill the program's table of
  constants, so dragging a number compiles nothing.
  - A string literal is structure. An enum literal is structure as well: "An enum's value is a String"
    (`graph/socket_type.h`). Changing either compiles a new program.
  - An enum channel of a control (`space`, for example) is not a literal. Its value comes in with the
    control's channels and changes without a compile.
- **A joint's rest transform and a control's offset, defaults and limits are values too.** They are in a
  table of the rig's values, and an edit of one compiles nothing.
- **`current(root)`** says whether a flattened view is out of date.

**The compiler folds no value into the program.** `graph/flat.h` warns that a host that folds a value "has a
program that depends on that value, which the key leaves out. It adds the folded values to its own hash, or it
doesn't fold."
- The rig's compiler doesn't fold. The phase of constant operations gives the same saving at run time, and
  the program stays a function of structure alone: the graph's and the rig's.
- Merging never depends on a value either. Two constants with equal values are two registers.
- An earlier version of this design folded constants and merged equal ones. The first pressure test showed
  that this contradicts "dragging a parameter compiles nothing".

```cpp
struct RigOp {                 // 16 bytes
  uint16_t kernel;             // which function
  uint16_t count;              // for a kernel that works on a run of registers
  uint32_t a, b, c;            // registers, or where its operands start
};

struct RigPhase {              // a run of operations that depend on the same inputs from outside
  uint32_t firstOp, opCount;
  InputSet inputs;             // which inputs of the rig
};

struct RigProgram {            // immutable; every instance of the rig shares it
  Vector<RigOp> ops;           // in the order they run
  Vector<uint32_t> operands;
  RegisterCounts registers;    // how many floats, vec3s, quats, transforms, matrices
  Vector<RigPhase> phases;     // the constant phase first; then each phase after the phases it reads
  Vector<uint16_t> jointPhase; // for each joint, the phase that computes its final matrix
  Vector<uint16_t> numberPhase;    // the same for each named number
  Vector<ControlInput> controls;   // which register a control's channels fill
  Vector<ExternalInput> inputs;
  Hash128 structure;           // the graph's structureHash() with the rig's own structure
};

struct RigValues {             // immutable; made again when a value changes
  Vector<float> constants;     // literals and value parameters, then what the constant phase computed
  Vector<float> tables;        // the segments of each rig.curve
  Vector<float> rest;          // joints' rest transforms; controls' offsets, defaults and limits
};
```

The sketch shows the shape of the program, not its final layout.

- **A kit or a C++ plugin can add a node type of the kind,** with the node's lowering function and, if
  needed, a new kernel. forgedcc's plugins already add node types to procedural graphs
  (`docs/plugins/graph-nodes.md`), and rig nodes would use the same mechanism.
- **A script builds a rig out of nodes, and no script runs inside a rig.** A kernel written in a script would
  be bound to the script's thread and would be slow. Shading networks have the same restriction.

## Running a program
- **The loop is `for (op : ops) kernels[op.kernel](op, registers)`.**
  - A kernel is a plain function over registers.
  - A step makes no virtual call for a value, boxes no value and allocates nothing.
  - A whole instance runs all phases in the program's order. An instance that lies on a cycle runs one
    phase for each of its units ([part 5](05-evaluation-and-speed.md), "Cycles").
- **Registers are flat arrays:** floats, vectors, quaternions, transforms (a translation, a quaternion and a
  scale, which is ten floats), and 3×4 matrices for the places where shear must be kept.
- **Numbers inside a rig are 32-bit floats,** relative to the character's object.
  - A character is a few metres across, and a float resolves well under a micrometre at that size.
  - The character's own place in the world stays in doubles, in the scene's evaluator.
  - An input from outside (a target 2 km from the origin, for example) is brought into the rig's space in
    doubles before it enters a register.
- **Control channels come in as doubles.** The first operations that read them convert them to floats.
- **A joint's matrix in the rig's space goes out of date when an operation writes a joint above it.** An IK
  solver reads the matrices above its chain and writes rotations, and every joint below the chain then has
  an old matrix.
  - The compiler puts a pass over the range of those joints before the next operation that reads one of
    them. It knows which joints each operation reads and writes, and depth-first order makes the joints
    below a chain one range.
  - ozz-animation's solvers work the same way: they return corrections to local rotations, and the caller
    converts the changed part of the skeleton again.
  - How many such passes a hero's program has is not known, and the target below doesn't count them.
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
  - a version that moves when any of these results moves. An instance that lies on a cycle has a version
    for each phase ([part 5](05-evaluation-and-speed.md), "Cycles").

- **A hero's instance is about 120 KB, and its registers come on top.** The sum is 40 KB for 5,000 channel
  values, 24 KB for the local transforms of 600 joints, 29 KB for their matrices, and 29 KB for the two
  matrices of each of 300 controls.
- **Instances of one program can be evaluated in parallel.** Each instance needs only its own buffers, so a
  crowd with one rig is a parallel loop over instances. The layout would also allow one operation to run over
  several instances with SIMD. This design doesn't include that.

## What a rig reads from outside
- **A rig names its inputs in its graph's interface:** `ground`, `weapon`, `lookAt`, each a transform or a
  number. The names are part of the rig, because the program is shared.
- **A pose binds each input** to an object, to a joint or socket of another character, or to nothing. An
  unbound input has the default of its interface socket. The default of a transform is a place in the
  rig's space.
- **A graph can ask whether an input is bound,** with `rig.bound`. An arm then follows its goal only while
  a pose binds one. The answer comes from the pose and waits for nothing.
- Each binding is a dependency between two evaluated things ([part 5](05-evaluation-and-speed.md), "Units").
- **A binding to another character's joint or socket reads the joint's final matrix.** It waits for the
  whole character. If that character lies on a cycle, it waits for one phase of the character: the phase
  that computes the joint's final matrix ([part 5](05-evaluation-and-speed.md), "Cycles").
  - The binding waits for the other character's object as well, because the matrix is relative to that
    object.
  - The compiler records that phase for each joint. It can do so because joint names and the joints'
    parents are structure.
  - A binding never reads a joint as it was part of the way through the program. An instance keeps one
    final matrix for each joint.
- **An input that is a place in the world is brought into the rig's space** with the inverse of the
  character's world transform, in doubles. So the character's world transform has to be final before the rig
  runs ([part 1](01-driven-values.md), "The order of sources in a frame").

## What a rig gives
- **Joint transforms,** to the code that deforms by them ([part 4](04-deformation.md)).
- **Named numbers.** Each output of the graph's interface other than the pose is a named number. A pose may
  bind a named number to any `Animatable` member by datapath (a shape's weight or a material's wetness, for
  example). The rig then acts as the second source of driven values ([part 1](01-driven-values.md)).
  - A named number can't drive a channel of a control, and the command refuses such a binding. A rig reads
    its controls before any rig has its numbers, and a control is not an input that a phase could wait
    for.
  - A named number may drive a channel of an object's transform. The object then waits for the phase that
    computes the number ([part 5](05-evaluation-and-speed.md), "Cycles").
- **Sockets.** A socket is a named place on the character: a joint and an offset. The rig's block holds its
  sockets as records, and no node makes one. An object is attached to a socket by a `coredcc.Attach`
  attachment, which names the character's object and the socket.
  - The attached object is a child of the character's object.
  - The rig's source drives the attached object's channels. Each frame it computes them from the socket's
    transform, with `setWorld(…, Closest)` of the object's transform type.
  - `setWorld` with `Closest` counts an object as `approximate` when the object's type can't reach the
    transform (`scene-evaluation.md`). A command returns that count to its caller. A source has no caller, so
    the rig's source keeps a diagnostic on the attachment.
  - So a prop in a hand is an ordinary object to the scene, to picking and to a renderer. For attaching,
    `scene/` needs only the list of providers that every new source needs ([part 1](01-driven-values.md)).
  - `core.transform.trs` can't represent shear. An attached object that needs shear uses
    `core.transform.matrix`.
  - **An object follows a joint through a socket.** A joint is not an object, so an object can't name a
    joint as its parent ("Why joints are not objects", above).
  - A graph node could do the same with more freedom: a `drive/` node that gives a joint's or a socket's
    transform in the world to a driver graph, which then drives an object in any way it likes. This design
    doesn't include that node. The owner named it as a later option.

## Working with controls
- **Drawing:** the rig module implements `OverlayDrawable`. It writes each control's shape into the DrawList
  from the instance's results.
- **Picking and selecting:** controls are parts of the character's object. A pick returns the object and the
  number of a control. The pose stores which controls are selected.
  - Two characters may share a rig and differ in pose, so picking and drawing are answered for the object
    and not for the object's data block. How the two capabilities reach the object is open.
- **Moving:** today's `TransformableElements` moves points only (it gathers positions and sets positions). A
  control also rotates and scales, and it has the channels of a transform type.
  - Proposed: a capability `TransformableParts`. A block lists its selected parts, each with a transform
    type, its channels and its parent's state. The tool applies a `TransformDelta` with the type's
    `applyDelta`, as `core.object.applyDelta` does for objects.
  - The parent's state of each control comes from the instance's results.
- **Writing:** a move of a control is an edit of evaluated values ([part 1](01-driven-values.md), "Editing a
  driven value"). A channel that curves drive gets a hold, and a channel without curves gets its stored value
  written. While a drag runs, the writes go through the command's interactive slot, so a drag is one undo
  step.
- **Commands on poses:** `core.rig.pose.reset`, `mirror`, `copy`, `paste`, `matchIkFk`, and `matchSpace`,
  which changes a control's space and keeps the control where it is.
  - `matchIkFk` and `matchSpace` also take a range of frames. They then match and key the controls at
    every frame of the range, or at those that have a key. The poses come from the call that fills the
    cache ([part 5](05-evaluation-and-speed.md), "The pose cache").
  - Without the range, a change of space in the middle of a shot keeps one frame in place and moves every
    other frame. Blender meets the same need by keying a transform as it is after its constraints.
- **A saved pose is stored as an action with one key for each channel,** so a library of poses needs no
  record type of its own. The rig module uses the animation module for saved poses.

## Building a rig
- Commands edit the blocks: `core.skeleton.*`, and `core.rig.control.add`, `remove`, `rename`, `setShape`,
  `core.rig.socket.add`, `remove`.
- The existing graph commands edit the rig's graph, and its interface with the named inputs and outputs.
- **An agent builds a rig as it builds a shading network:** it edits blocks and a `GraphDef` from a script.
- Ready-made parts (a limb, a spine, a face) are groups in a library file, which a kit can supply. They are
  not part of coredcc.
- coredcc's task list has commands to copy, paste and group nodes as "tracked, without a plan yet". Building
  rigs would use those commands as much as building procedural graphs does.
