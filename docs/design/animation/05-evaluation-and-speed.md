# 5. Evaluation and speed

This part describes what a frame does, in which order and on which threads, what is kept between frames, and
which numbers the design aims at.

Part of [the animation and rigging design](README.md). Nothing here is built, and no number called a target
has been measured.

## The principle
**Programs are compiled on the main thread and can run on any thread.**

1. **Blocks are compiled into programs.** Actions, animations and rigs are compiled into immutable programs on
   the main thread, a little at a time as they are edited ([part 2](02-curves-and-actions.md),
   [part 3](03-rigs.md)).
2. **A program turns inputs into results.** A running program reads no block and needs neither a Library nor
   a Context, so any thread may run it.
3. **Readers get results by version.** A reader polls a version number and takes the results that moved, as a
   renderer does with render geometry.

The principle has these consequences:
- Characters are evaluated in parallel.
- Frames other than the current one can be computed in the background. Cached playback works this way.
- A pose at another time can be computed without changing the document (for ghosts, paths of motion and
  bakes). A mechanism that a graph generates is the exception ([part 6](06-hosts-and-agents.md)).
- The run part can be tested with no document.
  - Decision 12 asks a similar split of a procedural system: "a run part, on litestl and UberTopo only, and
    an author part that links coredcc".
  - The two splits are not the same. The run part of this design is inside coredcc and uses coredcc's `base`.

## A frame
The host sets `scene.frame` and calls `evaluateScene`. The sources are asked in a fixed order
([part 1](01-driven-values.md), "The order of sources in a frame").

1. **Curves.** Evaluation first converts the time to a tick. It then evaluates each animation that can change
   with time into the animation's value slots, and puts held values over the results. The values then go to
   three places: object channels are kept for `overridesOf`, control channels go into the inputs of their rig
   instance, and all other values go into the `DrivenValues` table.
2. **Rigs.** The units (below) run level by level. Each unit takes its results from the cache, or gathers its
   inputs and runs its program. The results are joint matrices, the channels of attached objects, and named
   numbers for the table.
3. **Notifying.** The curve and rig sources notify the objects whose channels moved, with `kDrivenAspect`. The
   table posts notifications for the members that moved. This step comes before the driver graphs, so a
   graph that reads one of those objects or members is evaluated in this frame.
4. **Driver graphs** run as they do today. The table then posts again, for the members that a graph drove.
5. **The scene's pass** runs over the notified objects only ([part 1](01-driven-values.md), "What has to
   change in the scene evaluator").
6. **Readers.** A renderer finds new versions of palettes and deforms the meshes. It finds the members that
   moved and updates its materials and lights.

An earlier version of this design notified after the driver graphs. The first pressure test showed that a
graph which reads a rig-driven object would then be one evaluation late.

## Units
Evaluation is divided into units. One thread evaluates a whole unit, and no unit is split between threads.

| Unit | Depends on |
|---|---|
| An animation: one block's layers | the time |
| A rig instance | its animation, and everything that its bound inputs read ("Cycles", below, lists it) |
| A phase of a rig instance that lies on a cycle ("Cycles", below) | the instance's animation, what the phase's inputs are bound to, and the phases it reads |
| An object's transform that a rig reads | its own animation, its parents, and a rig whose named number drives one of its channels |
| An object attached to a socket | the instance that sets the socket, or the phase of a split instance |

- **Dependencies come from bindings and not from running a program.** A pose says what each input is bound
  to, so the graph of units is known before a frame starts.
- **The graph of units is rebuilt when bindings, a rig's program or the document's structure change,** and
  not on each frame. The Library's change log names the blocks that an epoch move was about, so a rebuild
  touches only those blocks.
  - A new program can have other phases. That changes what the characters of its rig wait for, and what
    the characters bound to their joints wait for.
- **Units are sorted into levels.** The units of one level don't depend on each other and run in parallel. A
  level with few units runs inline.
- **Small units share a task.** A background character's units take tens of microseconds, and a task for
  each would cost a noticeable part of that. So the loop over a level gives a worker a run of units at a
  time. ozz-animation's sample for many characters splits its characters the same way
  (`samples/multithread/README.md`).
- **A frame schedules tens to hundreds of units,** not tens of thousands of nodes. So scheduling costs a frame
  little. This is the main difference from a system that schedules each channel.
- **An object that a rig reads** is evaluated before the scene's pass, with its transform type's model, along
  its chain of parents. `SceneDrivers` does the same with its transform nodes. Few objects are read by rigs.
  - The character's own object is evaluated the same way when one of its rig's bound inputs is a place in
    the world.
  - So is the object of a character whose joint or socket an input of another rig is bound to. A joint's
    matrix is relative to its character's object, so the reader needs that object's place too.

### Cycles
Two characters can depend on each other as wholes although no joint depends on itself. Each may hold the
other's hand, or look at the other's head.

- **A rig instance is one unit, unless it lies on a cycle.** The scheduler first builds the graph of units
  with whole instances. It then splits each instance that lies on a cycle into phases, and each of those
  phases is a unit. Every other instance stays whole.
- **The compiler finds a rig's phases, and a rigger names none.**
  - For each operation, the compiler works out which of the rig's inputs from outside the operation
    depends on, directly or through the operations that it reads.
  - The compiler follows a pose joint by joint. A solver for the left arm doesn't depend on what an earlier
    solver did to the right arm, although both wrote to the same pose.
  - The operations that depend on the same set of inputs form a phase. A phase reads only phases whose sets
    are part of its own.
  - A phase runs after every phase whose set is a part of its own, whether it reads that phase or not. So
    the phases of one rig never form a cycle among themselves.
  - The phases are part of the program, so every character of a rig has the same phases
    ([part 3](03-rigs.md), "From graph to program").
- **What a phase waits for comes from the character's pose.** A phase waits for whatever the inputs of its
  set are bound to, and an input that is bound to nothing adds no wait. So one rig gives different orders
  in different shots.
  - A binding to another character's joint or socket waits for one phase of that character: the phase that
    computes the joint's final matrix. That phase's set has every input that the joint or one of the
    joint's ancestors depends on. When the other character is whole, the binding waits for all of it.
  - The binding also waits for the other character's object, because a joint's matrix is relative to its
    character's object.
  - A bound input that is a place in the world waits for the character's own object as well. The input is
    brought into the rig's space with that object's place ([part 3](03-rigs.md), "What a rig reads from
    outside"). An input bound to an object or to another character's joint is such an input.
  - An object whose channel a named number drives waits for the phase that computes the number
    ([part 3](03-rigs.md), "What a rig gives").
- **Example: two characters hold hands.** Their rig has an input for each hand's goal, `handGoal_L` and
  `handGoal_R`, and each arm depends on its own goal only.
  - A's left hand holds B's right hand, and B's left hand holds A's right hand. So A's pose binds
    `handGoal_L` to B's right hand, B's pose binds `handGoal_L` to A's right hand, and `handGoal_R` stays
    unbound in both.
  - As wholes, A waits for B and B waits for A. Both are split.
  - A's phase for the left arm waits for B's phase for the right arm, which waits for no other character.
    B's phase for the left arm waits for A's phase for the right arm in the same way. The right arms run
    first, and then the left arms.
  - In another couple the right hands do the holding. Their poses bind `handGoal_R` and leave `handGoal_L`
    unbound, and the same rig serves both couples.
- **Example: two characters look at each other.** Each character's eyes aim at the other's head, through
  an input `lookAt`. The eyes depend on `lookAt`, and the head doesn't. So A's phase for the eyes waits for
  B's phase for the head, and B's phase for the eyes waits for A's phase for the head. The rigger didn't
  have to foresee the shot.
- **Split instances form a cycle only when a value depends on itself:** a joint's matrix, or a named
  number.
  - Every operation of a phase depends on every input in the phase's set. So a whole phase depends on what
    any of those inputs is bound to, and no wait between two characters is a false one.
  - Follow the waits around a cycle. They reach a character at a joint, which a binding or an attached
    object names, or at a named number that drives an object. They leave the character from one of its
    bound inputs. That input is in the set of the joint's or the number's phase, because every phase on
    the way has a set that is part of the set before it. So the joint or the number depends on the input,
    and through the input's binding on a value of the next character. Once around the cycle, the first
    value depends on itself.
  - An object on the way changes nothing. An object's place does depend on its parents, on a socket that
    the object is attached to, and on a named number that drives one of its channels.
  - The fourth pressure test could not break this argument. It did find three waits that the design had
    left out: for the other character's object, for the character's own object, and for a named number
    ([what was checked](what-was-checked.md), "The fourth test").
- **What remains a cycle** is a value that depends on itself, as far as the compiler can tell:
  - A's left hand follows B's right hand, and B's right hand follows A's left hand.
  - A's head aims at B's head, and B's head aims at A's. Only the place of B's head matters to A, and B's
    aim doesn't move that place. The compiler can't use this: it follows whole joints, and a joint's
    matrix holds the joint's place and its turn together. The shot works when each `lookAt` is bound to a
    socket on a joint that the aim doesn't turn, the neck for example.
  - The compiler reads the graph and not the values. An operation depends on an input even at a frame
    where a weight of 0 or a `rig.switch` takes the input's effect away.
- **The order is worked out for whole joints, and for nothing smaller.** Blender orders bones in the same
  way. A constraint on a bone there waits for the final step of a target bone in another armature
  (`bone_target_opcode` in `depsgraph/intern/builder/deg_builder_relations.cc`). A system that orders
  single channels could evaluate the two heads, and this design accepts that it can't.
- **A cycle that remains gives a diagnostic** that names the units and the bindings that close the cycle.
- **Evaluation goes on without the binding that closes a cycle.** An input whose binding is left out reads
  its default, as an unbound input does. A named number whose binding is left out drives nothing.
  - Parents and attachments to sockets are always kept. They can't form a cycle without a binding, because
    a rig without a bound input waits for no object.
  - The bindings of inputs and of named numbers are then taken in a fixed order, by the names of their
    characters and of the inputs and numbers. A binding is left out when it would close a cycle with what
    was taken before it, in the graph with the split instances. So the same binding is left out on every
    run and on every thread.
  - coredcc's `SceneDrivers` treats its links the same way: "Then readers, time and drivers, one at a time
    in order: those that would close a cycle are left out" (`drive/sync.cc`).
  - The binding is left out at every frame of the shot, also at frames where a weight takes the cycle's
    effect away. Renaming a character can change which binding is left out. The diagnostic names the
    bindings of the cycle, so a person can unbind another of them.
  - The first three versions of this design failed every unit on the cycle. One binding then stopped two
    characters. Blender goes on as well: it warns, and evaluates without waiting for one relation of the
    cycle (`depsgraph/intern/builder/deg_builder_cycle.cc`).
  - No unit is evaluated with values of the previous frame. A pose would then depend on which frame came
    before it, and a cached frame would differ from a computed one.
- **How a split instance runs.**
  - The phases of one instance never run at the same time. Those that fall into one level run one after
    another on one thread, in the program's order.
  - Two phases may run in either order when neither set is a part of the other, and the result is the
    same. The compiler keeps their values apart ([part 3](03-rigs.md), "From graph to program").
  - A split instance gives the same bits as a whole one, because the same operations run on the same
    values.
  - A split instance has a version for each phase. A unit that waits for one phase runs again only when
    that phase's results moved.
- **Earlier versions of this design had phases that a rigger named,** with a `rig.phase` node that ended a
  phase on a pose link. The owner confirmed those, and the study of Blender's code then showed two limits:
  - A rigger had to foresee each cycle. Two characters that look at each other were a cycle unless their
    rig posed the eyes in a later phase than the head.
  - A rig's phases were the same for every character and every shot. Of two couples that hold hands, one
    with the left hands and one with the right, a rig could serve only one.
  - Blender has neither limit. It orders the steps of single bones, and it builds that order from each
    scene's constraints (`depsgraph/intern/builder/deg_builder_relations_rig.cc`).
  - The owner chose phases that the compiler finds, on 2027-01-01.
- **What the found phases cost.**
  - The compiler needs a pass that follows each joint through the operations.
  - An operation over a range of joints is cut where the range crosses into another phase. The pass from
    local space to the rig's space becomes one pass for each phase. The target for a hero's rig doesn't
    count the added operations.
  - A value that crosses from one phase to another can't share its register, so a program needs more
    registers than it would without phases.
  - Every character of the rig pays these costs, split or not, because all of them share one program.

## What is computed again

| What changed | What runs |
|---|---|
| The time | animations that have a channel that isn't constant; rig instances whose inputs moved, or that read the time |
| A control, by hand | that character's instance, and the units that depend on it |
| A key | one page of a clip program is rebuilt; the animation runs; the units that depend on it run |
| A stored value that layers mix with | the animation's table of stored values is replaced; the animation runs; the units that depend on it run |
| A number in a rig's graph, a joint's rest transform, a control's offset or limits | a new table of values is made and the constant phase runs once; every instance of that rig runs |
| The structure of a rig's graph: a node, a link, a string or an enum literal | a new program is compiled; the rig's instances are made again; the graph of units is rebuilt |
| The structure of a skeleton or a rig: a joint or a control added, removed, renamed or moved to another parent; the order of joints; a control's transform type or custom channels; a socket | the same |
| A layer's weight, offset, scale, mute or mask | binding, if the layer's targets change; the animation runs; the units that depend on it run |
| An object that a rig reads, moved by hand | the units that read it run |
| The document's structure | binding, for the blocks that the change log names |

- **A unit doesn't run when its inputs are bit for bit what they were.** Its version doesn't move, so the
  units that depend on it don't run either. `graph/` has the same early cutoff.
- **Running part of a program is not planned.** A compiler could record which operations each control
  reaches, and a drag could run only those operations. Other systems need that because their rigs take tens
  of milliseconds. A rig that takes half a millisecond doesn't justify the added complexity.

## The pose cache
The pose cache makes playback of a finished scene cost almost nothing, and it makes scrubbing smooth.

- **The cache keeps what readers take,** for each character and tick: joint matrices, the two matrices of
  each control, named numbers, and the channels of attached objects. A hero's frame is 58 KB, so 1,000
  frames are 58 MB.
  - The controls' matrices are kept because a control's shape, a gizmo and `getEvaluated` read them on a
    cached frame as they do on a computed one.
- **The cache doesn't keep two things:**
  - Values of plain properties, object channels and control channels. Curves are cheap enough to evaluate
    each time.
  - Deformed positions. The GPU computes them from a cached palette. A CPU cache of positions, for meshes
    with heavy smoothing, would follow the same rules.
- **An edit names the stretch of time that it can affect,** and the cache entries in that stretch become
  stale.
  - A key edit affects the stretch from the key before the first key that the command wrote to the key after
    the last one. The command also writes the neighbours of an edited key, because it computes their AUTO
    tangents again. An AUTO tangent depends on its key and the two keys next to it
    ([part 2](02-curves-and-actions.md), "Keys"), so the stretch is two segments to each side of the edited
    key.
  - The study of Blender's code showed that this depends on the rule for AUTO tangents, which the first
    three versions of this design didn't state. Under Blender's default rule for new curves, one edit
    changes tangents along a whole run of keys.
  - The stretch has no end on a side where the curve has no further key, because the curve's values beyond
    its first and last keys come from those keys. If the curve repeats, the whole curve is affected. A
    channel's first key affects every time, because the target was not driven before.
  - The stretch is in the action's ticks. Each layer that plays the action maps the stretch to the scene's
    ticks with its own offset and scale, so one key edit can make several stretches of the scene stale. For a
    layer that repeats, every repetition is stale.
  - Those stretches go stale for the animation's unit and, through the graph of units, for every unit that
    depends on it.
- **Every other edit makes all entries stale** for the units that depend on what was edited:
  - a rig's values or structure, a skeleton, a rest transform;
  - a stored value that an animation mixes with, and a control that has no curve. Such a value counts at
    every time;
  - a layer's weight, offset, scale, mute or mask;
  - an object that a rig reads (an input, or the character's own object) when it is moved by hand.
- **A hold makes only the current frame's entry unusable.** A hold writes no stored value, and it ends when
  the time changes ([part 1](01-driven-values.md)).
- **Tasks on litestl's pool fill the cache.** They compute frames outward from the playhead, within the
  scene's range and a memory budget.
  - The main thread never waits for a cache task.
  - A result is accepted only if the versions it was computed from are still current.
- To play a cached frame, coredcc only copies the frame's results (58 KB for a hero) and increments one
  version.
- **Some units can't run on a worker.** A unit that reads something only the main thread can evaluate (a
  transform model written in a script, for example) is not cached.
  - Such a unit is evaluated on the main thread: live at the current time, and inside the call for a request
    at another time ("Poses at other times", below).
  - `TransformModel::evaluate` is pure, so such a unit still gives one pose for one time.
  - Every other unit is cached as usual.

## Poses at other times
Other code can use the call that fills the cache. The call returns the results of chosen units at chosen
ticks. It serves:
- **Ghosts:** a character drawn at the frames before and after the current one.
- **Paths of motion:** the position of a joint or a control over a range of frames.
- **Bakes:** `core.anim.curve.bake` samples evaluated values into keys or samples.
- **An agent's check:** where a hand is at frames 10, 20 and 30, as numbers
  ([part 6](06-hosts-and-agents.md)).

## Threads
- **The main thread does everything that touches a Library:** binding, compiling, gathering a unit's inputs
  from blocks, publishing and notifying. coredcc's public API is single-threaded, and this design doesn't
  change that.
- **Workers run units, cache tasks and deformation.** They come from litestl's pool, which has at most 12
  workers and is shared with BVH builds and with UberTopo.
- **litestl's pool sets two rules:**
  - A nested `parallel_for` can starve the pool. So a unit runs on one thread and starts no parallel loop. The
    main thread spreads a mesh's deformation over threads; a unit never does.
  - `get_stringkey` takes no lock. So programs hold indices and no names.
- **A browser's main thread can't use the pool** (coredcc's `poolUsable()`, `bvh/parallel.h`). Everything then
  runs inline, in the same order and with the same results.
- **An edit can replace a program while a worker still runs it.** Programs are immutable and
  reference-counted, so the worker finishes on the old program. The version check then drops the worker's
  result.

## The same result everywhere
- **One thread evaluates a unit, in the program's order.** So a result doesn't depend on the number of
  threads, and a cached result equals a computed one.
- **The run part has to be compiled without fast-math and without fused multiply-adds.**
  - UberTopo's build sets those flags, and coredcc gets them only when it is built under UberTopo:
    "UberTopo's flags above apply to coredcc too" (`UberTopo/CMakeLists.txt`).
  - Built on its own, coredcc sets them for the BVH's kernels only (`bvh/CMakeLists.txt`). So `animrun/` has to
    set the flags for itself.
- **Iterative solvers run a fixed number of rounds.**
- Builds from two different compilers may produce results that differ in their bits. Sines, cosines and arc
  tangents come from the C library, and the libraries of MSVC, clang and WASM may differ in the last place. A
  test should measure the difference.
  - litestl has functions without that difference. `math/detmath.h` has a sine, a cosine, an arc tangent and
    others that "give the same bits under every conforming compiler and platform". They work in doubles, and
    UberTopo uses them.
  - A rig that used those functions would do its trigonometry in doubles and round the results to floats.
    What that costs a rig is not measured.
  - An earlier version of this design said that coredcc would have to write such functions. The first
    pressure test found litestl's.

## Targets
The targets are goals for a plan to confirm with a prototype before the plan relies on them. The machine is
the one that coredcc's numbers come from, a Core Ultra 9. The sizes of the test scene are part of the targets:
- **A hero:** 600 joints, 300 controls, a program of 1,500 operations, 5,000 channels, a mesh of 200,000
  vertices with 8 influences and 150 shapes.
- **A background character:** 60 joints, 400 channels, 20,000 vertices with 4 influences.

| What | Target | Why it should be reachable |
|---|---|---|
| 10,000 channels at one time | 0.25 ms, one thread | 25 ns each: a test against the segment's copy in the scratch, and a cubic |
| A hero's rig | 0.5 ms, one thread | 1,500 calls of small kernels over flat arrays |
| 10 heroes and 100 background characters, curves and rigs | 3 ms, four threads | about 10 ms of independent units |
| A million vertices with 4 influences, on the CPU | 4 ms, four threads | 16 ns a vertex for a thread |
| A character's frame from the cache | 0.05 ms | a copy of 58 KB |
| The scene's pass when the time changed: 100,000 objects, 100 of them driven | 3 ms | an unchanged pass takes 2.7 ms today |
| A key edited in an action of 5,000 channels, with its undo record | 1 ms | one channel's columns and one page |
| A number dragged in a rig's graph | no compile | `values()` fills a new table of constants |
| A hero's graph compiled | 50 ms | hashing the structure of 100,000 nodes takes 34 ms today |
| A control dragged: from the event to the deformed picture | within one frame of the display | one rig, one palette, one skin pass |

A frame at 24 frames a second has 41.7 ms, and a frame at 60 has 16.7 ms. The scene above should take under
6 ms for curves, rigs and the scene's pass together. The renderer gets the rest of the frame.

The first pressure test judged two targets to be less certain than the others:
- **The deformation target is close to what memory delivers.** A vertex with four influences reads and writes
  about 96 bytes, so a million vertices in 4 ms move about 24 GB a second over four threads.
- **The target for the whole shot asks four threads for 3.3 times the speed of one,** and the main thread's
  gathering and publishing count against it.

The study of ozz-animation's code looked at four targets again. ozz's repository has no measured times, so
these are judgments from reading and not measurements:
- **The curves:** plausible with the copy of each channel's current segment
  ([part 2](02-curves-and-actions.md), "Evaluating"). The 25 ns don't cover a weighted segment, which runs
  a solver.
- **A hero's rig:** plausible while the kernels stay small. The target counts neither the passes that bring
  matrices up to date after a solver ([part 3](03-rigs.md), "Running a program") nor the cost of
  `rig.ik.chain`, `rig.ik.spline` and `rig.rbf`.
- **Deformation:** too optimistic with normals. The 16 ns count neither the normals' cofactor matrix nor
  the copy to a complex's render vertices, and the kernel may not use fused multiply-adds. A hero's mesh
  also has 8 influences where the row has 4.
- **The whole shot:** too optimistic. The first test's reason stands: four threads would have to give 3.3
  times the speed of one.

## What is measured today
These numbers are coredcc's and UberTopo's own, from their documents. They are the reason why the design
doesn't build on the parts named.

| What | Measured | Where |
|---|---|---|
| The scene's pass when the time changed, 100,000 objects | 21.3 ms (a full pass) | coredcc `scene-evaluation.md` |
| The same, one object moved | 2.6 ms | the same |
| A provider call for each object that does nothing, 100,000 objects | 0.2 to 1 ms a pass | the same |
| `graph/`: a chain of 10,000 nodes, evaluated in full | 8.3 ms, about 0.8 µs a node | coredcc `graph-evaluation.md` |
| `graph/`: memory for a cached kernel with its inputs | about 0.7 KB | `graph/instance.h` |
| A transform node for every object in the drivers' graph | 70 ms for an epoch move, 1,848 bytes each | `scene-evaluation.md` |
| UberTopo's `set_positions`, every corner of about 100,000 triangles | 3.4 to 3.9 s on a busy machine; 1.5 to 2 s named as what is left | UberTopo `2026-12-28-faster-set-positions.md` |
| A complex's render geometry filled, 200,000 triangles | 52 ms | UberTopo `2026-12-20-b3-render-geometry.md` |
| UberTopo's procedural run, unchanged | 0.1 to 0.2 ms | UberTopo `2026-12-24-placement-record-outcome.md` |
| The same, a changed run over 100,000 rows | 0.2 to 0.6 s for an op | the same |

## Memory
- **A program:** 16 bytes for each operation. A hero's program is tens of kilobytes, and its instances share
  it.
- **An instance:** about 120 KB for a hero, with its registers on top ([part 3](03-rigs.md), "An instance").
- **Scratch for curves:** 64 bytes for each channel that is not constant, which is 320 KB for a hero whose
  5,000 channels all change. Each task that evaluates the animation at a time of its own has such a
  scratch.
- **Keys:** 42 bytes for a key, and about 56 bytes for a compiled segment.
  - A hand-keyed shot of 5,000 channels with 30 keys each has 6 MB of keys and 8 MB of compiled segments.
  - Data with a key on every frame should be stored as samples, at 4 or 8 bytes each.
- **The pose cache:** the host sets a budget. At 58 KB a frame, 1 GB holds 17,000 frames of a hero.
- **Deformed objects on the GPU:** 36 bytes for each vertex of each object that has one UV set
  ([part 4](04-deformation.md), "forgedcc's renderer").

## What was turned down

| Choice | Why not |
|---|---|
| Joints as objects | [part 3](03-rigs.md), "Why joints are not objects" |
| coredcc's graph evaluator for rigs | about 0.8 µs a node, the main thread only, heap memory for a matrix; decision 10 keeps it for small graphs |
| UberTopo's procedural evaluator for rigs | it caches whole collections by their content and runs on one thread; it is made for results that change when someone edits, not 24 times a second; and decision 14 puts the skeletal system in coredcc |
| Writing animated values into blocks | [part 1](01-driven-values.md), "Driven values are kept beside stored values" |
| Writing a posed value into the stored value | the layers mix with the stored value, so the pose would move every other frame ([part 1](01-driven-values.md), "A hold") |
| One graph of every channel and bone, ordered on each frame | it handles every cycle, and its scheduling cost is what makes such systems slow |
| Skinning in each pass's vertex shader | [part 4](04-deformation.md), "forgedcc's renderer" |
| A runtime library from outside (ozz-animation, ACL) | third-party libraries stay out of coredcc and UberTopo, and the data has to stay editable |
