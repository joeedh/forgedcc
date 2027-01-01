# 4. Deformation

This part describes how a pose moves a mesh: which record binds a mesh to a character, what UberTopo computes
and from which inputs, how a renderer gets the result on the CPU or computes it on the GPU, and what each of
the three repositories needs.

Part of [the animation and rigging design](README.md). Nothing here is built.

## The rules
- **Deformation never writes the geometry's block.** The block holds the rest shape. A deformed shape is
  derived from it, as an evaluated value is derived from a stored one ([part 1](01-driven-values.md)).
  - A complex allows no other approach. `Editor::set_positions` sorts rows, classifies faces again and checks
    for crossings. It took 3.4 to 3.9 s for about 100,000 triangles (UberTopo's
    `2026-12-28-faster-set-positions.md`). It also refuses a face that bends.
- **A deformed mesh has the triangles of the rest shape.** Deformation moves vertices and changes no
  connectivity, so the tessellation is made once.
- **A deformed shape belongs to an object, not to a block.** Two characters may share one mesh and differ in
  pose.
- **A pose reaches UberTopo as plain data** (decision 14, strategy §6). UberTopo's deformation code links
  neither coredcc nor a skeleton.

## Who has what

| Piece | Where | Why there |
|---|---|---|
| Which character a mesh follows, which joints it uses, the bind matrices, the method | coredcc, an attachment | the binding is part of the skeletal system, and an Unreal host reads the same record |
| Joint transforms for a frame | coredcc, a rig instance's results | [part 3](03-rigs.md) |
| Weights and shapes for each vertex | the geometry's block: columns of a complex, arrays of a plain mesh | they are data of each element, and they follow the vertices through edits |
| The arithmetic: skinning, shapes, smoothing, normals | UberTopo, over plain arrays | decision 14 |
| Deforming on the GPU | forgedcc's renderer | Dawn is allowed in forgedcc only |

## The binding
The binding is `coredcc.SkinBinding`, an attachment on the mesh's object.

| Field | What it is |
|---|---|
| `character` | the object whose pose deforms this mesh |
| `joints` | the names of the joints this mesh uses. A vertex's weights refer to places in this list |
| `inverseBind` | for each of those joints, a 3×4 matrix of doubles. It goes from the mesh's space to the joint's space, as the two were when the mesh was bound |
| `method` | LINEAR, DUAL_QUATERNION, or a mix by a column of the mesh |
| `shapes` | the names of the mesh's shapes in use, each with a stored weight |
| `smooth` | the number of rounds and the strength of a smoothing after skinning; 0 rounds by default |

- **Joints are named,** so a binding survives a skeleton that gains joints or changes their order. Former names
  count ([part 3](03-rigs.md)).
- **A shape's weight is an `Animatable` member.** A curve can drive it, and so can a rig's named number.
- **A bound mesh is drawn in its character's space.** The mesh object's own transform is not applied again, as
  in glTF. The matrix between the two spaces at binding time is folded into `inverseBind`.
- **The order of deformers is fixed at first:** shapes, then skinning, then smoothing. The record is a list of
  deformers, each with a type and parameters, so that a lattice or a wrap can be added later. A kit could add
  one too.

## What crosses to UberTopo

```cpp
/** What deforms one mesh for one character at one time. Plain arrays. */
struct DeformInput {
  std::span<const float> palette;       // 12 floats for each joint of the binding
  std::span<const float> shapeWeights;  // one for each shape of the binding
  uint64_t version;                     // moves when either does
};
```

- **A palette entry is the joint's transform multiplied by the joint's inverse bind matrix.** The product
  takes a rest position straight to the character's space.
  - coredcc's rig module computes the palette in doubles and rounds it to floats.
  - glTF calls the same product a joint matrix, and a GPU skinning shader takes it as its input.
- A kernel needs the `DeformInput` and the mesh's own arrays, and nothing else.

## The kernels
The kernels are in UberTopo. They work on arrays and have no complex in their signatures. A complex's adaptor
and a plain mesh both call them.

- **Shapes:** each vertex that a shape moves gets `p + Σ weight·delta`. A shape may have stages between zero
  and full weight.
  - A corrective shape is an ordinary shape whose weight a rig computes, for instance with `rig.rbf`.
- **Linear skinning:** `Σ w·(M·p)` over a vertex's influences.
- **Dual-quaternion skinning:** the same influences are mixed as rigid motions. This method keeps the volume
  of a twisting limb.
  - A column can mix the two methods for each vertex.
  - litestl has quaternions with `slerp` and no dual quaternions. Dual quaternions are a small addition to
    litestl or to UberTopo.
- **Smoothing after skinning** (delta mush): the kernel relaxes the skinned shape, and then adds back the
  detail that the rest shape has compared with the relaxed rest shape. The kernel needs each vertex's
  neighbours, which UberTopo has.
- **Normals:** a normal is transformed by its vertex's mixed matrix. For meshes that shapes change strongly,
  the kernel can compute the normals again from the moved triangles.

The kernels are written as follows:
- **No vertex depends on another vertex** (smoothing aside), so the kernels run with `parallel_for_chunks`,
  which is deterministic.
- **The kernels use SIMD, four floats at a time.** litestl has no SIMD helpers yet. Its only intrinsics are in
  one solver file, in SSE2.
- **The kernels follow UberTopo's floating-point rules** (`/fp:precise`, no fast-math). So a deformed shape is
  the same for any number of threads.
- **Target:** a million vertices with four influences in 4 ms on four threads
  ([part 5](05-evaluation-and-speed.md)).

## Weights and shapes on a mesh

### Influences
- **Each vertex has two columns:** `skin.joints`, K integers of 16 bits, and `skin.weights`, K floats.
  - K is 4, 8 or 16, and a mesh has one K.
  - The influences of a vertex are sorted by falling weight and padded with zeros. The weights sum to 1.
- **The column types exist in principle.** litestl's columns take any trivially copyable type without
  padding, such as `std::array<float, 8>`.
- **UberTopo has to add three things:**
  - The array types aren't among the registered column types, so a stream of them can't be read yet.
  - A script's `addColumn` takes nine scalar and vector types, and none of them is an array.
  - **The pair of columns needs its own mixing rule.** Today a new vertex gets its floats interpolated and its
    integers copied from the first source. That is wrong for influences: two source vertices with different
    joints would mix weights that belong to different joints. The rule for the pair is to join the joints,
    add the weights, keep the K largest, and normalize.
- No column holds a list of varying length for each vertex, so K is fixed.

### Shapes
- A shape is a delta for each vertex it moves. Most shapes move few vertices.
- **The design asks two things of shape storage.** A shape follows its vertices through edits as an attribute
  does. A shape that moves 500 of 200,000 vertices doesn't take the memory of 200,000 deltas.
- UberTopo chooses how to store shapes: a sparse column, or pages that are shared while they are empty.

### Making and editing weights
These commands act on the geometry, so they are UberTopo's, under names like `ubertopo.skin.*`:
- `bind` (first weights from the nearest joints, then smoothed), `normalize`, `prune` (to K), `mirror`,
  `transfer` (from another mesh), `smooth`.
- Painting weights is a stroke brush. coredcc has `StrokeBrush` and `core.stroke.apply`.
- `ubertopo.shape.add`, `remove`, `fromCurrent` (the difference between the shape as edited and the rest).
- **`applyDeformation`** turns the current deformed shape into a new rest shape. This command is the only
  place where a deformed shape goes through the editor, and the editor may refuse faces that bend.

## How a reader gets a deformed shape
Both ways start from the block's `RenderGeometry` at rest. A renderer reads it once and keeps it, as for any
mesh.

### On the CPU
coredcc's `scene/` gets a new capability, which a geometry's block type implements:

```cpp
struct Deformable : IfaceRef {
  /** How it can be deformed: influences for a vertex, its shapes. Versioned. */
  DeformLayout layout() const;
  /** Positions and normals for the vertices of its RenderGeometry, in that order. */
  Status deform(const DeformInput &in, DeformOutput &out) const;
};
```

- **The results are in the order of the render vertices,** so a renderer writes them where the rest positions
  were.
  - A complex's render geometry has separate vertices for each face. The complex's adaptor deforms each
    vertex of the complex once and copies the result to that vertex's render vertices.
- **coredcc's rig module keeps the results** for each bound object, keyed by the versions of the pose and of
  the geometry, within a memory budget. A renderer, a pick and a cut share them.
- The GPU result is tested against the CPU result. The CPU result is exact, and a host with no GPU can use
  it.

### On the GPU
A renderer can deform by itself when it has the rest mesh, the influences, the shapes and each frame's
palette.
- **Influences need nothing new.** `RenderGeometry` gives named attributes of up to four floats, and its guide
  uses `weights` as its example. A mesh gives `skin.joints0` and `skin.weights0`, and also `skin.joints1` and
  `skin.weights1` when K is 8. A float holds a joint's number exactly.
- **Shapes need one new, optional slot:** the list of shapes, each as render vertices and deltas.
- **The palette** comes from the rig module, for each bound object and frame, with its version.

### Why the block's render geometry is not reported as changed
Deformation could be modelled as a change of the block's render geometry on each frame. This design doesn't do
that, for three reasons:
- `RenderGeometry` answers for a block, and a deformed shape belongs to an object.
- A complex's `fill` writes everything, on one thread, and has no list of changes. It took 52 ms for 200,000
  triangles. A character would pay that cost on each frame.
- The capability's list of changes has no entry for positions alone. Its `vertices` entry means positions and
  every attribute.

## forgedcc's renderer
Today the renderer has positions, normals, face numbers and up to four UV sets as separate streams, and meshes
are ranges in shared pages. The vertex shader applies an object's matrix and a copy's matrix. Compute shaders
are used for the environment only. No part of the renderer has a time.

- **A `skin` pass runs at the start of a frame,** as a compute shader. For each deformed object, it writes
  positions and normals into that object's own range of the pages.
- **Every later pass draws that range as it draws any mesh.** The prepass, the main pass, the sun's four maps,
  the cubes of point lights and the line passes need no change, and no material program gets a second version.
- **Skinning in the vertex shader was turned down.** A frame draws a mesh many times, once in each of those
  passes, and each pass would skin the mesh again.
- **Memory:** a deformed object takes 24 bytes for each vertex. All characters that use a mesh share its rest
  copy.
- **Bounds need no read-back.** Each joint keeps the box of the rest positions it moves, in the joint's own
  space. A frame's box is the union of those boxes after each is moved by its joint. The shadow fits and the
  object's bounds in coredcc use that box.
- **Some readers need positions on the CPU:** the cut view, bounced light's ray trees and a pick's BVH.
  - A frame that uses one of those readers deforms the objects concerned on the CPU and uploads those
    positions. The picture and the CPU work then agree exactly.
  - A renderer setting says GPU, CPU or automatic. Automatic means the GPU unless a reader on the CPU needs
    the object in this frame.
  - The cache can already upload a changed range of positions and normals. The extractor never names a range
    today, because `readMesh` makes new `GeometryBuffers` on each call.
- **The two ways may differ by rounding.** So the tests follow forgedcc's habit: the kernels are checked
  against the same math written again in plain C++, and pictures from the GPU are checked against pictures
  from the CPU within a tolerance.
- **This design doesn't say how cached light treats moving geometry.** Bounced light is gathered before the
  frame, and a plan for the renderer has to settle what happens when the geometry moves.

## Picking and bounds
- An object with a binding gets its bounds from the joints' boxes. Those bounds are conservative and cheap.
- A pick that reaches such an object deforms it on the CPU, once for a pose, and keeps the result.
- coredcc's BVH can be refitted when only positions changed (`bvh/any_source.h`, `refit`).

## Other kinds of geometry
- **A plain triangle mesh** (an imported character, for example) implements `Deformable` with the same
  kernels over its own arrays.
- **A generated object's joints are not skinning.** The parts of such an object move rigidly, by values that
  go into a run of the object's graph ([part 6](06-hosts-and-agents.md)).
- **`Lattice` complexes are not deformed.** `ubertopo.Complex` is registered for doubles only. Generators use
  `Lattice` to keep Booleans possible, and a bent face would end that.
