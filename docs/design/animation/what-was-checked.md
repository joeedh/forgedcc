# What was checked

This file records how the [animation and rigging design](README.md) was checked: what was read, what two
pressure tests broke, how the design changed each time, and what was never verified.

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
- Both tests read code and documents. They built nothing and ran nothing.
- After each test, the session checked the main findings against the code before it changed the design.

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
- **Among the files that the design cites, the 15 later coredcc commits change two:** a comment in
  `api/change_bus.h`, and `docs/modules.md`.
- **The math held:** the keying formulas for numbers and scale channels, the formula for a quaternion under a
  REPLACE layer and both reach limits, the tick counts, the sizes, and the containment of linear skinning in
  the joints' boxes.

## What survived both tests
- The other quotations, symbols, limits and measured numbers that the design cites.
- The math: the tick and its divisors, the Hermite coefficients, the Bezier control points, the keying
  formulas, and the sizes.

## What was never verified
- **No target.** Nothing was built, no test was run, no prototype was written, and no target was measured.
  The first test judged two targets to be the least certain ([part 5](05-evaluation-and-speed.md),
  "Targets").
- **The changes that answer the second test.** No third test tried to prove them false. The changes include
  the rig's own structure in the program's hash, the rule for BOOL, INT and ENUM targets, a binding that
  reads one phase, the two mechanisms for a picture of another frame, and the bounds that `scene/` takes
  from a module.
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
- **WebGPU's default limit of 128 MiB for a storage binding** comes from the specification. Dawn's value
  was not checked.
- **The later commits that forgedcc's master pins.**
  - coredcc: 15 commits. They add plugin parts, replaceable node types and API structs. They were listed and
    not read in full.
  - UberTopo: 130 commits, up to `09df50e7`. Of the files that the design cites,
    `dcc/proc/generated_block.h` and `CMakeLists.txt` differ. One quoted sentence changed: `generated_state`
    now also looks at `ProcOps::revision`, and [part 6](06-hosts-and-agents.md) quotes the later text. The
    other quoted sentences are the same.
