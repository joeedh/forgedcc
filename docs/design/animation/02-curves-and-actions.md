# 2. Curves and actions

The animation data: what is stored, how it is bound to what it animates, how layers mix, how it is compiled
and evaluated, and how it is edited and undone.

Part of [the animation and rigging design](README.md). Nothing here is built.

## The two records
- **An action** (`coredcc.Action`, a block) holds curves. It knows nothing of the blocks it animates, so one
  action can move two characters, or go into a library of walks.
- **An animation** (`coredcc.Animation`, an attachment) says which actions animate the block it hangs on, in
  which layers. Any block may have one: an object, a light, a material, a scene.

A character's object has the animation. Its channels name the object's own transform and the controls of its
pose ([part 3](03-rigs.md)), by datapaths from the object.

## An action

### Slots
- An action has one or more **slots**, and each slot is a set of channels for one kind of thing.
  - A shot's action may have a slot for the hero, one for the camera and one for a lamp.
  - A walk cycle has one slot, and any character of that rig can use it.
- A slot has a name and a note of what it was made for (an object, a rig by name, a block type). The note
  guides a UI and lets binding warn. It forbids nothing.
- A slot may have **markers**: named times, for the contact of a foot or the start of a cycle.

### Channels
A channel animates one number.

| Field | What it is |
|---|---|
| `target` | a datapath from the block the slot is bound to: `location`, `pose.controls["hand_L"].rotation`, `custom["wet"].value` |
| `component` | which component of a vector member, or none |
| `kind` | FLOAT, INT, BOOL or ENUM. The last three only step |
| `group` | none, or `QUAT` with a place 0 to 3 in it |
| `pre`, `post` | what it gives before the first key and after the last |
| `form` | KEYS or SAMPLES |

- **A vector is animated by a channel for each component,** as in Maya and Blender, so that a person can edit
  one axis.
- **A target is text,** and is kept when nothing answers to it. A character that loses a control after a rig
  update keeps that control's curves, and gets a diagnostic ("Binding").

### Keys
A channel of keys holds these columns, one entry for each key:

| Column | Type | What it is |
|---|---|---|
| `time` | int64 | ticks ([part 1](01-driven-values.md), "Time") |
| `value` | float64 | in the member's base unit |
| `slopeIn`, `slopeOut` | float64 | the value's rate of change at the key, per second |
| `weightIn`, `weightOut` | float32 | how far a tangent reaches into its segment, 0 to 1; 1/3 when unweighted |
| `flags` | uint16 | the shape of the segment after the key (STEP, LINEAR, CUBIC), whether it is weighted, and how the tangents are edited (AUTO, CLAMPED, FLAT, FREE, BROKEN) |

- **Tangents are stored, never derived when a curve is evaluated.** An AUTO tangent is computed by the command
  that changes a key or its neighbours. So evaluating a segment reads two keys and nothing else.
- **The same record holds the curves of other programs without loss:**
  - glTF's CUBICSPLINE is a slope in and a slope out for each key, unweighted.
  - A Blender or Maya tangent handle is a slope and a weight.
  - FBX's are the same, in its own units.

### A segment
Between two keys, with `dt` the seconds between them and `u` from 0 to 1:

- **Unweighted** (both weights 1/3) is a Hermite cubic in `u`, which compiles to four numbers:
  - `c0 = v0`
  - `c1 = dt·m0`
  - `c2 = 3(v1 − v0) − dt(2·m0 + m1)`
  - `c3 = 2(v0 − v1) + dt(m0 + m1)`
  - `value = ((c3·u + c2)·u + c1)·u + c0`
  - Here `m0` is the first key's `slopeOut` and `m1` the second's `slopeIn`.
- **Weighted** is a Bezier curve in two dimensions, time and value, with control points
  `(t0, v0)`, `(t0 + w0·dt, v0 + w0·dt·m0)`, `(t1 − w1·dt, v1 − w1·dt·m1)` and `(t1, v1)`.
  - With weights from 0 to 1, time never runs backward along it, so each time has one value.
  - The time's cubic is solved for the curve's parameter by Newton's method, with bisection when a step
    leaves the interval, and a fixed limit on steps. The value follows from the parameter.
  - With both weights 1/3 the parameter equals `u`, which is the unweighted case again.
- **LINEAR** and **STEP** are what they say. A STEP keeps the first key's value until the second.

Most curves of a shot are unweighted, so the cheap case is the common one.

### Before the first key and after the last
`pre` and `post` are each one of:
- CONSTANT: the nearest key's value.
- LINEAR: the nearest key's slope, carried on.
- CYCLE: the curve repeats.
- CYCLE_OFFSET: it repeats, and each round starts where the last one ended. A walk's forward motion.
- OSCILLATE: it runs back and forth.

### Rotations
- **Euler angles** are three channels. The order comes from the target's `rotationMode`. `core.transform.trs`
  has six orders.
  - A command unwraps a curve whose keys jump by a turn.
- **A quaternion** is four channels in a `QUAT` group, in the order x, y, z, w, which is litestl's and the
  order of `core.transform.trs`.
  - The commands key a group as a whole, so its four channels have their keys at the same times.
  - They also choose each key's sign so that it lies on the same side as the key before it.
  - Evaluation interpolates the four numbers and normalizes the result. A group may ask for a spherical
    interpolation on its LINEAR segments.
- **Euler is the default for controls,** because animators edit axes. Quaternions are for captured motion and
  for what a solver bakes.

### Samples
For motion capture, simulations and bakes: data with a value at every frame and nobody editing its keys.
- A channel of samples has a start, a step in ticks, and the values (float32 or float64).
- Evaluation interpolates linearly between two samples, and a `QUAT` group spherically.
- **No compression at first.** If a measurement later asks for it, the first scheme is a range and 16 bits
  for each track, with a stated error. It would be coredcc's own code: the rule on third-party libraries
  keeps a compression library out of coredcc.

## An animation: layers
The attachment holds an ordered list of layers, evaluated from the bottom up.

| Field | What it is |
|---|---|
| `action`, `slot` | which curves |
| `mode` | REPLACE or ADD |
| `weight` | 0 to 1, with an optional curve of its own in the layer |
| `mute`, `solo` | for work |
| `mask` | which targets the layer touches: all, a named set of controls, or a list of patterns |
| `offset`, `scale` | the action's time from the scene's: `actionTick = (sceneTick − offset) / scale` |
| `start`, `end`, `repeat` | the part of the action that is used, and whether it loops |

- **One layer with no offset is the plain case,** and costs nothing beside the curves.
- **A layer's weight has its own curve** in the layer, as in Maya. So a layer's weight never depends on
  another layer's result.
- **Several clips in a row on one layer, with cross-fades** (a non-linear editor's strips) fit this record: a
  layer would get a list of such placements. It is left out until something asks for it.

### How layers mix
For each target, from the bottom layer up. Below the first layer is the stored value.

| Mode | A number | A `QUAT` group |
|---|---|---|
| REPLACE | `below + w·(x − below)` | normalized mix of `below` and `x` by `w`, the short way round |
| ADD | `below + w·x`; a scale channel multiplies, `below·(1 + w·(x − 1))` | `below` times `x` raised to `w` |

- **Euler channels add as numbers.** That is what animators expect from an additive layer, and what Maya does.
  A layer that must add rotations properly uses quaternion channels.
- A target that no layer touches is not driven, and keeps its stored value.

## Binding: from paths to slots
Binding makes, for one animation, a table from channels to **value slots**, and from slots to targets.

- It runs when the animation, a bound action's list of channels, or the structure of the document changes.
  Changing a key's value doesn't run it.
- Each channel's path is resolved once, from the block, and sorted into one of the three kinds of target
  ([part 1](01-driven-values.md)).
- **What a path can fail at, each with a diagnostic and no error:**
  - nothing is at the path, such as a control that the rig lost;
  - the member isn't `Animatable`;
  - the kinds don't fit, such as a FLOAT channel on an enum;
  - two channels of one layer name one target.
- **A control and a joint keep their former names** ([part 3](03-rigs.md)), so a path with an old name still
  binds. It is what `FieldLayout` does for a field's former names in files.
- The diagnostics are data that a script can list ([part 6](06-hosts-and-agents.md)).

## The compiled form
The blocks are for editing. A frame reads a compiled form, which is immutable and has no pointer into the
document, so any thread may read it.

### A clip program
One for each slot of an action.
- **Segments are in flat columns:** a start tick, one over the length, `c0` to `c3`, and a form. A channel is
  a run of them.
- **Channels are kept in pages of 64,** each immutable and counted. A key edit makes one page again, and the
  program's other pages are shared with the version before.
- **A channel that never changes is folded.** One key, or all keys equal, is a constant that is written once
  and skipped afterward. In production data a large share of channels is like this.
- **Weighted segments are marked,** and take the slower solver.

### A bind program
One for each animation.
- The layers, each with its clip program and a map from the clip's channels to value slots.
- The targets of the slots: an object channel's index, a control channel's index, or a `DrivenValues` target.
- The stored values that a REPLACE at less than full weight falls back to, copied when the program is made.

### Evaluating
`evaluate(bindProgram, tick, scratch) → values[], mask[]`
1. For each layer, the scene's tick is mapped to the action's, and each channel's segment is found.
   - **A cursor for each channel remembers the last segment.** Playback moves forward, so the next lookup
     tests one or two segments. A jump falls back to a binary search.
   - The cursors are in the scratch, not in the program, so two threads may evaluate one program at two times.
2. The segment's cubic gives the value.
3. The layer is mixed into the values by its mode and weight.
4. `QUAT` groups are normalized.

- **Target:** 10,000 channels in 0.25 ms on one thread, 25 ns each ([part 5](05-evaluation-and-speed.md)).
- **Four channels at a time** with SIMD is possible once the segments are found, since the cubic has no
  branch. It is left for a measurement to ask for.
- Animations don't depend on each other, so they are evaluated in parallel.

## Editing

### Keying
`core.anim.key.insert` sets keys at a time, for a list of targets.
- **The value is the target's evaluated value,** which is the held one after an edit
  ([part 1](01-driven-values.md)).
- **It goes into the layer being edited,** as the number that makes the mix come out at that value:
  - REPLACE at weight `w`: `key = below + (value − below) / w`
  - ADD at weight `w`: `key = (value − below) / w`
  - A weight of 0 can't be keyed into, and the command says so.
- A channel is made when its first key is set. Tangents get the layer's default kind.
- Keying a control keys the channels that a keying rule names: all of its channels, those that changed, or a
  named set.

### The other commands
Names are proposals, on the pattern of `core.driver.add`.
- **Keys:** `core.anim.key.insert`, `remove`, `move` (in time and value), `scale`, `setTangents`, and `write`,
  which replaces a channel's keys from arrays.
- **Curves:** `core.anim.curve.bake` (evaluated values to keys or samples, over a range), `reduce` (fewer keys
  within an error), `unwrap` (Euler jumps), `setExtrapolation`.
- **Actions:** `core.anim.action.new`, `duplicate`, `addSlot`, `retarget` (rename targets by a table).
- **Animations:** `core.anim.bind`, `unbind`, `core.anim.layer.add`, `remove`, `move`, `set`.

A script edits many keys with `write`, which takes arrays. A list-valued input crosses to native code as a
`Float64Array` today.

### Undo and memory
- **A channel's columns are one immutable, counted block of memory.** An edit makes that channel's block again,
  and every other channel keeps its own.
- **A command's undo record keeps the blocks it replaced.** Undo puts them back. The cost of an edit and of
  its undo is the size of the channels touched, not of the action.
  - This is the Custom undo strategy, a command's own undo, as `ElementsDelta` has one.
  - `BlockSnapshot` is not used for keys. It would write the whole action out for each edit, and a character's
    action may be tens of megabytes.
- An action has two version numbers, as a `GraphDef` has: one for its list of channels, which binding
  follows, and one for its keys, which the clip programs follow.

## Files
- **The payload is schema fields,** so a tool without coredcc's code can list an action's slots and channels:
  a list of slots, each a list of channel records.
- **A channel's columns are one Bytes field** with a format tag, as the strategy asks of a blob field.
  - A list of numbers is not used. `PropValue` keeps 48 bytes for each item, and loading charges 96.
  - A Bytes value shares an immutable, counted payload. So a save and a snapshot can share the columns
    without copying them, if the block keeps its columns in that form. To be confirmed in code.
- **Limits that exist:** 64 MiB for a Bytes value, which is one channel here, and 2^24 items in a list.
- **Large sampled data belongs outside the library section** (strategy §6). Until forgedcc's project file has
  sections, a channel of samples stays in its block, within the Bytes limit.
