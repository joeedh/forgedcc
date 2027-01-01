# 4. Deformation

How a pose moves a mesh: what binds a mesh to a character, what UberTopo computes and from what, how a
renderer gets the result on the CPU or makes it on the GPU, and what the three repositories each need.

Part of [the animation and rigging design](README.md). Nothing here is built.

## The rules
- **Deformation never writes the geometry's block.** The block holds the rest shape. A deformed shape is
  derived, as an evaluated value is derived from a stored one ([part 1](01-driven-values.md)).
  - For a complex there is no other way. `Editor::set_positions` sorts rows, classifies faces again and checks
    for crossings, and took 3.4 to 3.9 s for about 100,000 triangles (UberTopo's
    `2026-12-28-faster-set-positions.md`). It also refuses a face that bends.
- **The triangles are those of the rest shape.** Deformation moves vertices and changes no connectivity, so
  the tessellation is made once.
- **A deformed shape belongs to an object, not to a block.** Two characters may share one mesh and differ in
  pose.
- **A pose reaches UberTopo as plain data** (decision 14, strategy §6). UberTopo's deformation code links
  neither coredcc nor a skeleton.

## Who has what

| Piece | Where | Why there |
|---|---|---|
| Which character a mesh follows, which joints, the bind matrices, the method | coredcc, an attachment | it is part of the skeletal system, and an Unreal host reads the same record |
| Joint transforms for a frame | coredcc, a rig instance's results | [part 3](03-rigs.md) |
| Weights and shapes for each vertex | the geometry's block: columns of a complex, arrays of a plain mesh | they are data of each element, and follow the vertices through edits |
| The arithmetic: skinning, shapes, smoothing, normals | UberTopo, over plain arrays | decision 14 |
| Deforming on the GPU | forgedcc's renderer | Dawn is allowed there only |

## The binding
`coredcc.SkinBinding`, an attachment on the mesh's object.

| Field | What it is |
|---|---|
| `character` | the object whose pose deforms this mesh |
| `joints` | the names of the joints this mesh uses. A vertex's weights refer to places in this list |
| `inverseBind` | for each of them, a 3×4 matrix of doubles, from the mesh's space to the joint's, as they were when the mesh was bound |
| `method` | LINEAR, DUAL_QUATERNION, or a mix by a column of the mesh |
| `shapes` | the names of the mesh's shapes in use, with a stored weight each |
| `smooth` | rounds and strength of a smoothing after skinning; 0 rounds by default |

- **Joints are named,** so a binding survives a skeleton that gains joints or changes their order. Former names
  count ([part 3](03-rigs.md)).
- **A shape's weight is an `Animatable` member.** A curve can drive it, and so can a rig's named number.
- **A bound mesh is drawn in its character's space.** Its own transform is not applied again, as in glTF. The
  matrix between the two spaces at binding time is folded into `inverseBind`.
- **The order is fixed at first:** shapes, then skinning, then smoothing. The record is a list of deformers
  with a type and parameters each, so that a lattice or a wrap can be added later, by a kit too.

## What crosses to UberTopo

```cpp
/** What deforms one mesh for one character at one time. Plain arrays. */
struct DeformInput {
  std::span<const float> palette;       // 12 floats for each joint of the binding
  std::span<const float> shapeWeights;  // one for each shape of the binding
  uint64_t version;                     // moves when either does
};
```

- **A palette entry is the joint's transform times its inverse bind matrix.** It takes a rest position
  straight to the character's space.
  - coredcc's rig module makes it, in doubles, and rounds it to floats.
  - It is what glTF calls a joint matrix, and what a GPU skinning shader takes.
- Together with the mesh's own arrays, that is everything a kernel needs.

## The kernels
In UberTopo, over arrays, with no complex in their signatures. A complex's adaptor and a plain mesh both
call them.

- **Shapes:** `p + Σ weight·delta`, over the vertices that a shape moves. A shape may have stages between
  nothing and full.
  - A corrective shape is a shape whose weight a rig computes, for instance with `rig.rbf`.
- **Linear skinning:** `Σ w·(M·p)` over a vertex's influences.
- **Dual-quaternion skinning:** the same influences, mixed as rigid motions, which keeps the volume of a
  twisting limb.
  - A column can mix the two methods for each vertex.
  - litestl has quaternions with `slerp` and no dual quaternions. They are a small addition there or in
    UberTopo.
- **Smoothing after skinning** (delta mush): the skinned shape is relaxed, and the detail that the rest shape
  had over its own relaxed form is put back. It needs the mesh's neighbours, which UberTopo has.
- **Normals:** a normal is moved by its vertex's mixed matrix. The other choice is to compute normals again
  from the moved triangles, for meshes that shapes change strongly.

How they are written:
- **One vertex depends on no other** (smoothing aside), so they run with `parallel_for_chunks`, which is
  deterministic.
- **Four floats at a time with SIMD.** litestl has no SIMD helpers yet. The only intrinsics are in one solver
  file, in SSE2.
- **UberTopo's floating-point rules hold** (`/fp:precise`, no fast-math). A deformed shape is the same for any
  number of threads.
- **Target:** a million vertices with four influences in 4 ms on four threads
  ([part 5](05-evaluation-and-speed.md)).

## Weights and shapes on a mesh

### Influences
- **Two columns for each vertex:** `skin.joints`, K integers of 16 bits, and `skin.weights`, K floats.
  - K is 4, 8 or 16, one value for a mesh.
  - They are sorted by falling weight and padded with zeros, and the weights sum to 1.
- **The column types exist in principle.** litestl's columns take any trivially copyable type without
  padding, such as `std::array<float, 8>`.
- **What UberTopo has to add:**
  - The array types aren't among the registered ones, so a stream of them can't be read yet.
  - A script's `addColumn` takes nine scalar and vector types, and none of these.
  - **A rule for mixing the pair.** Today a new vertex gets its floats interpolated and its integers copied
    from the first source. For influences that is wrong: two vertices with different joints would mix weights
    that belong to different joints. The pair has to be mixed together: join the joints, add the weights, keep
    the K largest, and normalize.
- No column holds a list of varying length for each vertex, which is why K is fixed.

### Shapes
- A shape is a delta for each vertex it moves, and most shapes move few vertices.
- **What the design asks:** a shape follows its vertices through edits as an attribute does, and a shape that
  moves 500 vertices of 200,000 doesn't take the memory of 200,000.
- How UberTopo stores that is its own choice: a sparse column, or pages shared while they are empty.

### Making and editing weights
Commands on the geometry, so UberTopo's, under names like `ubertopo.skin.*`:
- `bind` (first weights from the nearest joints, then smoothed), `normalize`, `prune` (to K), `mirror`,
  `transfer` (from another mesh), `smooth`.
- Painting weights is a stroke brush. coredcc has `StrokeBrush` and `core.stroke.apply`.
- `ubertopo.shape.add`, `remove`, `fromCurrent` (the difference between the shape as edited and the rest).
- **`applyDeformation`** turns the current deformed shape into a new rest shape. It is the one place where a
  deformed shape goes through the editor, and it may be refused for faces that bend.

## How a reader gets a deformed shape
Both ways start from the block's `RenderGeometry` at rest. A renderer reads it once and keeps it, as for any
mesh.

### On the CPU
A new capability in coredcc's `scene/`, which a geometry's block type implements:

```cpp
struct Deformable : IfaceRef {
  /** How it can be deformed: influences for a vertex, its shapes. Versioned. */
  DeformLayout layout() const;
  /** Positions and normals for the vertices of its RenderGeometry, in that order. */
  Status deform(const DeformInput &in, DeformOutput &out) const;
};
```

- **The results are in the order of the render vertices,** so a renderer puts them where the rest positions
  were.
  - A complex's render geometry has vertices for each face of its own. Its adaptor deforms each vertex of the
    complex once and copies the result to that vertex's render vertices.
- **coredcc's rig module keeps the results** for each bound object, by the versions of the pose and of the
  geometry, within a budget of memory. A renderer, a pick and a cut share them.
- This way is the reference. It is exact, and it works in a host with no GPU.

### On the GPU
A renderer deforms by itself when it has the rest mesh, the influences, the shapes and each frame's palette.
- **Influences need nothing new.** `RenderGeometry` gives named attributes of up to four floats, and its guide
  uses `weights` as its example. A mesh gives `skin.joints0` and `skin.weights0`, and `…1` for K of 8. A float
  holds a joint's number exactly.
- **Shapes need one new slot,** optional: the list of shapes, each as render vertices and deltas.
- **The palette** comes from the rig module, for each bound object and frame, with its version.

### Why neither is "the block's render geometry changed"
- `RenderGeometry` answers for a block, and a deformed shape belongs to an object.
- A complex's `fill` writes everything, on one thread, and has no list of changes. It took 52 ms for 200,000
  triangles. A character would pay that each frame.
- The capability's list of changes has no run for positions alone: its `vertices` means positions and every
  attribute.

## forgedcc's renderer
What exists: positions, normals, face numbers and up to four UV sets as separate streams, with meshes as ranges
in shared pages. The vertex shader applies an object's matrix and a copy's. Compute shaders are used for the
environment only. Nothing has a time.

- **A `skin` pass at the start of a frame,** as a compute shader. For each deformed object it writes positions
  and normals into that object's own range of the pages.
- **Every later pass draws that range as it draws any mesh.** The prepass, the main pass, the sun's four maps,
  the cubes of point lights and the lines need no change, and no material program gets a second version.
- **Why not in the vertex shader:** a frame draws a mesh many times, once for each of those passes, and each
  would skin it again.
- **Memory:** 24 bytes for a vertex of each deformed object. The rest mesh is shared by all characters that
  use it.
- **Bounds without reading anything back:** each joint keeps the box of the rest positions it moves, in its
  own space. A frame's box is those boxes, moved by the joints and joined. The shadow fits and the object's
  bounds in coredcc use it.
- **Readers on the CPU:** the cut view, bounced light's ray trees and a pick's BVH need positions in memory.
  - A frame that uses one of them deforms the objects concerned on the CPU and uploads those positions.
    Picture and CPU work then agree exactly.
  - A renderer setting says GPU, CPU or automatic. Automatic means the GPU unless a reader on the CPU needs
    the object this frame.
  - The cache already uploads a changed range of positions and normals. The extractor never names a range
    today, since `readMesh` makes new `GeometryBuffers` each time.
- **What the two ways may differ by:** rounding. So the tests follow forgedcc's habit: the kernels against
  plain C++ written again, and pictures from the GPU against pictures from the CPU within a tolerance.
- **What moving geometry means for cached light** (bounced light gathered before the frame) is for the
  renderer's own plan.

## Picking and bounds
- An object with a binding gets its bounds from the joints' boxes, which is conservative and cheap.
- A pick that reaches such an object deforms it on the CPU, once for a pose, and keeps the result.
- coredcc's BVH can be refitted when only positions changed (`bvh/geometry_bvh.h`).

## Other kinds of geometry
- **A plain triangle mesh** (an imported character) implements `Deformable` with the same kernels over its
  own arrays.
- **A generated object's joints are not skinning.** Its parts move rigidly by values that go into a run of its
  graph ([part 6](06-hosts-and-agents.md)).
- **`Lattice` complexes are not deformed.** `ubertopo.Complex` is registered for doubles only, and generators
  use `Lattice` to keep Booleans possible, which a bent face would end.
