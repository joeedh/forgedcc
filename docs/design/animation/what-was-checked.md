# What was checked

This file records how the [animation and rigging design](README.md) was checked: what was read, what four
pressure tests broke, what two studies of other code showed, how the design changed each time, and what
was never verified.

## By reading, before the design
- Four surveys of coredcc, UberTopo, litestl and forgedcc.
- First-hand reads of `scene/overrides.h`, `drive/drive.h`, `tool/elements.h`, `command/undo_strategies.h`,
  `api/resolve.h`, `props/unit_settings.h`, `scene/scene.h`, `scene/transform.h` and the strategy's §4, §6,
  §7 and §16.
- **Commits read:** coredcc `75f90cf` and UberTopo `5dfa5b89`. forgedcc's master pins later commits of both
  ("What was never verified", below).

## How the pressure tests were run
- A fresh subagent ran each test. The subagent got the seven files and the code, but not the reasoning
  behind the design.
- The subagent's task was to list the claims that the design depends on, to try to prove each one false, and
  to construct scenarios in which the design fails.
- The tests read code and documents. They built nothing and ran nothing.
- After each test, the session checked the main findings against the code before it changed the design.
- Each table below has the change that was made at the time. A later test or study may have changed the
  same text again, and the parts have the design as it is now.
- The first three tests read the whole design. The fourth read one part of it, after the two studies.

## The first test
The first test read the first version (commit `1586ebd`).

### What broke, and what changed

| Claim in the first version | What the test found | Change |
|---|---|---|
| A held edit is written to the stored value | Layers mix with the stored value. A key under an ADD layer would record nothing, and the pose would shift at every other frame | A hold kept beside the stored value, and `setEvaluated` ([part 1](01-driven-values.md)) |
| The rig's compiler folds constants, and dragging a parameter compiles nothing | `structureHash()` leaves values out. `graph/flat.h` says a host that folds has to hash the folded values itself | No folding. A constant phase runs once for each table of constants ([part 3](03-rigs.md)) |
| Sink nodes are the roots of a rig's graph, and a node names its joint in a parameter | A root is a node of the def itself, so a sink in a group can't be one. A group's def is shared by the nodes that use it, so it can't hold a name for each of them | A pose flows along links, the output node is the only root, and names are string inputs ([part 3](03-rigs.md)) |
| A write to a driven value is refused today | Nothing is refused today. A path write changes the stored value unseen, and a drag leaves the channel out | "What happens today" in [part 1](01-driven-values.md), and decision 4 |
| A deformed object costs 24 bytes a vertex, and no pass changes | A draw has one `baseVertex`, so a range has every stream. The page buffers have no storage usage | 36 bytes a vertex with one UV set, and storage usage ([part 4](04-deformation.md)) |
| A listener tests `aspects & kDrivenAspect` | An untagged write posts `kAllAspects`, which contains the bit, and no member is tagged | `kDrivenAspect` is posted alone, and a listener tests for equality ([part 1](01-driven-values.md)) |
| The same bits across compilers would need coredcc's own sine and cosine | litestl has them, in `math/detmath.h` | [Part 5](05-evaluation-and-speed.md), and decision 11 |
| The joints' boxes contain every deformed vertex | True for linear skinning only | A margin, and exact bounds from the CPU ([part 4](04-deformation.md)) |
| A bind program copies the stored values of targets under a REPLACE layer below full weight | An ADD layer starts from the stored value too | Every target except one under a REPLACE layer at a constant weight of 1 ([part 2](02-curves-and-actions.md)) |
| A key edit makes the cache stale for the segments beside the key | The command also changes the AUTO tangents of the neighbouring keys | A longer stretch ([part 5](05-evaluation-and-speed.md)) |
| coredcc is built without fused multiply-adds | Only when it is built under UberTopo | `animrun/` sets its own flags ([part 5](05-evaluation-and-speed.md)) |

Smaller errors were corrected as well:
- litestl's solver uses SSE2 and AVX2 intrinsics. The first version named SSE2 only.
- `set_positions` refuses a face that is no longer flat only when the complex doesn't allow projectable
  faces.
- The times of `set_positions` are 3.4 to 3.9 s on a busy machine.
- `core.transform.trs` has `rotationEuler` and `rotationQuaternion`, and no channel named `rotation`.
- A Bezier handle with no extent in time can't be stored as a slope, so "without loss" was too strong.
- Keying had no formula for scale channels under an ADD layer, and none for quaternions.
- Two quotations were inexact.
- `poolUsable()` is declared in coredcc (`bvh/parallel.h`). The first version placed it in litestl.
- A hero's instance is about 120 KB before its registers. The first version said 100 KB in all.

### Scenarios that showed gaps

| Scenario | Change |
|---|---|
| A driver graph reads an object that a rig drives | The sources notify before the graphs run, so the graph is not one evaluation late ([part 5](05-evaluation-and-speed.md), "A frame") |
| A stored value is edited while frames are cached | Rules for which cache entries go stale ([part 5](05-evaluation-and-speed.md)) |
| A held edit is redone at another time | The undo record keeps the tick ([part 1](01-driven-values.md)) |
| Two controls swap names | One set of current and former names, and a command that swaps ([part 3](03-rigs.md)) |
| A graph drives the character's own object, or one of its ancestors | The diagnostic covers both ([part 1](01-driven-values.md)) |
| A transform model written in a script is asked for another frame | It runs on the main thread, inside the call ([part 5](05-evaluation-and-speed.md)) |
| The normals of a deformed complex | Normals are computed for each render vertex ([part 4](04-deformation.md)) |
| A layer with a `scale` other than 1 | The second version left the action's time unrounded. The second test broke that answer (below) |
| A generated object's joints change on each frame | The limits are listed ([part 6](06-hosts-and-agents.md)) |
| A host without the modules opens a document with animation | What it shows, and what it needs to read keys ([part 6](06-hosts-and-agents.md)) |
| A file's def data claims `Animatable` | The flag is read from the registered def only ([part 1](01-driven-values.md)) |

The test also found statements that contradicted each other, and they were made consistent:
- "an edit never waits for a compile" beside a 50 ms compile;
- "no change in `scene/`" beside the list of providers;
- `getEvaluated` with no route to control channels;
- `anim/` and `rig/` called independent;
- a binding with fixed fields beside a list of deformers.

Wording that belonged in a plan was removed.

## The second test
The second test read the second version (commit `64a7b5e`) and tested what had changed since the first.

### What broke, and what changed

| Claim in the second version | What the test found | Change |
|---|---|---|
| A rig's program is a function of the graph's structure alone | The compiler turns names into indices, and the indices come from the skeleton and the rig. The graph's hash leaves both out, so a joint moved to another parent would keep the old program | The rig's own structure is hashed with the graph's, and rest transforms are values ([part 3](03-rigs.md), [part 5](05-evaluation-and-speed.md)) |
| A driven joint value makes a generated block run again | The block compares the versions of its graphs, and a driven change moves no version | The two missing things are named, and UberTopo is asked for them ([part 6](06-hosts-and-agents.md)) |
| A bound object's bounds in coredcc come from the joints' boxes | The scene evaluator takes a box from the data block's `Spatial`, and makes it again only when the block posts a change | `scene/` needs an object's bounds from a module ([part 4](04-deformation.md), "Picking and bounds") |
| A changed value in a rig's graph compiles nothing | An enum literal is a string, and a string is structure | True for numbers only ([part 3](03-rigs.md)) |
| The sun's maps need no change | The search that decides the split reads a mesh's CPU triangles | A deformed object counts with its box ([part 4](04-deformation.md)) |
| forgedcc's master pins an earlier UberTopo | It pins a later one | The README's status, and "What was never verified" |
| The keying formulas cover every channel | BOOL, INT and ENUM channels had no mixing rule. An ADD layer that scales by 0 can't be taken out. At the exact limit of a quaternion's reach the short way is not defined | A rule for those kinds, the second layer named, and the limits made strict ([part 2](02-curves-and-actions.md)) |
| The action's time is an unrounded double | A stepped channel on a scaled layer misses a key by a fraction of a tick | The tick is rounded in the same way when a key is set and when a layer is evaluated ([part 2](02-curves-and-actions.md)) |
| The cache's staleness rules are complete | No rule for a key beyond a curve's ends, a channel's first key, a layer's settings, an object moved by hand, or a rest transform | The rules are extended ([part 5](05-evaluation-and-speed.md)) |
| Kept deformation results are keyed by the pose and the geometry | Normals also depend on the rest normals that the caller passed | Normals are kept for each set of rest normals ([part 4](04-deformation.md)) |
| Two quotations | One was cut short, and one had the wrong subject | [Part 1](01-driven-values.md) |

### Scenarios that showed gaps

| Scenario | What went wrong | Change |
|---|---|---|
| Two controls swap names | The graph's string inputs, the poses, the sets of controls and the masks were not rewritten, so curves moved the wrong arm | The command rewrites all of them, and lists the actions it can't judge ([part 3](03-rigs.md)) |
| A hold, then a picture of another frame | A Library has one table, so the picture changed the time and dropped the hold | A visit doesn't end a hold. Two mechanisms for such a picture are named, and the choice is open ([part 1](01-driven-values.md), [part 6](06-hosts-and-agents.md)) |
| Holds kept across a change of time (a host setting) | Two requests for one frame gave two answers | The setting was removed ([part 1](01-driven-values.md)) |
| A drag that holds one channel and writes another's stored value, undone at another time | The rule for undo covered only holds | A rule for such a step ([part 1](01-driven-values.md)) |
| A cached frame with controls shown | The cache didn't keep the controls' matrices, so shapes and gizmos showed the last computed frame | The cache keeps them, and a hero's frame is 58 KB ([part 5](05-evaluation-and-speed.md)) |
| Two scenes at two times in one Library | The table and the provider have one time | Stated as a limit, which driver graphs have today ([part 1](01-driven-values.md)) |
| One character's hands read the other's body | A binding named a joint and no phase, so the read was a cycle | A binding reads the pose of one phase ([part 3](03-rigs.md), [part 5](05-evaluation-and-speed.md)) |
| More than 4,096 driven members move in one frame | The next flush reads every watcher | Stated as a limit ([part 1](01-driven-values.md)) |

The second test also found contradictions, and they were resolved:
- `animrun/` was said to use `base` only, and it calls transform models, which are in `scene/`
  ([README](README.md), "Where the code would go").
- The controls' matrices were results of an instance and were missing from the cache.
- "Without changing the document" didn't hold for a generated mechanism.
- The shapes' margin was called exact. Its space was not stated, and a joint's scale made it too small. It is
  now applied in rest space and called an upper limit.

### What the second test settled
- **A name set on a group node reaches the node inside the group** (`graph/flat.h`). The second version had
  marked this "has to be confirmed in code". `graph/` needs no change for it.
- **Nothing in coredcc's undo or save path listens on the ChangeBus.** Only `drive/`, `graph/` and `scene/`
  do. So a post of `kDrivenAspect` can't mark or record anything there.
- **`SceneDrivers` posts `kDrivenAspect` alone** (`drive/provider.cc`), as the design's table would.
- **Among the files that the design cites, the 15 later coredcc commits change three:** a comment in
  `api/change_bus.h`, `docs/modules.md`, and `api/struct.h`. The default of `posts` that the design cites
  from `api/struct.h` is the same. The second test counted two, and the third test found the third.
- **The math held:** the keying formulas for numbers and scale channels, the formula for a quaternion under a
  REPLACE layer and both reach limits, the tick counts, the sizes, and the containment of linear skinning in
  the joints' boxes.

## The third test
The third test read the third version (commit `732abc1`) and tested what had changed since the second.

### What broke, and what changed

| Claim in the third version | What the test found | Change |
|---|---|---|
| Two kinds of layer above the edited one can't be taken out | A REPLACE layer above at a weight under 1 limits a quaternion too: the mix stays within `tan(β/2) < (1 − u) / u` of that layer's key | A third case ([part 2](02-curves-and-actions.md), "Keying") |
| More than 4,096 changed members make a host read every watcher | True, and the count is of distinct pairs of an owner and a member from any poster, so a shot of 5,000 channels passes it on every frame. Part 1 also said that targets are resolved again when the ChangeBus's epoch moves, and the overflow moves that counter | Targets follow the Library's epoch, which the overflow doesn't move. The cost of the limit is stated ([part 1](01-driven-values.md)) |
| Binding one object's range keeps the `skin` pass under the 128 MiB limit | A range of more than 131,072 elements has a page of its own, so a stream over 128 MiB is always one object's range | An object of more than 11 million vertices needs the limit raised ([part 4](04-deformation.md)) |
| A Library has one time for its driven values, as driver graphs have today | `overridesOf` carries a time, and a provider answers for that time or fails. `SceneDrivers` evaluates again when it is asked outside an evaluation | The table holds one time, and the sources follow the provider's contract ([part 1](01-driven-values.md)) |
| An evaluation into a state of its own needs changes to the scene evaluator and the table | `SceneDrivers` would have to change too. Asked for another time, it evaluates and posts notifications | [Part 6](06-hosts-and-agents.md) |
| An object's box comes from its data block | Also from the object's own `Spatial`, when the data block has none. A `Spatial` can be asked each time | The order is stated, and what coredcc may have already ([part 4](04-deformation.md), "Picking and bounds") |
| Among the cited files, the 15 later coredcc commits change two | Three. `api/struct.h` changed too, and the default of `posts` that the design cites is the same | "What the second test settled", above |

### Scenarios that showed gaps

| Scenario | What went wrong | Change |
|---|---|---|
| Two scenes in one Library, and a hold in one of them | Evaluating the other scene either dropped the hold or laid it over the other scene's time. The undo record didn't say whose tick it kept | A hold belongs to a scene and a tick, and applies only there ([part 1](01-driven-values.md)) |
| A picture of the document's own frame, asked for with the `frame` setting | It was a visit, so it drew without the hold, and a picture without the setting drew with it | A hold applies whenever its scene is evaluated at its tick ([part 1](01-driven-values.md)) |
| A binding that reads a joint "as an earlier phase leaves it" | An instance has one matrix for each joint, so a later phase overwrote what the binding read, and a cached frame kept only the last value | A binding depends on the last phase that writes the joint or an ancestor, and reads the final matrix ([part 3](03-rigs.md), [part 5](05-evaluation-and-speed.md)). The phases are now found by the compiler ("The studies", below) |
| A whole control keyed on an ADD layer | Its enum channel got a key that can't bind in an ADD layer, and the key ended the hold | The command leaves such a channel out and keeps its hold ([part 2](02-curves-and-actions.md)) |
| Two controls swap names, and a layer's mask is a pattern | A pattern can't be rewritten. The command's list also lacked sockets and other characters' bindings to the rig's joints | The list is longer, and the result lists matching patterns ([part 3](03-rigs.md)) |
| A character is moved by hand | The evaluator moves a box by the bound object's own world transform, and nothing told it that the box moved | The box is moved by the character's world transform ([part 4](04-deformation.md)) |
| A key edited in an action that two layers play, or that a layer repeats | The stale stretch was in the action's ticks only | Each layer maps the stretch to the scene's ticks ([part 5](05-evaluation-and-speed.md)) |

The third test also found contradictions, and they were resolved:
- Keying a BOOL, INT or ENUM target refused on any higher REPLACE layer, and mixing counts only a layer with a
  weight above 0.
- The table of what is computed again left out the order of joints, and a control's transform type and
  custom channels, which part 3 counts as structure.
- A visit set the frame "outside undo", and the README lists how to do that as open.
- This file said that the keying formulas and the sizes survived both tests, and the second test had changed
  both.

### What the third test could not settle
These points are in "What was never verified", below:
- whether the `skin` pass may read a mesh's rest copy and write a character's range in one page buffer;
- whether a frame that is set without an undo step marks the document as changed for forgedcc's save.

## The studies of ozz-animation and Blender
After the owner answered the decisions, two fresh subagents compared the design with other code. Each had
one code base, and both worked from the owner's checkouts.
- **ozz-animation** (`C:/dev/ozz-animation`): the runtime's sampling, blending, local-to-model, IK and
  skinning jobs, and the offline builders.
- **Blender** (`C:/dev/blender/blender` at `2a6bb27278f`): layered actions, F-curves and their handles, the
  mixing and keying of the NLA, the Child Of constraint, the dependency graph's builders for rigs, and
  armature deform. Blender is under the GPL. The study took methods from it and no code.
- Both studies read and ran nothing. The session checked the main findings in the two code bases before it
  changed the design.

### What was wrong, and what changed
| What the design said | What the code showed | The change |
|---|---|---|
| A normal is transformed by its vertex's mixed matrix | That is wrong for a joint with scale. ozz takes a second palette for such joints | The cofactor matrix of the mixed matrix (part 4) |
| A key edit makes two segments to each side stale | Only under a rule for AUTO tangents that reads two neighbours, and the design had no rule. Blender's default solves over a whole run of keys | AUTO reads its key and its two neighbours (part 2) |
| Characters that hold hands are the example of a cycle | Two characters that look at each other are a cycle too, unless the rigger foresaw it. One rig's phases can't serve two shots that need opposite orders | Phases that the compiler finds, which the owner chose on 2027-01-01 (part 5). Decision 5 changed |
| The units on a cycle fail | Blender evaluates without one relation of the cycle | The binding that closes the cycle is left out, in a fixed order (part 5) |
| An ADD layer on a scale can't be keyed when `below` is 0 | When the value is 0 too, every key fits. Blender writes 1 | The same (part 2) |
| A cursor remembers each channel's segment | A frame would read seven columns for each channel across megabytes. ozz interpolates from a buffer for each character | A copy of the current segment in the scratch, 64 bytes a channel (part 2) |
| Samples of a `QUAT` group are interpolated spherically | ozz normalizes a linear mix. The two differ by 0.0012° for samples 10° apart | The same (part 2) |
| Dual quaternions mix rigid motions | Joints have scale. Blender keeps a scale matrix beside each dual quaternion and fixes the signs | A second array of scale and shear, and the rule for signs. Blender's correction of the translation is left open (part 4) |
| A joint comes after its parent | ozz orders joints depth-first, so a limb is one range | The same, and passes over a range after a solver (part 3) |

### What was added
- **Layers:** a weight for each mask entry, `outside` (what a layer gives outside its part), a name, and a
  command that sets a field on the layers of one name on several blocks.
- **Keying:** a refusal is for one target; keys that could not show are refused (a muted layer, a solo
  elsewhere, a masked target, a time outside the part); the first and last key of a cyclic channel are kept
  together; the result names the weight that a key was divided by.
- **Curves:** an INT channel may interpolate and is rounded; sampled channels are stored by time.
- **Commands:** `makeAdditive`; `reduce` measures its error on the joints below; `bake` can write where a
  target ends up; `matchIkFk` and `matchSpace` take a range of frames.
- **Rigs:** switches on `rig.childOf` for each axis of the parent's transform; an output of `rig.ik.twoBone`
  that says whether the goal was in reach, and a soft end of the reach.
- **Scheduling:** small units share a task.

### What was looked at and not taken
- **ozz's mix of layers,** a weighted sum divided by the sum of the weights, in which the order of the
  layers doesn't count. The design keeps a stack of layers, as Maya and Blender's NLA have.
- **ozz's fallback to the rest pose** when the weights of all layers sum to less than a threshold. In a
  stack, the value below the first layer is the stored value.
- **ozz's additive rotation,** a normalized mix of the identity and the layer's rotation. The design keeps
  the power ([part 2](02-curves-and-actions.md), "How layers mix").
- **Registers with four joints to an element,** by component. That layout suits operations on whole poses,
  and most of a rig's operations touch single joints.
- **Leaving out one weight of a vertex and computing it as 1 minus the others.** The weights are stored in
  groups of four floats, so nothing would be saved.
- **ozz's 16-bit translations and its estimated reciprocals and square roots.**
- **Blender's smoothing of automatic handles** over a run of keys ([part 2](02-curves-and-actions.md),
  "Keys").
- **Blender's modifiers on curves,** such as noise and stepped time.
- **A reach of a full turn for an ADD layer on a rotation.** Blender's power doesn't take the short way
  round, so a layer at weight `w` reaches `w·360°`. The design takes the short way and reaches `w·180°`.

### What the studies confirmed
- **The keying formulas.** The Blender study derived the REPLACE key for a `QUAT` group, both limits of
  reach, and the third case of a layer above again, by hand. All hold. The formulas for numbers equal the
  inverses in Blender's NLA. Blender can't take out a full REPLACE above or a multiplication by 0 either.
- **Holds.** Blender writes animated values into the block, so the next change of frame overwrites an edit
  that was not keyed. A hold loses the edit at the same moment, by a stated rule.
- **The layout of a character's data.** ozz and the design agree on joints that follow their parents in one
  pass, on shared immutable data with buffers for each character, on playback state outside the clip, on signs of
  quaternions fixed when keys are written, on constant channels folded away, and on a palette of joint
  transforms times inverse bind matrices with 16-bit joint numbers.
- **Neither repository has a measured time that bears on a target.**

## The fourth test
On 2027-01-01 the owner chose phases that the compiler finds (decision 5). A fresh subagent then tried to
prove that part of the design false (commit `eb858aa`). It read the design, Blender's dependency graph and
coredcc's `drive/`.

### What broke, and what changed
| Claim | What the test found | Change |
|---|---|---|
| A binding to another character's joint waits for that character | The joint's matrix is relative to the character's object, and nothing waited for that object. A reader got the object's place of the frame before. A character that carries the one it reaches for was a cycle that nothing noticed | The binding waits for the other character's object, and a bound place in the world waits for the character's own object ([part 3](03-rigs.md), [part 5](05-evaluation-and-speed.md)). [Part 1](01-driven-values.md) has a fourth diagnostic |
| With two rules for registers, two phases give the same result in either order | The rule for a joint's earlier value spoke only of the value's readers. A solver's value of a joint that a later node set again could land last, in a whole instance too | A phase runs after every phase whose set is a part of its own. An earlier value goes to the joints' array only when its write and its reads are sure to run before the overwrite ([part 3](03-rigs.md)) |
| Split instances form a cycle only when a joint depends on itself | A named number could drive a control of another character, or an object that a rig reads, and no unit ordered that | A named number can't drive a control. An object that one drives waits for the number's phase ([part 3](03-rigs.md), [part 5](05-evaluation-and-speed.md)) |
| `rig.switch` skips the inputs that it doesn't select | An operation behind an input could run before the selector, and the skip then tested the selector of the evaluation before | An operation is skipped only when the selector is sure to run before it ([part 3](03-rigs.md)) |
| The graph of units is rebuilt when bindings or the document's structure change | A new program has other phases, and nothing rebuilt the graph | A new program rebuilds it ([part 5](05-evaluation-and-speed.md)) |
| Earlier versions failed the units on a cycle "as coredcc fails the objects on a cycle of drivers" | coredcc leaves out the link that closes a cycle, in order (`drive/sync.cc`) | The sentence is corrected, and the design's rule is compared with that code ([part 5](05-evaluation-and-speed.md)) |

### Smaller gaps that were closed
- What the constant phase computes is recorded with the phase whose set is empty.
- The phases of one instance that fall into one level run in the program's order.
- Part 3 now says that a split instance has a version for each phase.
- `rig.bound` tells a graph whether an input is bound, and an unbound transform is a place in the rig's
  space.
- The binding that is left out of a cycle depends on names, and it is left out for the whole shot. Part 5
  now says both.
- Every character of a rig pays for the phases, split or not. Part 5 now says so.
- A driver graph can't drive a channel of a control ([part 1](01-driven-values.md)). The test had named
  this as a question that it didn't check.

### What the test could not break
- **The argument that split instances form a cycle only when a value depends on itself,** once the waits
  above are added.
- **The rule that only instances on a cycle of whole instances are split.**
- **The two examples,** followed step by step, and these variations: hips that depend on both feet, three
  characters in a ring, a hand goal and a look-at in one rig, a prop on the character's own socket, and
  two heads that aim at sockets on each other's necks.
- **The three claims about Blender:** `bone_target_opcode`, the order of single bones, and evaluation past
  a cycle. One difference: Blender reads whatever value the target of the left-out relation holds, and
  the design leaves the binding out.

### What the test left open
- What a number input of a rig is bound to. The README lists it as an open question.
- How coredcc evaluates an object early, and whether an edit of a link in a `GraphDef` reaches the
  scheduler.
- The pose cache for an instance with a version for each phase.
- Any cost.

## What survived the first three tests
- **The quotations.** The third test compared those in the changed text with the code word for word, at
  the commits that forgedcc's master pins.
- **The facts about today's code that the changed text cites:** the pins and the counts of later commits,
  the listeners on the ChangeBus, the evaluator's test for a new box, the usage of the page buffers, the two
  device limits that are raised, the search for the sun's split, and the key of a rig's structure.
- **The numbers that the second test's changes introduced:** 58 KB for a hero's cached frame, 17,000 frames
  in 1 GB, 0.7 ns for half a tick, the strict limits of a quaternion's reach, and the rounding of a tick.
- **From the first version:** the tick and its divisors, the Hermite coefficients, the Bezier control points,
  the keying formulas for numbers and scale channels, and 147 days for exact ticks in a double.

## What was never verified
- **No target.** Nothing was built, no test was run, no prototype was written, and no target was measured.
  The first test judged two targets to be the least certain ([part 5](05-evaluation-and-speed.md),
  "Targets").
- **The answers to the fourth test.** No test tried to prove them false. They include the waits for
  characters' objects, the order of phases by their sets, the rule for a joint's earlier values, the phase
  of a named number, and `rig.bound`.
- **The other changes after the two studies.** No pressure test tried to prove them false. They include the
  cofactor matrix for normals, the copy of each channel's segment, and the rule for AUTO tangents.
  - The Blender study's checks of the quaternion formulas were derivations by hand. No numbers were run.
  - The studies' judgments of the targets come from reading ozz's code, which has no timings.
- **The changes that answer the third test.** No fourth test tried to prove them false. The changes include
  a hold that belongs to a scene and a tick, a binding that reads a joint's final matrix,
  the third case of a layer that can't be taken out, and the three things that `scene/` needs for a bound
  object's box.
- **Whether a plain field's accessor lets coredcc's helper put driven values over a copy of a struct**
  ([part 1](01-driven-values.md), "How a reader gets the evaluated value").
- **Numbers called measured.** They were copied from the other repositories' documents and not measured
  again.
- **Claims about production data:** how many channels of a shot are constant, and how many curves are
  weighted.
- **A round trip through a host without the modules:** whether attachments of unregistered types keep their
  references, and whether a graph of an unregistered kind is saved as it was loaded.
- **Whether a joint's value in a procedural graph is a member that a datapath reaches.**
- **Three facts about today's code that the design cites from surveys:** loading charges 96 bytes for an
  item of a list, a Bytes payload can be shared by a save and a snapshot, and forgedcc's project file has no
  sections.
- **Whether a transform model written in a script is bound to the script's thread.**
- **Three rules of WebGPU that part 4 relies on** come from the specification and were not checked in Dawn:
  the default limit of 128 MiB for a storage binding, the default alignment of 256 bytes for a binding's
  offset, and the rule that a buffer written as storage in a dispatch can't be used in another way there.
- **Whether a frame that is set without an undo step marks the document as changed** for forgedcc's save.
- **How `scene/` registers a `Spatial` that is "asked each time".** So it is not known how much of what a
  bound object's box needs is in coredcc already.
- **The later commits that forgedcc's master pins.**
  - coredcc: 15 commits. They add plugin parts, replaceable node types and API structs. They were listed and
    not read in full.
  - UberTopo: 130 commits, up to `09df50e7`. Of the files that the design cites,
    `dcc/proc/generated_block.h` and `CMakeLists.txt` differ. One quoted sentence changed: `generated_state`
    now also looks at `ProcOps::revision`, and [part 6](06-hosts-and-agents.md) quotes the later text. The
    other quoted sentences are the same.
