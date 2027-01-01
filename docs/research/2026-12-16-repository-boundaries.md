# Boundaries between litestl, coredcc, UberTopo and forgedcc

- Date: 2026-12-16. Asked for by the owner. This is a report with recommendations.
- On 2026-12-16 the owner answered the four questions in §6. The fixes and their order in §4 and §5 are still
  recommendations.
- Read at: forgedcc `19c3e48`, UberTopo `015b0b0`, coredcc `3db6fda`, litestl `20b5e1d`.
- Method: six agents surveyed the code and documents. The claims that the recommendations rest on were then
  checked in the source. Nothing was built for this report. §8 says what wasn't checked.
- A fresh agent then tried to prove the draft wrong. §9 records what broke and what changed.

## 1. In brief

- I found most **boundaries sound**. The code respects them better than the documents do.
  - UberTopo's kernel (about 64k lines without tests) includes no coredcc header. Only `dcc/` does (2.9k lines).
  - coredcc has no code built for UberTopo or forgedcc, and its modules follow their documented layers.
- **UberTopo's conflict goes away if "needs coredcc" is asked of each part of a procedural system.**
  - *Running* a generator must not need coredcc. It happens on worker threads, in batches, in simulations and
    in games, where there is no document.
  - *Authoring* one does need coredcc: parameters in a UI, undo, node graphs, user overrides, picking, overlays.
  - So UberTopo can own every procedural system and stay independent, if each system has a run part and an
    author part, in separate targets, and only the author part links coredcc.
- **The graph evaluator lives in UberTopo** (decided). UberTopo's DEC-025 still leaves it open (§3).
- People **edit coredcc's `GraphDef`** graphs (decided). A small bridge compiles it for UberTopo's
  evaluator.
  - coredcc can already edit, save and undo graphs that another program compiles. forgedcc's shading networks
    use this. The rest of the bridge is unproven, so a spike comes first (§5, step 8).
- **Four smaller faults need fixing.** None needs a new repository:
  - forgedcc can only get litestl and coredcc through UberTopo's build.
  - No CI of UberTopo's builds its coredcc adapter.
  - forgedcc triangulates UberTopo's complexes itself, so no other kind of geometry can be rendered.
  - forgedcc's extractor and network compiler can't be linked without UberTopo.

## 2. The boundaries today

| Boundary | State | Evidence |
|---|---|---|
| litestl knows nothing of its users | Holds, with leftovers | `io/binfile.h` and `io/serial.h` use `namespace sculptcore::io`. `attr/` and `solve/` have one user, UberTopo, but are separate targets |
| coredcc doesn't know its hosts | Holds | Products are named only in comments and documents |
| coredcc's layers | Hold | Includes and link lines match `docs/modules.md`. `graph/` links `command/` for three files only: `ops.h`, `ops.cc`, `commands.cc` |
| UberTopo's kernel doesn't know coredcc | Holds | No include outside `dcc/` and `tests/dcc/`. A few neutral hooks were added for it: transaction ids, a bounds-changed counter |
| UberTopo's adapter is optional | Holds, but isn't tested there | `UBERTOPO_COREDCC` is off by default, and neither `ci.yml` nor the presets mention it |
| forgedcc reads geometry through coredcc's capability | **Doesn't hold** | `render/extract/complex_source.cc` uses `ComplexBlock<double>` and `FaceTess` directly |
| forgedcc's parts can be used separately | Partly | The renderer links only `coredcc_base`. The network compiler is compiled into `forgedcc_extract`, which links UberTopo |
| The build follows the layers | **Doesn't hold** | forgedcc adds UberTopo, which adds litestl and then coredcc |

### What each environment needs

| Environment | Needs | Must work without | State |
|---|---|---|---|
| forgedcc, and headless agent runs | everything | — | works |
| Simulation or batch generation | kernel, evaluator, generators; perhaps the renderer, for camera images | document, undo, UI, main thread, Node | the kernel links alone; there is no evaluator yet |
| Game or packaged Unreal build | kernel, evaluator, generators | document, coredcc's editor parts | never tried |
| Unreal Editor | coredcc, portable kits, UberTopo | forgedcc, its renderer | coredcc passed a spike; UberTopo was never tried |
| Browser | coredcc | UberTopo (DEC-005 rules WASM out) | coredcc works |

The second and third rows are the reason to keep UberTopo independent.

## 3. UberTopo and the procedural systems

### What the documents say
- **The strategy, §4,** until coredcc `75e8436`: procedural authoring is owned by "UberTopo, on coredcc's graph".
- **coredcc's architecture plan, §7:** `GraphDef` is serialized early "because ubertopo's procedural graphs need
  it".
- **UberTopo's DEC-025 and OI-PC-5** (2026-12-05): where the evaluator lives is deferred, with litestl and
  UberTopo as the candidates. Until then its code should "depend only on litestl and `ident/`".
- UberTopo's documents don't record that it was meant to be independent of coredcc. That intent shows only in
  the structure of the code, so the next agent to plan procedural work has nothing to tell it.

### Why coredcc's portability doesn't settle it
coredcc already embeds in Node, WASM and the Unreal Editor, so it is fair to ask why generators shouldn't simply
depend on it. coredcc's portability does not help, because the problems come from how generators run:
- **Threads.** coredcc's API is single-threaded, and graph kernels run one at a time on the main thread
  (`docs/embedding.md`, "Threading"). DEC-025 needs evaluation whose result doesn't depend on the thread count,
  and the design wants all cores for batches.
- **Scale.** By default coredcc loads at most 1,048,576 blocks and 2 GiB, and it writes a save as one buffer. The target
  worlds have 10⁶ to 10⁸ trees.
- **Lifetime.** A Monte Carlo batch generates and discards hundreds of worlds. It has no use for a document.
- **Churn.** forgedcc's task list records 12 pin changes from 2026-12-02 to 2026-12-16. Everything that depends
  on coredcc takes part in that.

### What needs coredcc

| Service | Running | Authoring | Supplied by |
|---|---|---|---|
| Geometry, Booleans, curves, attributes, spatial queries | yes | yes | UberTopo |
| Identity, keyed random numbers, hashing, deterministic math, tasks | yes | yes | litestl, UberTopo `ident/` |
| Graph evaluation, caching, sampling | yes | yes | UberTopo, to build |
| Parameter values | yes, as plain data | yes, with names, units, ranges and UI | split |
| User overrides | yes, as an input | yes: edited, stored, undone | split |
| Node editing, groups, saving the graph | no | yes | coredcc `graph/` |
| Undo, commands, picking, tools, overlays | no | yes | coredcc |

### Where the evaluator lives
The owner chose UberTopo on 2026-12-16. The comparison behind the recommendation:

| | coredcc `graph/` | litestl | UberTopo |
|---|---|---|---|
| Fits DEC-025 | Poorly. No ranged dependencies, no content-addressed cache, no feedback state, no threads | Yes | Yes |
| Usable in a simulation | Only with `Runtime`, the library and the command layer | Yes | Yes |
| Needs `ident/` | It would have to move down | It would have to move down | Already there |
| Cost of changing it | Disturbs an evaluator that drivers rely on | Every change is a litestl pin change for four repositories | Local |
| Other users today | Scene drivers | None | — |

**UberTopo, in its own directory and target** (`source/ubertopo/proc/`, say), depending on litestl
and `ident/` only. That is the rule OI-PC-5 already sets, so a later move to litestl stays cheap if a second
user appears.

This isn't a second evaluator for the same job. coredcc's evaluates small graphs that drive a scene each frame.
UberTopo's builds worlds. They should share the graph that people edit, not the engine.

### How a coredcc graph reaches UberTopo's evaluator
coredcc has had *compiled* graph kinds since step A6. A host registers a kind, and coredcc edits, saves and undoes
graphs of it and never evaluates them. forgedcc's `render.shader` is one.

```
 author side (links coredcc)              run side (litestl and UberTopo only)

 GraphDefs of kind `ubertopo.proc`
        | read one definition at a time
        v
 bridge (one, for all node types)  --->   graph IR  --->  evaluator  --->  world
        ^                                    ^
        | node types made from               | or read from text, with no
        | the run side's op table            | coredcc in the process
```

**The bridge translates each definition by itself,** reading it through `GraphDef::topology()`. That gives one
definition's nodes, sockets and working links as arrays, without expanding groups. It is cached, and rebuilt when the
structure changes but not when a parameter does. `groupTarget(node)` gives a group's definition. The bridge doesn't
use `flattenGraph`, which forgedcc's shader compiler does:
- `flattenGraph` expands every group, but UberTopo's IR has groups, shares them between instances and builds
  element IDs from the instance path.
- It reports `graph.foreach` as an error.
- It fails as a whole past a limit on group instances (262,144 by default).

What this gives:
- **One bridge, not one adapter per generator.** Each op describes itself once, in a plain table on the run side:
  inputs, outputs, parameters, ranges, units, version. The bridge registers the coredcc node types from it.
- A simulation can load **the IR** from text, without reading any coredcc file. The design already asks for a text form.
- **Wired IDs come free on sockets.** A payload socket has no literal in coredcc, so a `Ref` socket can't be given
  one, which is the hard error DEC-025 wants. A parameter could still hold an ID as a string, so the op table
  should refuse `Ref` parameters.

What it costs, or has to design:
- **Feedback edges.** `GraphDef::link` refuses to make a cycle. So the design has to express a feedback edge as a pair of nodes, one
  that reads the state and one that writes it. A link from the first to the second joins them: it runs with the
  data, so it is no cycle, and it survives copy and paste, where a node ID kept in a parameter would not.
- **Invalid graphs.** coredcc leaves some checks to the evaluator, which never runs on a compiled kind. So the bridge
  must reject:
  - cycles, and a definition that contains itself, which `insertLink` and a file can both bring in;
  - nodes of another kind, and nodes whose type isn't registered;
  - links to sockets inside a group (`@<node>.<socket>`, `graph/interior.h`), which a program or a file can make.
- **Broken links** stay in a definition and are ignored. `topology()` leaves them out and `diagnostics()` lists them,
  so the bridge can report them.
- **Script nodes.** A coredcc node type has fixed sockets and can't be removed, so a script can't be a node type
  of its own. A script can be a definition instead: the group interface is its signature, and its body is one node
  that holds the text. That fits the design, where a script and a group are interchangeable.
- **Input from the document,** such as a curve someone drew or a complex. A pointer parameter gives only a block id,
  and the run side has no library. So the bridge passes a snapshot of the block with its content hash, as a named
  input of the run. A graph that uses such inputs needs them as files beside its IR text when it runs elsewhere.
- **Iteration over elements.** `graph.foreach` doesn't belong to compiled kinds. UberTopo's ops work on whole
  collections, and where that isn't enough it needs its own node.
- **Conversions between socket types** at group borders are the IR's to define. Only the run side should convert
  numbers, so that the author's build can't change a result.
- **Pinned group versions.** A coredcc group instance always follows the latest definition. Pinning is additive work
  in coredcc.
- **Two descriptions of a parameter exist:** the op table's and coredcc's `PropertyDef`. The bridge is the only
  place that maps one to the other.

### Where generated worlds live
- **The document holds what a person made:** the graph, its parameters and the overrides.
- The evaluator can compute **the output** again from those, so the output stays in the evaluator's store. The document shows it through one block, or one
  per tile, marked Transient. No tree or road segment is ever a block.
- **Turning output into an editable complex** is a separate command that a user runs on purpose.

### Rules for UberTopo
1. Nothing outside `dcc/` includes or links coredcc. A test scans for it, as forgedcc's `renderkit_scan` does for
   its kit.
2. Each procedural system is a run part and, if it needs one, an author part. The run part comes first and has
   tests that don't build coredcc.
3. A modeling operator (extrude, make a box, cut an opening) is a plain function over `Editor<C>`. Its coredcc
   command only checks the inputs and calls it. This matters now, because neither repository has operators yet:
   `dcc/` has commands to set a property, drag one and make an object, and no more.
4. Generators name materials by meaning ("brick", "asphalt"). They never refer to `render.Material`.
   - The simulation research wants one material library with acoustic, thermal and RF data as well, so the
     render material is only one view of it.
   - The kit `render` lives in forgedcc. If an UberTopo kit used it, the two repositories would depend on each
     other.

### One repository or two
UberTopo stays one repository for now. The owner will look at it again after a few procedural generators are built.
A target and a scan enforce the boundary as well as a repository does, and a sixth repository would add another pin
to move. Reasons to split the author side out, for that review or sooner:
- UberTopo's kernel gets a user who can't take the rest of the repository.
- Pins that move only for `dcc/` start to delay kernel work. So far 17 of UberTopo's 293 commits since 2026-11-29
  touch `dcc/`.
- A procedural system brings a third-party library that DEC-002 and DEC-004 rule out for the kernel.

## 4. The other boundaries

### forgedcc's build gets everything through UberTopo
- The root adds `extern/UberTopo`, which adds litestl and then coredcc. Without UberTopo, nothing configures, not
  even the render kit or the GPU layer, which don't use it.
- forgedcc also copies UberTopo's compile options onto its own targets after the fact.
- **Fix:** forgedcc's root sets the shared options, then adds litestl, coredcc and UberTopo, in that order.
  - litestl is ready: both projects skip adding it when the target `util` exists. forgedcc can add it from
    UberTopo's submodule, so there is still one copy.
  - UberTopo has no such guard for coredcc. It needs one, such as `if(NOT TARGET coredcc_command)`.
  - The floating-point options must be set before the three are added. Today litestl and coredcc inherit them from
    UberTopo's directory, and would silently lose them. `tools/fp-report.mjs` must pass before and after.
  - forgedcc must also set what UberTopo sets for coredcc now: `COREDCC_LITESTL_SYSTEM` and
    `COREDCC_BUILD_TESTS`.

### UberTopo's adapter is tested only by forgedcc
- A coredcc change that breaks `dcc/` is found in forgedcc's CI, one repository too late.
- **Fix:** add one CI job to UberTopo that builds with `UBERTOPO_COREDCC=ON`.

### forgedcc triangulates UberTopo's geometry
- coredcc's `RenderGeometry` capability has been ready since 2026-12-03. UberTopo doesn't implement it yet (its
  step B3), and forgedcc doesn't read it.
- An imported mesh, or a generated world, can't be rendered without new code in forgedcc.
- **Fix:** B3 in UberTopo, then delete `complex_source.cc`. Until B3 lands, the extractor can already read the
  capability for every other block type.
- Check first that the capability carries what `complex_source.cc` gives now: flat normals per face, and the count
  of faces it skipped.

### forgedcc's reusable parts are grouped with UberTopo
- A simulation that needs camera images wants the renderer, and perhaps the extractor and the network compiler.
- The renderer is already separate. The other two link UberTopo because of one file, `complex_source.cc`.
- **Fix:** a target of its own for the network compiler now. The extractor follows from deleting that file.

### `dcc/` is templates in headers
- The host compiles the adapter, and the kernel templates it uses, with the host's own flags. CMake carries the
  floating-point flags along through litestl's `attr`, but Unreal's build tool isn't CMake.
- It is written for any coordinate type and registered for `double` only. Booleans give a `Lattice` solid, so no
  script can run one today.
- **Fix:** when the next coordinate type is added, compile `dcc/` into a library with a small header: register the
  kit, get a complex from a block.

### coredcc
- **Leave coredcc's targets unchanged.** coredcc could be split in two places, but no user needs either split yet:
  - `graph/` without `command/`, which three files prevent.
  - `scene/`, 23k lines in one target, which holds picking, tangents and FBX transforms.
- If a simulation ever has to read coredcc files, `coredcc_api` is enough, without scene, tools or bindings.

### litestl
- **Leave its modules where they are.** Its random numbers, 128-bit hashes, task pool and deterministic math are
  what the evaluator needs.
- **A rule for additions:** code goes into litestl when two repositories use it, or when it is a container, a
  number type or a platform wrapper. One user is a reason to keep it local, because each change there moves pins
  in four repositories.
- **The constrained Delaunay triangulation stays in UberTopo** (`source/ubertopo/geom/cdt/`, about 890 lines). The
  owner asked whether it should move to litestl or to a repository of its own. Recommended: neither, for now.
  - litestl already has what is general in it, the exact predicates (`math/predicates`).
  - UberTopo is its only user. It depends on UberTopo's coordinate types, polygon view and projected predicates
    (`geom/coord.h` and `geom/predicates.h`, about 1,000 lines).
  - It decides the exact triangles of every face, which is part of UberTopo's determinism contract.
  - If a second user appears, move `triangulation.h` and `constrain.h` (about 610 lines, on plain 2D points) to
    litestl behind a small traits parameter. `cdt.h`, which handles loops, holes and winding, stays.
  - sculptcore is the likeliest second user. Its own `mesh/utils/delaunay.h` is unconstrained and tied to its mesh.
- Rename `sculptcore::io` the next time sculptcore takes a new litestl.

### The kit `render`
- It is portable, and a test proves it. Only its location is wrong: an Unreal plugin would have to check out
  forgedcc to get it.
- Move it to coredcc's repository, as an optional target, when the first user outside forgedcc appears.

## 5. Recommendations, in order

| # | What | Where | When |
|---|---|---|---|
| 1 | Record the decisions of §6, and close OI-PC-5 | UberTopo | now |
| 2 | Write UberTopo's independence into its `CLAUDE.md`, with the rules in §3 | UberTopo | now |
| 3 | The include scan, and a CI job that builds `dcc/` | UberTopo | now; small |
| 4 | Operators as plain functions, with thin commands | UberTopo | with the first operator (Track B, step 4) |
| 5 | The guard for coredcc in UberTopo, then forgedcc's root adds the three projects itself | UberTopo, forgedcc | next pin change |
| 6 | The network compiler in its own target | forgedcc | with 5 |
| 7 | B3, then delete `complex_source.cc` | UberTopo, forgedcc | before imported meshes or generated worlds |
| 8 | A spike for the bridge: a few ops, a group used twice, a script, a feedback pair and a curve from the document, from `GraphDef` to IR text to a result. Then the same text run by a program without coredcc, with an equal result | UberTopo | first step of the evaluator's plan |
| 9 | An Unreal spike that links UberTopo, in the Editor and in a packaged build | UberTopo | before the first generator is meant for a game |

Step 8 tests the main recommendation while it is cheap to change. The plan should try to break it with a real
generator graph, such as a road network, and not only a toy.

## 6. The owner's decisions (2026-12-16)

1. **Running a generator has to work without coredcc:** yes. Everything in §3 follows from it.
2. **The evaluator lives in UberTopo:** yes ("Having the evaluator in Ubertopo is a good idea"). Its own target,
   depending on litestl and `ident/` only, is this report's reading. It answers OI-PC-5.
3. Yes: people edit only coredcc's **`GraphDef`** graphs. This report recommended it as a compiled kind.
4. **UberTopo stays one repository** for now: "we'll reevaluate that after a few procedural generators are
   implemented".

## 7. For the evaluator's plan
- The design says two group instances with equal inputs share a cache entry (§3.4), and also that every element's
  ID contains its instance path. Both can't be true of the same output. IDs could be relative inside a group and
  completed at its border.
- **The op-site ID** can be the path of group `NodeId`s from the root, then the node's own `NodeId`.
  - These stay the same through undo, save, load and duplicating a definition. Pasted nodes get new ones.
  - A `NodeId` is unique only within its definition, so the path is needed.
  - The definition's `BlockId` must stay out of it: it changes when the definition is duplicated or appended to
    another file.
  - The ids are random, so two people who build the same graph by hand get different element IDs.
- **The IR text** must be in a fixed order. `GraphDef::forEachLink` has none, and `linkAt` goes by link id.
- **Dragging a parameter** shouldn't translate the whole graph again on each tick. Parameters should be inputs of a
  run, not part of the IR. `structureVersion` doesn't move with a parameter, and `contentVersion` does, so the bridge
  can tell the two kinds of edit apart.

### For forge-planner
Reviewed by forge-planner on 2026-12-16, at coredcc `363a85a`, by reading the code. Nothing here asks for a change to
coredcc's code.
1. **The strategy needed a correction,** since the owner decided where the evaluator lives. §4's table had procedural
   authoring as "UberTopo, on coredcc's graph", and §7 step 5 said it "builds on coredcc's graph".
   - Done in coredcc `75e8436`, after the owner confirmed it there: §4, §7 step 5, and decision 10 in §16.
2. The second question asked whether coredcc can support **the bridge in §3** without changes to `graph/`.
   - Yes, as far as reading shows: groups in a compiled kind, a script as a definition, a feedback pair, and stable
     node IDs. Its additions are in §3 and above.
   - Not checked: that `topology()` works for a compiled kind. The spike should.
3. I asked forge-planner whether §2 or §4 gets anything wrong about coredcc.
   - No. It agrees with leaving coredcc as it is, and with when to move the kit `render`.
   - For the build change in §4: coredcc master now needs litestl `1bc7694` or later, past the pin in this report.

### For ubertopo
1. **Record the owner's decisions** of §6 in `docs/decisions.md`, as a new entry beside DEC-025, and close OI-PC-5 in
   `docs/design/procedural-core.md` (§2.1 and §6).
2. **Review §3's rules for UberTopo.** Decision 1 settles the first two. The others are recommendations. Those that
   hold belong in UberTopo's `CLAUDE.md`, which doesn't mention coredcc today.
3. **Recommended, and yours to schedule:**
   - a scan that nothing outside `dcc/` includes coredcc, and a CI job with `UBERTOPO_COREDCC=ON`;
   - a guard in the root `CMakeLists.txt`, so that a parent project can supply coredcc as it can litestl;
   - the bridge spike (§5, step 8) as the first step of the evaluator's plan. §3 and §7 list what it has to cover.
4. Question 4 asks ubertopo to report any mistake that this report makes about UberTopo.

## 8. What wasn't checked
- Nothing was built. That the renderer links without UberTopo, and that forgedcc's root can add the three projects
  itself, are read from the CMake files.
- The bridge is a design on paper. Two sessions read coredcc's code for it, and nobody has tried it.
- UberTopo in Unreal is untested. coredcc's spike covered the Editor only, not a packaged build.
- The scale figures come from UberTopo's research documents, not from measurements.

## 9. Pressure test record
One test, 2026-12-16, by a fresh agent that had the draft and the code, and not the reasoning. It built nothing.

**Survived**
- The kernel's independence, the untested adapter, the counts, and coredcc's limits and threading.
- Splitting each procedural system into a run part and an author part.
- `GraphDef` as a compiled kind: literals refused on payload sockets, cycles refused by `link`.
- A separate target for the network compiler, which includes no UberTopo header.

**Broke, and what changed**
- **`flattenGraph` as the bridge's input.** The draft used it. Its structure key leaves out ids and paths, which
  element identity needs, and it can't express `graph.foreach`. The bridge now reads definitions directly.
- **"Already tested by shading networks".** They use no feedback, no element identity and no input from other blocks.
  §1 now claims less, and the spike covers those cases.
- The draft did not cover **scripts or input from the document**. §3 now covers both.
- **The build order.** The draft moved the floating-point flags without saying that they must come first.
- **forge-planner's review** led to two changes in §3. The bridge reads `topology()` (not `forEachNode` and
  `forEachLink`), and it validates graphs itself.
