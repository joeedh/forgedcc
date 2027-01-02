# 2. Curves and actions

This part describes the animation data: what is stored, how the data is bound to the blocks it animates, how
layers mix, how the data is compiled and evaluated, and how it is edited and undone.

Part of [the animation and rigging design](README.md). Nothing here is built.

## The two records
- **An action** (`coredcc.Action`, a block) holds curves. An action has no reference to the blocks it
  animates, so one action can move two characters, and a walk can be kept in a library.
- **An animation** (`coredcc.Animation`, an attachment) says which actions animate the block it is attached
  to, and in which layers. Any block may have one: an object, a light, a material, a scene.

For a character, the animation is attached to the character's object. The channels of its actions name the
object's own transform and the controls of the object's pose ([part 3](03-rigs.md)), by datapaths that start
at the object.

## An action

### Slots
- An action has one or more **slots**. Each slot is a set of channels for one kind of thing.
  - A shot's action may have a slot for the hero, one for the camera and one for a lamp.
  - A walk cycle has one slot, and any character with that rig can use it.
- A slot has a name and a note that says what the slot was made for (an object, a rig by name, a block type).
  The note guides a UI and lets binding warn about a mismatch. The note forbids nothing.
- A slot may have **markers**: named times, for the contact of a foot or the start of a cycle.

### Channels
A channel animates one number.

| Field | What it is |
|---|---|
| `target` | a datapath from the block the slot is bound to: `location`, `pose.controls["hand_L"].rotationEuler`, `custom["wet"].value` |
| `component` | which component of a vector member, or none |
| `kind` | FLOAT, INT, BOOL or ENUM. BOOL and ENUM only step. An INT channel's curve may have any shape, and its value is rounded to the nearest whole number, as in Blender |
| `group` | none, or `QUAT` with a place 0 to 3 in the group |
| `pre`, `post` | what the channel gives before its first key and after its last key |
| `form` | KEYS or SAMPLES |

- **A vector is animated by one channel for each component,** as in Maya and Blender, so that a person can
  edit one axis.
- **A channel stores its target as text and keeps it when the path resolves to nothing.** A character that
  loses a control in a rig update keeps that control's curves and gets a diagnostic (see "Binding").

### Keys
A channel of keys holds these columns, with one entry for each key:

| Column | Type | What it is |
|---|---|---|
| `time` | int64 | ticks ([part 1](01-driven-values.md), "Time") |
| `value` | float64 | in the member's base unit |
| `slopeIn`, `slopeOut` | float64 | the value's rate of change at the key, per second |
| `weightIn`, `weightOut` | float32 | how far a tangent reaches into its segment, 0 to 1; 1/3 when unweighted |
| `flags` | uint16 | the shape of the segment after the key (STEP, LINEAR, CUBIC), whether the segment is weighted, and how the tangents are edited (AUTO, CLAMPED, FLAT, FREE, BROKEN) |

- **Tangents are stored. Evaluation never derives them.** The command that changes a key or its neighbours
  computes the AUTO tangents. So evaluating a segment reads two keys and nothing else.
- **An AUTO or CLAMPED tangent is computed from its key and the two keys next to it, and from nothing
  else.** So a command that changes one key rewrites the tangents of at most three keys.
  - Blender's default for new curves is a rule of another kind. It solves one system of equations over each
    run of automatic keys, so that the acceleration is continuous (`blenkernel/intern/curve.cc`,
    `bezier_handle_calc_smooth_fcurve`). One edit then changes tangents along the whole run.
  - This design doesn't take that rule. The stretch of time that a key edit makes stale would grow from two
    segments to each side into a whole curve ([part 5](05-evaluation-and-speed.md), "The pose cache").
  - A curve imported from Blender keeps the slopes that Blender computed, because tangents are stored. A
    later edit of a key replaces the slopes of that key and its two neighbours by this design's rule.
- **The same record holds the curves of other programs:**
  - glTF's CUBICSPLINE has a slope in and a slope out for each key, unweighted.
  - A tangent handle of Blender or Maya is a slope and a weight.
  - FBX's tangents are also slopes and weights, in FBX's own units.
  - One kind of handle is lost. A handle that reaches no distance in time and some distance in value has no
    finite slope. An importer gives that handle a weight of 0, and the handle's pull on the value is gone.

### A segment
A segment lies between two keys. `dt` is the number of seconds between the keys, and `u` runs from 0 to 1.

- When both weights of a segment are 1/3, the segment is unweighted, and its value follows a Hermite cubic in
  `u`. The cubic compiles to four numbers:
  - `c0 = v0`
  - `c1 = dt·m0`
  - `c2 = 3(v1 − v0) − dt(2·m0 + m1)`
  - `c3 = 2(v0 − v1) + dt(m0 + m1)`
  - `value = ((c3·u + c2)·u + c1)·u + c0`
  - The first key's `slopeOut` supplies `m0`, and the second key's `slopeIn` supplies `m1`.
- **A weighted segment** is a Bezier curve in two dimensions (time and value), with the control points
  `(t0, v0)`, `(t0 + w0·dt, v0 + w0·dt·m0)`, `(t1 − w1·dt, v1 − w1·dt·m1)` and `(t1, v1)`.
  - With weights from 0 to 1, time never runs backward along the curve, so each time has exactly one value.
  - Evaluation solves the cubic of the time coordinate for the curve's parameter. It uses Newton's method,
    falls back to bisection when a step leaves the interval, and stops after a fixed number of steps. The
    value coordinate is then computed from the parameter.
  - With both weights at 1/3, solving for the parameter gives `u` itself, so this method produces the
    unweighted cubic described above.
- **A LINEAR segment** is a straight line between the two keys.
- **A STEP segment** keeps the first key's value until the second key.

Most curves of a shot are unweighted, so most segments take the cheap path.

### Before the first key and after the last
`pre` and `post` are each one of:
- CONSTANT: the nearest key's value.
- LINEAR: the nearest key's slope, continued.
- CYCLE: the curve repeats.
- CYCLE_OFFSET: the curve repeats, and each round starts at the value where the previous round ended. A
  walk's forward motion uses this.
- OSCILLATE: the curve alternates between running forward and running backward.

### Rotations
- A rotation in Euler angles is animated by three channels, one for each angle. The target's `rotationMode`
  sets the rotation order. `core.transform.trs` has six orders.
  - A command unwraps a curve whose keys jump by a full turn.
- **A quaternion** is animated by four channels in a `QUAT` group. Their order is x, y, z, w, as in litestl
  and in `core.transform.trs`.
  - The commands key a group as a whole, so the four channels of a group have their keys at the same times.
  - The commands also choose the sign of each key so that the key lies in the same hemisphere as the key
    before it.
  - Evaluation interpolates the four numbers and normalizes the result. A group may ask for spherical
    interpolation on its LINEAR segments.
- **Euler is the default for controls,** because animators edit axes. Quaternions suit captured motion and
  the baked results of a solver.

### Samples
Samples are for motion capture, simulations and bakes: data that has a value at every frame and that nobody
edits key by key.
- A channel of samples has a start, a step in ticks, and the values (float32 or float64).
- Evaluation interpolates linearly between two samples, and normalizes a `QUAT` group.
  - The command that writes samples puts each sample of a group in the hemisphere of the sample before it,
    as the commands do for keys.
  - Samples are a frame apart, so a spherical interpolation gains nothing: between two rotations 10° apart,
    the two ways differ by at most 0.0012°. ozz-animation interpolates its rotations the same way
    (`runtime/sampling_job.cc`).
  - The first three versions of this design interpolated spherically, which needs trigonometry for each
    group on each frame.
- **Samples are stored uncompressed.** The format tag of the field ("Files", below) leaves room for a
  compressed form, such as a range and 16 bits for each sample of a track, with a stated error. coredcc would
  have to write that code itself, because the rule on third-party libraries keeps a compression library out
  of coredcc.

## An animation: layers
The attachment holds an ordered list of layers. They are evaluated from the bottom up.

| Field | What it is |
|---|---|
| `name` | for people, and for commands that address the layers of several blocks at once |
| `action`, `slot` | which curves |
| `mode` | REPLACE or ADD |
| `weight` | 0 to 1, with an optional curve of its own in the layer |
| `mute`, `solo` | for work |
| `mask` | which targets the layer touches: all, a named set of controls, or a list of patterns. An entry may have a weight from 0 to 1 |
| `offset`, `scale` | the action's tick from the scene's tick: `actionTick = round((sceneTick − offset) / scale)` |
| `start`, `end`, `repeat` | the part of the action that is used, and whether that part loops |
| `outside` | what the layer gives before and after that part: HOLD (the value at the part's nearer end) or NOTHING |

- **Most animations have one layer with no offset.** Such a layer adds nothing to the cost of its curves.
- **The action's tick is computed in doubles and rounded to the nearest whole tick.** A double holds a tick
  count exactly for the first 147 days, so a layer with a `scale` of 1 gives the exact tick.
  - A command that sets a key through a layer rounds in the same way. So a key that is set at a frame is
    found at that frame, also by a channel that steps.
  - The rounding moves a time by at most half a tick, which is 0.7 ns.
  - The second version of this design left the time unrounded. The second pressure test showed that a
    stepped channel on a scaled layer then missed a key by a fraction of a tick.
- **A layer stores the curve of its own weight,** as in Maya. So the weight of a layer never depends on the
  result of another layer.
- **A layer's weight for a target is its `weight` times the weight of the target's mask entry.** Every rule
  below that names a layer's weight means this product.
  - An overlay on the upper body that fades out along the spine needs weights in a mask. ozz-animation has
    a weight for each joint in each layer that it blends (`runtime/blending_job.h`).
- **With `outside` at NOTHING, a layer passes its targets by outside its part.** The mix goes on as if the
  layer were not there. Blender's strips have hold, hold forward and nothing.
- **A layer belongs to one block's animation.** Blender's layers belong to the action and span its slots, so
  one mute or one weight there covers a shot's hero, camera and lamp.
  - Here a command sets a field on the layers of one name on several blocks.
  - One curve that gives the layers of several blocks their weight is not part of this design.
- **A non-linear editor's strips fit this record.** Strips are several clips in a row on one layer, with
  cross-fades between them. A layer would get a list of placements in place of a single one. Strips are not
  part of this design.

### How layers mix
Layers are mixed for each target, from the bottom layer up. The value below the first layer is the stored
value.

| Mode | A number | A `QUAT` group |
|---|---|---|
| REPLACE | `below + w·(x − below)` | normalized mix of `below` and `x` by `w`, the short way round |
| ADD | `below + w·x`; a scale channel multiplies, `below·(1 + w·(x − 1))` | `below` times `x` raised to `w` |

- **Posing never changes the stored value that the layers start from.** An edit of an animated target goes
  into a hold ([part 1](01-driven-values.md), "Editing a driven value"). Only a plain `setValue` changes the
  stored value.
- **A BOOL, INT or ENUM target is not mixed by weight.** Such a target takes the value of the highest REPLACE
  layer that touches it with a weight above 0. An ADD layer can't touch such a target, and binding reports a
  channel that tries.
- **Euler channels add as numbers.** Animators expect this from an additive layer, and Maya does the same. A
  layer that must compose rotations exactly uses quaternion channels.
- **Raising a quaternion to a power needs trigonometry,** unless the weight is 1, where the power is `x`
  itself.
  - ozz-animation mixes the identity and `x` by `w` and normalizes, which needs no trigonometry
    (`runtime/blending_job.cc`). The result is off the weight's share of the angle by several degrees when
    the angle is large: a quarter of 170° comes out as 36° and not as 42.5°.
  - This design keeps the power, so that a layer at a quarter of its weight gives a quarter of its
    rotation.
- A target that no layer touches is not driven, and keeps its stored value.

## Binding: from paths to slots
Binding makes two tables for one animation: one from channels to **value slots**, and one from value slots to
targets.

- Binding runs when the animation changes, when the list of channels of a bound action changes, or when the
  structure of the document changes. A change of a key's value doesn't cause binding.
- Each channel's path is resolved once, from the block, and sorted into one of the three kinds of target
  ([part 1](01-driven-values.md)).
- **A channel can fail to bind in five ways. Each gives a diagnostic, and none is an error:**
  - nothing is at the path (a control that the rig lost, for example);
  - the member isn't `Animatable`;
  - the kinds don't fit (a FLOAT channel on an enum, for example);
  - two channels of one layer name one target;
  - a BOOL, INT or ENUM channel is in an ADD layer.
- **A control and a joint keep their former names** ([part 3](03-rigs.md), "Names that change"), so a path
  with an old name still binds. `FieldLayout` does the same for a field's former names in files.
  - No name is both a current name and a former name in one rig, so an old path can't bind to a different
    part.
- The diagnostics are data that a script can list ([part 6](06-hosts-and-agents.md)).

## The compiled form
The blocks are the form that is edited. A frame reads a compiled form. The compiled form is immutable and has
no pointer into the document, so any thread may read it.

### A clip program
Each slot of an action has one clip program.
- **Segments are stored in flat columns:** a start tick, the reciprocal of the length, `c0` to `c3`, and a
  form. A channel is a contiguous run of segments.
- **Channels are grouped in pages of 64.** Each page is immutable and reference-counted. A key edit rebuilds
  one page, and the new program shares its other pages with the previous version.
- **A channel that never changes is folded into a constant.** A channel with one key, or with all keys
  equal, is written once and skipped afterward. How large a share of production channels is constant has to
  be measured on real shots.
- **Weighted segments are marked** and go through the slower solver.
- **Sampled channels that share a start and a step are stored by time:** one row for each sample time, with
  a value for each channel. A frame reads two rows that lie next to each other. Stored by channel, a frame
  would read two values from each of thousands of arrays. ozz-animation sorts its keys by time for the same
  reason (`runtime/animation.h`).

### A bind program
Each animation has one bind program. It holds:
- The layers, each with its clip program and a map from the clip's channels to value slots.
- The targets of the slots: an object channel's index, a control channel's index, or a `DrivenValues` target.
- Copies of the stored values that the layers mix with. A target needs a copy unless its lowest layer is a
  REPLACE layer with a constant weight of 1. The copies are in a small table of their own, and the table is
  replaced when one of those stored values changes.

### Evaluating
`evaluate(bindProgram, tick, scratch) → values[], mask[]`
1. For each layer, the scene's tick is mapped to the action's tick, and the segment of each channel is found.
   - **The caller's scratch memory holds a copy of each channel's current segment,** as one record of 64
     bytes: the segment's first and last tick, the reciprocal of its length, `c0` to `c3` and its form. The
     records of an animation lie in one array, in the order in which they are evaluated.
   - A frame tests the tick against the record and computes the value from it. The program's columns are
     read only when the tick has left the segment.
   - The next segment is usually a neighbour: the one after in playback, and the one before when the cache
     fills the frames behind the playhead. A jump in time falls back to a binary search.
   - A record names the page that it was copied from. A key edit replaces a page, and the records from a
     replaced page are filled again.
   - The scratch belongs to the caller, so two threads may evaluate one program at two different times. A
     channel that was folded into a constant has no record.
   - The first three versions of this design kept only the number of the current segment. A frame then
     read seven columns for each channel, at places far apart in a program of megabytes. ozz-animation
     keeps the keys that it is interpolating in a buffer for each character (`runtime/sampling_job.h`), and
     the records follow that.
2. The segment's cubic gives the value.
3. The layer is mixed into the values by its mode and weight.
4. `QUAT` groups are normalized.

- **Holds are not part of a bind program.** On the main thread, at the current time, the animation source
  puts each held value over the result of `evaluate`. A task that evaluates another time never sees a hold.
- **Target:** 10,000 channels in 0.25 ms on one thread, which is 25 ns for each channel
  ([part 5](05-evaluation-and-speed.md)).
- **SIMD could evaluate four channels at a time** once the segments are found, because the cubic has no
  branch. SIMD evaluation of curves is not part of this design.
- Animations don't depend on each other, so they are evaluated in parallel.

## Editing

### Keying
`core.anim.key.insert` sets keys at a time, for a list of targets.
- **The key takes the target's evaluated value.** After an edit, the evaluated value is the held value
  ([part 1](01-driven-values.md)).
- **The key is written into the layer being edited.** The command chooses the key's number so that the mix of
  all layers gives the evaluated value. `below` is the mix of the layers under the edited layer, and that mix
  starts from the stored value:
  - REPLACE at weight `w`: `key = below + (value − below) / w`
  - ADD at weight `w`: `key = (value − below) / w`
  - ADD on a scale channel: `key = 1 + (value / below − 1) / w`
  - A layer with a weight of 0 can't be keyed.
  - An ADD layer on a scale channel can't be keyed when `below` is 0 and the value is not. When both are 0,
    every key gives the value, and the command writes 1, as Blender does.
  - A small weight puts the key far from the value: at a weight of 0.01, a hundred times as far from `below`
    as the value is. The command's result names the weight that each key was divided by.
- **A BOOL, INT or ENUM target is keyed with its value as it is.**
  - If a higher REPLACE layer touches the target with a weight above 0, the key would not show. The command
    refuses and names that layer.
  - If the edited layer is an ADD layer, the key could not bind. The command leaves the channel out, keeps
    the channel's hold, and names the channel in its result. A control that is keyed as a whole on an ADD
    layer gets keys for its other channels.
- **A `QUAT` group is keyed as a whole.** The command first negates `value` if the dot product of `below`
  and `value` is negative. The formulas use two numbers: `c`, the dot product after that step, which is never
  negative, and `α`, the angle of the rotation that takes `below` to `value`, from 0° to 180°.
  - REPLACE: `key = normalize(s·value − (1 − w)·below)`, with
    `s = (1 − w)·c + sqrt(w² − (1 − w)²·(1 − c²))`
  - ADD: `key` is `below⁻¹·value` raised to `1/w`.
  - **A layer at a weight under 1 can turn a target only part of the way from `below`.** Both mixes go the
    short way round, which limits the angle that a key can reach:
    - REPLACE at a weight under 1 reaches `tan(α/2) < w / (1 − w)`. At a weight of 1/2 the layer reaches
      angles under 90°.
    - ADD at a weight under 1 reaches `α < w·180°`.
    - The limit itself is out of reach, because the short way round is not defined there. A layer at a
      weight of 1 reaches any angle.
  - When `value` is out of the layer's reach, no key gives it, and the command reports that.
- **Layers above the edited layer are taken into account.** When a layer above also touches the target, the
  command first takes that layer's effect out of the value. In three cases the command can't, and it then
  refuses and names the layer:
  - The layer above is a REPLACE layer at full weight, which hides everything below it.
  - The layer above is an ADD layer that multiplies a scale by 0.
  - The layer above is a REPLACE layer at a weight `u` under 1, the target is a `QUAT` group, and the value
    is too far from that layer's own key. Whatever is below, the mix stays within `tan(β/2) < (1 − u) / u`
    of the key, where `β` is the angle between the mix and the key. At a weight of 1/2 that is under 90°.
- **The command refuses a key that would have no visible effect:**
  - in a muted layer, or in a layer that a solo on another layer silences;
  - on a target that the edited layer's mask leaves out;
  - at a time outside the edited layer's part.
- **A refusal is for one target.** The command keys the other targets and lists each refused target in its
  result, with the reason.
- **On a channel whose `pre` and `post` are CYCLE, the first and the last key are kept together.** A key at
  the time of one is also written to the other, so the curve stays closed. Blender has the same option for
  a cyclic action.
- **The key ends the target's hold.** The command's undo record keeps the hold, so undoing the key at the
  key's tick brings the held value back ([part 1](01-driven-values.md), "When a hold applies and ends").
- The command creates a channel when the channel's first key is set. New keys get the layer's default
  tangent kind.
- Keying a control keys the channels that a keying rule names: all of its channels, those that changed, or a
  named set.

### The other commands
The names are proposals, on the pattern of `core.driver.add`.
- **Keys:** `core.anim.key.insert`, `remove`, `move` (in time and value), `scale`, `setTangents`, and `write`,
  which replaces a channel's keys from arrays.
- **Curves:** `core.anim.curve.bake` (evaluated values to keys or samples, over a range), `reduce` (fewer keys
  within an error), `unwrap` (Euler jumps), `setExtrapolation`.
  - `bake` can also write where a target ends up, in place of its channels' values: an object's transform
    after its socket or its parent, as values of the object's own channels. The object then keeps its
    motion when the attachment is removed. Blender calls this visual keying.
  - `reduce` measures its error where the error shows. For a joint or a control, that is the place of the
    joints below it in the rig's space: "A small error on the shoulder can be magnified when propagated to
    the finger" (ozz-animation, `offline/animation_optimizer.h`).
- **Actions:** `core.anim.action.new`, `duplicate`, `addSlot`, `retarget` (rename targets by a table), and
  `makeAdditive`, which takes a reference pose out of every key so that the action suits an ADD layer.
- **Animations:** `core.anim.bind`, `unbind`, `core.anim.layer.add`, `remove`, `move`, `set`.
- **Holds:** `core.anim.hold.clear`.

A script edits many keys with `write`, which takes arrays. A list-valued input crosses to native code as a
`Float64Array` today.

### Undo and memory
- **The columns of a channel are one immutable, reference-counted block of memory.** An edit rebuilds the
  block of the edited channel, and every other channel keeps its block.
- **A command's undo record keeps the blocks that the command replaced.** Undo puts the replaced blocks back.
  An edit and its undo cost as much as the size of the edited channels, whatever the size of the action.
  - Commands do this with the Custom undo strategy (a command's own undo), which `ElementsDelta` also uses.
  - `BlockSnapshot` is not used for keys. It would write the whole action out for each edit, and a
    character's action may be tens of megabytes.
- An action has two version numbers, as a `GraphDef` has. Binding follows the version of the list of
  channels, and the clip programs follow the version of the keys.

## Files
- **The payload consists of schema fields:** a list of slots, and in each slot a list of channel records. So
  a tool without coredcc's code can list the slots and channels of an action.
- **The columns of a channel are one Bytes field** with a format tag, as the strategy asks of a blob field.
  - A list of numbers is not used for keys, because `PropValue` takes 48 bytes for each item and loading
    charges 96 bytes for each.
  - A Bytes value shares an immutable, reference-counted payload. So a save and a snapshot can share the
    columns without copying them, if the block keeps its columns in that form. This has to be confirmed in
    code.
- **`animrun/` decodes the columns,** and the decoder needs only coredcc's `base`
  ([README](README.md), "Where the code would go"). A tool or a host without `anim/` reads an action's slots
  and channels from the schema. For the keys it needs that decoder, or a description of the format.
- **Two existing limits apply:** a Bytes value (one channel here) may have 64 MiB, and a list may have 2^24
  items.
- **Large sampled data belongs outside the library section** (strategy §6). forgedcc's project file has no
  sections today, so a channel of samples stays in its block, within the Bytes limit.
