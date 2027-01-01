# 5. Evaluation and speed

What a frame does, in which order, on which threads, what is kept between frames, and the numbers the design
aims at.

Part of [the animation and rigging design](README.md). Nothing here is built, and no number called a target
has been measured.

## The principle
**Compile on the main thread, run anywhere.**

1. **Blocks become programs.** Actions, animations and rigs are compiled into immutable programs, on the main
   thread, a little at a time as they are edited ([part 2](02-curves-and-actions.md), [part 3](03-rigs.md)).
2. **Programs and inputs become results.** Running a program reads no block, and needs neither a Library nor
   a Context. Any thread may do it.
3. **Results go to readers by version.** A reader polls a version and takes what moved, as a renderer does
   with render geometry.

What follows from it:
- Characters are evaluated side by side.
- Frames other than the current one can be computed in the background, which is what cached playback is.
- A pose at another time can be had without changing the document (ghosts, paths of motion, bakes).
- The run part can be tested with no document. That is the split decision 12 asks of a procedural system:
  a run part, and an author part that links the rest of coredcc.

## A frame
The host sets `scene.frame` and calls `evaluateScene`. Its sources are asked in order
([part 1](01-driven-values.md), "The order of sources in a frame").

1. **Curves.** The time becomes a tick. Each animation that can change with time is evaluated into its value
   slots. The values go three ways: object channels are kept for `overridesOf`, control channels go into their
   rig instance's inputs, and the others go into the `DrivenValues` table.
2. **Rigs.** The units (below) run level by level. Each one takes its results from the cache, or gathers its
   inputs and runs its program. The results are joint matrices, the channels of attached objects, and named
   numbers for the table.
3. **Driver graphs,** as today.
4. **Publishing.** The table posts for members that moved. The sources notify the objects whose channels
   moved, with `kDrivenAspect`.
5. **The scene's pass,** over the notified objects only ([part 1](01-driven-values.md), "What has to change in
   the scene evaluator").
6. **Readers.** A renderer finds new versions of palettes, and deforms. It finds moved members, and updates
   its materials and lights.

## Units
A unit is the smallest thing that is evaluated as a whole, by one thread.

| Unit | Depends on |
|---|---|
| An animation: one block's layers | the time |
| A phase of a rig instance | its animation, its inputs from outside, its earlier phases |
| An object's transform that a rig reads | its own animation, and its parents |
| An object attached to a socket | the phase that sets the socket |

- **Dependencies come from bindings, not from running.** A pose says what each input is bound to. So the graph
  of units is known before a frame starts.
- **It is rebuilt when bindings or the document's structure change,** not each frame. The Library's change log
  names the blocks an epoch move was about, so a rebuild touches those.
- **Units are sorted into levels.** Those of one level don't depend on each other and run in parallel. A level
  with few units runs inline.
- **A frame schedules tens to hundreds of units,** not tens of thousands of nodes. That keeps the cost of
  scheduling out of the frame, and it is the main difference from a system that schedules each channel.
- **An object that a rig reads** is evaluated ahead of the scene's pass, with its transform type's model along
  its chain of parents. `SceneDrivers` does the same with its transform nodes. Such objects are few.

### Cycles
Two characters that hold each other's hands depend on each other as wholes, and not joint by joint.

- **A cycle between units is a diagnostic,** which names the units and the inputs that close it. The units on
  it fail, as objects on a cycle of drivers do. Nothing is evaluated with the values of the frame before: a
  pose would then depend on which frame came before it, and a cached frame would differ from a computed one.
- **The way out is phases.** A rig may name phases (`body`, `hands`) and put parts of its graph in them.
  - A phase reads only its own and earlier phases.
  - Each phase of each instance is a unit.
  - The two characters then evaluate as A's body, B's body, A's hands (which read B's body), B's hands.
- **This is coarser than Maya and Blender,** which order single channels and bones. The price is paid on
  purpose. What a rig can't express with phases isn't supported.

## What is computed again

| What changed | What runs |
|---|---|
| The time | animations that have a channel that isn't constant; rig phases whose inputs moved, or that read the time |
| A control, by hand | that character's phases, and what depends on them |
| A key | one page of a clip program is made again; the animation; what depends on it |
| A value in a rig's graph | a new table of constants; every instance of that rig |
| The structure of a rig's graph | a new program; its instances are made again |
| The document's structure | binding, for the blocks the change log names |

- **A unit whose inputs are bit for bit what they were doesn't run,** and its version doesn't move. So what
  depends on it doesn't run either. `graph/` has the same early cutoff.
- **Not planned: running part of a program.** A compiler could record which operations each control reaches,
  and a drag could run only those. Other systems need that because their rigs take tens of milliseconds. At
  half a millisecond a rig it isn't worth its complexity.

## The pose cache
What makes playback of a finished scene cost almost nothing, and what makes scrubbing smooth.

- **What is kept:** for each character and tick, what readers take: joint matrices, named numbers, and the
  channels of attached objects. A hero's frame is 29 KB, and 1,000 frames are 29 MB.
- **What is not kept:**
  - Values of plain properties and object channels. Curves are cheap enough to evaluate each time.
  - Deformed positions. The GPU makes them from a cached palette. A cache of them on the CPU, for meshes with
    heavy smoothing, can be added under the same rules.
- **What makes an entry stale:** an edit names the stretch of time it can affect.
  - A key edit affects the segments beside the key, or the whole curve if the curve repeats.
  - That stretch goes stale for the animation's unit and, through the graph of units, for everything that
    depends on it.
  - A change of a rig's values or structure makes everything of that rig stale.
  - A held control makes only the current frame's entry unusable.
- **Filling:** tasks on litestl's pool compute frames outward from the playhead, within the scene's range and
  a budget of memory.
  - The main thread never waits for one.
  - A result is taken only if the versions it was computed from are still current.
- **Playing a cached frame** copies a palette and moves a version.
- **A unit can't be cached** if it reads something that only the main thread can evaluate, such as a transform
  model written in a script. It is evaluated live at the current time. Nothing else changes for it.

## Poses at other times
The same call that fills the cache is open to other code: results of chosen units at chosen ticks.
- **Ghosts:** a character drawn at the frames before and after.
- **Paths of motion:** a joint's or a control's position over a range.
- **Bakes:** `core.anim.curve.bake` samples evaluated values into keys or samples.
- **An agent's check:** where a hand is at frames 10, 20 and 30, as numbers
  ([part 6](06-hosts-and-agents.md)).

## Threads
- **The main thread does everything that touches a Library:** binding, compiling, gathering a unit's inputs
  from blocks, publishing, notifications. coredcc's public API is single-threaded, and this design doesn't
  change that.
- **Workers run units, cache tasks and deformation.** They come from litestl's pool, which has at most 12
  workers and is shared with BVH builds and with UberTopo.
- **Rules that litestl's pool sets:**
  - A nested `parallel_for` can starve the pool. So a unit runs on one thread and starts no parallel loop. A
    mesh's deformation is spread over threads from the main thread, not from inside a unit.
  - `get_stringkey` takes no lock. So programs hold indices and no names.
- **A browser's main thread can't use the pool** (`poolUsable()`). Everything then runs inline, in the same
  order, with the same results.
- **A pose in flight:** a worker may hold a program that an edit has replaced. Programs are immutable and
  counted, so it finishes on the old one, and its result is dropped by the version check.

## The same result everywhere
- **One unit, one thread, in the program's order.** So a result doesn't depend on the number of threads, nor
  on whether it came from the cache.
- **No fast-math, and no multiply-add that the compiler fuses by itself,** as UberTopo's rules and litestl's
  `-ffp-contract=off` have it.
- **Solvers that iterate do a fixed number of rounds.**
- **Not promised: the same bits from two compilers.** Sines, cosines and arc tangents come from the C
  library, and MSVC, clang and WASM may differ in the last place. A test should say by how much. If bit
  equality across builds is wanted, those functions have to be coredcc's own.

## Targets
Goals for a plan to confirm with a prototype before it relies on them. The machine is the one coredcc's
numbers come from, a Core Ultra 9. The test scene's sizes are part of the targets:
- **A hero:** 600 joints, 300 controls, a program of 1,500 operations, 5,000 channels, a mesh of 200,000
  vertices with 8 influences and 150 shapes.
- **A background character:** 60 joints, 400 channels, 20,000 vertices with 4 influences.

| What | Target | Why it should be reachable |
|---|---|---|
| 10,000 channels at one time | 0.25 ms, one thread | 25 ns each: a test of the remembered segment, and a cubic |
| A hero's rig | 0.5 ms, one thread | 1,500 calls of small kernels over flat arrays |
| 10 heroes and 100 background characters, curves and rigs | 3 ms, four threads | about 10 ms of independent units |
| A million vertices with 4 influences, on the CPU | 4 ms, four threads | 16 ns a vertex for a thread |
| A character's frame from the cache | 0.05 ms | a copy of 29 KB |
| The scene's pass when the time changed: 100,000 objects, 100 of them driven | 3 ms | an unchanged pass takes 2.7 ms today |
| A key edited in an action of 5,000 channels, with its undo record | 1 ms | one channel's columns and one page |
| A parameter dragged in a rig's graph | no compile | `values()` fills a new table of constants |
| A hero's graph compiled | 50 ms | hashing the structure of 100,000 nodes takes 34 ms today |
| A control dragged: from the event to the deformed picture | within one frame of the display | one rig, one palette, one skin pass |

A frame of 24 a second has 41.7 ms, and one of 60 has 16.7 ms. The scene above should take under 6 ms for
curves, rigs and the scene's pass together, which leaves the rest to the renderer.

## What is measured today
These are coredcc's and UberTopo's own numbers, from their documents. They are why the design doesn't build
on the parts named.

| What | Measured | Where |
|---|---|---|
| The scene's pass when the time changed, 100,000 objects | 21.3 ms (a full pass) | coredcc `scene-evaluation.md` |
| The same, one object moved | 2.6 ms | the same |
| A provider call for each object that does nothing, 100,000 objects | 0.2 to 1 ms a pass | the same |
| `graph/`: a chain of 10,000 nodes, evaluated in full | 8.3 ms, about 0.8 µs a node | coredcc `graph-evaluation.md` |
| `graph/`: memory for a cached kernel with its inputs | about 0.7 KB | `graph/instance.h` |
| A transform node for every object in the drivers' graph | 70 ms for an epoch move, 1,848 bytes each | `scene-evaluation.md` |
| UberTopo's `set_positions`, every corner of about 100,000 triangles | 3.4 to 3.9 s | UberTopo `2026-12-28-faster-set-positions.md` |
| A complex's render geometry filled, 200,000 triangles | 52 ms | UberTopo `2026-12-20-b3-render-geometry.md` |
| UberTopo's procedural run, unchanged | 0.1 to 0.2 ms | UberTopo `2026-12-24-placement-record-outcome.md` |
| The same, a changed run over 100,000 rows | 0.2 to 0.6 s for an op | the same |

## Memory
- **A program:** 16 bytes an operation. A hero's is tens of kilobytes, shared by its instances.
- **An instance:** about 100 KB for a hero.
- **Keys:** 42 bytes a key, and about 56 bytes a compiled segment.
  - A hand-keyed shot of 5,000 channels with 30 keys each is 6 MB of keys and 8 MB compiled.
  - Data with a key on every frame should be samples, at 4 or 8 bytes each.
- **The pose cache:** a budget that the host sets. At 29 KB a frame, 1 GB holds 34,000 frames of a hero.
- **Deformed objects on the GPU:** 24 bytes a vertex for each.

## What was turned down

| Choice | Why not |
|---|---|
| Joints as objects | [part 3](03-rigs.md), "Why joints are not objects" |
| coredcc's graph evaluator for rigs | about 0.8 µs a node, the main thread only, a matrix as heap memory; decision 10 keeps it for small graphs |
| UberTopo's procedural evaluator for rigs | it caches whole collections by their content and runs on one thread; it is made for results that change when someone edits, not 24 times a second; and decision 14 puts the skeletal system in coredcc |
| Writing animated values into blocks | [part 1](01-driven-values.md), "The rule that stays" |
| One graph of every channel and bone, ordered each frame | it handles every cycle, and its scheduling is what makes such systems slow |
| Skinning in each pass's vertex shader | [part 4](04-deformation.md), "forgedcc's renderer" |
| A runtime library from outside (ozz-animation, ACL) | third-party libraries stay out of coredcc and UberTopo, and the data has to stay editable |
