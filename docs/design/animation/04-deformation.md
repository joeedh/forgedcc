# 4. Deformation

This part describes how a pose moves a mesh: which record binds a mesh to a character, what UberTopo computes
and from which inputs, how a renderer gets the result on the CPU or computes it on the GPU, and what each of
the three repositories needs.

Part of [the animation and rigging design](README.md). Nothing here is built.

## The rules
- **Deformation never writes the geometry's block.** The block holds the rest shape. A deformed shape is
  derived from it, as an evaluated value is derived from a stored one ([part 1](01-driven-values.md)).
  - A complex allows no other approach. `Editor::set_positions` sorts rows, classifies faces again and checks
    for crossings, and moving every corner of about 100,000 triangles takes seconds. UberTopo's
    `2026-12-28-faster-set-positions.md` measured 3.4 to 3.9 s on a machine that other programs kept busy, and
    it names 1.5 to 2 s as what is left after its stages.
  - `set_positions` also refuses a face that stops being flat, unless the complex allows projectable faces
    (`topo/edit/editor.h`).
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
| `margin` | how far the joints' boxes are grown for the object's bounds ("forgedcc's renderer", below) |

- **Joints are named,** so a binding survives a skeleton that gains joints or changes their order. Former names
  count ([part 3](03-rigs.md)).
- **A shape's weight is an `Animatable` member.** A curve can drive it, and so can a rig's named number.
- **A bound mesh is drawn in its character's space.** The mesh object's own transform is not applied again, as
  in glTF. The matrix between the two spaces at binding time is folded into `inverseBind`.
- **The three steps run in a fixed order:** shapes, then skinning, then smoothing. The record has a field for
  each step and no list of deformers. A lattice or a wrap is not part of this design, and would need such a
  list.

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
- **Linear skinning:** the kernel mixes the palette entries of a vertex's influences into one matrix,
  `M = Σ w·Mᵢ`, and the position is `M·p`. The vertex's normal needs the mixed matrix too (below).
- **Dual-quaternion skinning:** the same influences are mixed as rigid motions. This method keeps the volume
  of a twisting limb.
  - A column can mix the two methods for each vertex.
  - litestl has quaternions with `slerp` and no dual quaternions. Dual quaternions are a small addition to
    litestl or to UberTopo.
  - **A rigid motion can't carry a joint's scale.** The first three versions of this design didn't say
    what then happens to a stretched limb. A binding that uses dual quaternions gets a second array in its
    `DeformInput`: each entry's scale and shear as a 3×3 matrix, which the rig module splits off. The
    kernel mixes those matrices linearly, applies the mix to the rest position, and then applies the mixed
    rigid motion.
  - Blender works this way, and it also corrects each translation for the scale at the vertex
    (`blenlib/intern/math_rotation_c.cc`). This design doesn't work that correction out.
  - Each influence's dual quaternion is negated when its rotation lies in the other hemisphere from the
    vertex's first influence, and the mixed one is normalized. Two influences with opposite signs would
    otherwise cancel.
- **Smoothing after skinning** (delta mush): the kernel relaxes the skinned shape, and then adds back the
  detail that the rest shape has compared with the relaxed rest shape. The kernel needs each vertex's
  neighbours, which UberTopo has.
- **Normals are computed for each render vertex,** and not for each vertex of the mesh.
  - Two render vertices that come from one vertex of the mesh can have different normals. A complex has one
    normal "for a whole face, or one per vertex on a face with a surface" (`dcc/complex_render.h`), and
    forgedcc's extractor averages normals for objects that ask for smooth shading.
  - The kernel takes rest normals in the order of the render vertices.
  - **A normal is transformed by the cofactor matrix of its vertex's mixed matrix, and then normalized.**
    With `a`, `b` and `c` as the columns of the mixed matrix's 3×3 part, the result is
    `n.x·(b×c) + n.y·(c×a) + n.z·(a×b)`.
    - The mixed matrix itself is right only for a rotation, and joints have scale. A joint stretched to 1.5
      times its length leaves a normal at 45° to the stretch 23° off.
    - The cofactor matrix is the inverse transpose times the determinant. It needs no division, and it
      exists for a joint that is scaled flat.
    - It costs three cross products for each render vertex. ozz-animation takes a second palette of inverse
      transposes instead (`geometry/runtime/skinning_job.h`), and a mix of inverse transposes is not the
      inverse transpose of the mix.
    - With dual quaternions, the normal goes through the cofactor matrix of the mixed scale and shear, and
      then through the mixed rotation.
    - A joint with a negative scale turns its triangles inside out, and the cofactor matrix turns the
      normals with them. Whether forgedcc's renderer draws such triangles right was not checked.
    - The first three versions of this design used the mixed matrix. A test of the CPU against the GPU
      would not have caught the error, because both would have made it.
  - For meshes that shapes change strongly, the kernel can compute the normals again from the moved
    triangles.

The kernels are written as follows:
- **No vertex depends on another vertex** (smoothing aside), so the kernels run with `parallel_for_chunks`,
  which is deterministic.
- **Deformation kernels process four floats at a time with SIMD instructions.** litestl has no SIMD helpers
  yet. Its only intrinsics are in the kernels of its supernodal solver, in SSE2 and AVX2, chosen at run time.
- **Deformation kernels follow UberTopo's floating-point rules** (`/fp:precise`, no fast-math). So a deformed
  shape is the same for any number of threads.
- **Target:** a million vertices with four influences in 4 ms on four threads
  ([part 5](05-evaluation-and-speed.md)).

## Weights and shapes on a mesh

### Influences
- **Each vertex has K influences, stored in groups of four.** A group is two columns: `skin.joints0`, four
  integers of 16 bits, and `skin.weights0`, four floats. A mesh with a K of 8 also has `skin.joints1` and
  `skin.weights1`, and a mesh with a K of 16 has four groups.
  - K is 4, 8 or 16, and a mesh has one K.
  - The influences of a vertex are sorted by falling weight and padded with zeros. The weights sum to 1.
- **The padding costs little memory, because of how litestl stores a column.** A column is stored in pages,
  and a page whose elements are all equal takes no memory for them: "Pages are Absent (all elements equal the
  store default), Constant (one stored value) or Dense" (litestl `attr/paged_store.h`). A page has 4,096
  elements in UberTopo's attribute design.
  - Sorting puts a vertex's zeros into its last groups. So a page of `skin.weights1` takes memory only when
    one of its vertices has more than four influences.
  - A mesh with a K of 16 whose face needs 16 influences and whose body needs 4 pays for 16 only in the
    pages that hold the face's vertices. How much that saves depends on how the vertices are ordered.
  - A part that follows one joint rigidly has the same joints and weights on every vertex. Its pages are
    Constant and take no memory either.
  - UberTopo's adaptor can use the same fact for speed: where a page's later groups are Absent, it calls the
    kernel for four influences.
  - Dense pages are shared between snapshots and copied when they are written. So the undo step of a weight
    edit keeps only the pages that the edit touched.
- **An earlier version of this design stored a vertex's K values in one array column.** A page of such a
  column is uniform only when whole vertices are equal, so the padding was stored. The owner pointed to the
  page states on 2026-12-31, and the groups of four follow from them.
- **The column types exist in principle.** litestl's columns take any trivially copyable type without
  padding, such as `std::array<float, 4>`.
- **UberTopo has to add three things:**
  - Two value types aren't among the registered column types: four floats, and four integers of 16 bits. A
    stream of them can't be read yet.
  - A script's `addColumn` takes nine scalar and vector types, and neither of the two is among them.
  - **The columns of the groups need their own mixing rule.** Today a new vertex gets its floats interpolated
    and its integers copied from the first source. That is wrong for influences: two source vertices with
    different joints would mix weights that belong to different joints. The rule is to join the joints of
    all groups, add the weights, keep the K largest, and normalize. litestl's columns have a hook for such a
    rule: a column may write its sibling slots itself in a Custom mix (`attr/column_base.h`).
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
  /** Positions and normals for the vertices of its RenderGeometry, in that order.
   *  `restNormals` may be empty: the block's own normals are then used. */
  Status deform(const DeformInput &in, std::span<const float> restNormals, DeformOutput &out) const;
};
```

- **The results are in the order of the render vertices,** so a renderer writes them where the rest positions
  were.
  - A complex's render geometry has separate vertices for each face. The complex's adaptor deforms each
    vertex of the complex once and copies the position to that vertex's render vertices.
  - A normal can't be copied that way, so each render vertex's normal is transformed for itself ("The
    kernels", above). A reader that made its own normals, as forgedcc's extractor does for smooth shading,
    passes them in.
- **coredcc's rig module keeps the deformed positions** for each bound object, keyed by the versions of the
  pose and of the geometry, within a memory budget. A renderer, a pick and a cut share them.
  - Normals also depend on the rest normals that a caller passed in. A caller that passes its own rest
    normals gives a version number with them, and the module keeps the normals under that number. So a pick
    and a renderer get the same answers whichever of them asks first.
- The GPU result is tested against the CPU result. The CPU result is exact, and a host with no GPU can use
  it.

### On the GPU
A renderer can deform by itself when it has the rest mesh, the influences, the shapes and each frame's
palette.
- **Influences need nothing new.** `RenderGeometry` gives named attributes of up to four floats, and its guide
  uses `weights` as its example. A mesh gives its groups under their own names: `skin.joints0` and
  `skin.weights0`, and further pairs when K is 8 or 16. A float holds a joint's number exactly.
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
are ranges in shared pages. Compute shaders are used for the environment only. No part of the renderer has a
time.

- **A `skin` pass runs at the start of a frame,** as a compute shader. For each deformed object, it writes
  positions and normals into that object's own range of the pages.
- **An object's own range holds every stream of the mesh.** A range is "the same elements in each of them,
  since a draw has one `baseVertex`" (`render/pages/mesh_pages.h`). The `skin` pass writes the positions and
  normals of the range. The face numbers and UV sets are copied into the range once, when the range is made.
- **Every later pass then draws that range as it draws any mesh.** The prepass, the main pass, the sun's four
  maps, the cubes of point lights and the line passes need no change, and no material program gets a second
  version.
- **One CPU step of the sun's maps does need a change.** The search that decides whether the map is split
  looks for the nearest surface in view, in groups of a mesh's CPU triangles
  (`render/lights/triangle_groups.h`). For a deformed object those triangles are the rest shape. The search
  would count a deformed object with its box, as it counts a clump of copies today
  (`docs/renderer/shadows.md`).
- **The page buffers need one more usage.** They are made for vertices and for copies (`Vertex | CopyDst`,
  `render/pages/mesh_pages.cc`). A compute pass can write a buffer only if the buffer also has storage usage.
  - **A very large object passes WebGPU's default limit for a storage binding,** which is 128 MiB. A shared
    page has at most 2^20 elements, which is 12 MiB of positions. A range of more than 131,072 elements has a
    page of its own, and such a page can reach 256 MiB (`render/pages/page_plan.h`). So a deformed object of
    more than 11 million vertices needs the limit raised. forgedcc's device raises two other limits today
    (`gpu/device.cc`).
  - **The pass can't read and write one buffer.** In one dispatch, WebGPU doesn't allow a buffer that is
    written as storage to be used in any other way. A mesh's rest copy and a character's range can lie in one
    page buffer. The pass then needs the rest streams in another buffer: a copy that is kept for the pass, or
    a rule that puts a deformed range in another page than its rest copy. A copy costs 24 bytes for each
    vertex of each bound mesh, once for all its characters.
  - **A binding starts at a multiple of 256 bytes** by default. The pass binds from such an offset and gets
    the number of the range's first element in a uniform.
- **Skinning in the vertex shader was turned down.** A frame draws a mesh many times, once in each of those
  passes, and each pass would skin the mesh again.
- **Memory:** a deformed object takes 24 bytes for each vertex for its positions and normals, 4 bytes for the
  face number and 8 bytes for each UV set. That is 36 bytes with one UV set. All characters that use a mesh
  share its rest copy.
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
- **What the renderer does with gathered light when geometry moves is open.** The renderer gathers bounced
  light before the frame, and deformation changes the geometry that the light was gathered from.

### Bounds without a read-back
- **The binding keeps a box for each joint.** The box encloses the rest positions that the joint moves, in
  the mesh's rest space. A frame's box is the union of those boxes after each is moved by its joint's palette
  matrix. The shadow fits use that box.
- **The box contains every vertex under linear skinning.** A linearly skinned vertex is a weighted mean of
  points that lie inside the moved boxes.
- **The box doesn't contain the results of the other kernels.** A vertex mixed by dual quaternions, moved by a
  shape or smoothed afterward can lie outside every moved box. An earlier version of this design called the
  box conservative for all of them, and the first pressure test showed otherwise.
- **The binding therefore stores a margin.** Each joint's box is grown by the margin in rest space, before
  the palette matrix moves the box. A joint's scale then scales the margin as well.
  - The shapes' share of the margin is an upper limit: the largest delta of each shape in use, times the
    largest weight that the shape may get, summed over the shapes. Shapes are added in rest space, before
    skinning.
  - This design has no limit for dual quaternions and smoothing. Their share is measured when the mesh is
    bound, over a set of test poses, and is an estimate.
- **A reader that needs exact bounds takes them from positions deformed on the CPU.** Picking does that
  (below).

## Picking and bounds
- **Today an object's box comes from its data block's `Spatial`,** and from the object's own `Spatial` only
  when the data block has none. The scene evaluator moves the box by the object's own world transform. It
  makes the box again when the block posts a change of topology or positions (`scene/evaluator.cc`). Two
  characters that share a mesh would get the same rest box, and no box would follow a pose.
- **`scene/` therefore needs three things for a bound object:**
  - The box comes from the rig module (the joints' boxes with the margin), and not from the data block.
  - The rig module tells the evaluator when the box moved.
  - The evaluator moves the box by the character's world transform, and not by the bound object's own,
    because a bound mesh is drawn in its character's space. The box then also moves when the character's
    object is moved by hand. Today only a child's box depends on another object in that way.
- **coredcc may have part of this already.** A `Spatial` can be found in a way that is "Asked each time: an
  override, or the provider's queryInterface" (`scene/evaluator.h`). How such an answer is registered was not
  read.
- Without these changes the scene's BVH keeps the rest box, and a pick misses a character that has walked
  away from it.
- Those bounds are cheap, and they are an outer limit only as far as the margin is right.
- A pick that reaches such an object deforms it on the CPU, once for a pose, and keeps the result.
- coredcc's BVH can be refitted when only positions changed (`bvh/any_source.h`, `refit`).

## Other kinds of geometry
- **A plain triangle mesh** (an imported character, for example) implements `Deformable` with the same
  kernels over its own arrays.
- **A generated object's joints are not skinning.** The parts of such an object move rigidly, by values that
  go into a run of the object's graph ([part 6](06-hosts-and-agents.md)).
- **`Lattice` complexes are not deformed.** `ubertopo.Complex` is registered for doubles only.
