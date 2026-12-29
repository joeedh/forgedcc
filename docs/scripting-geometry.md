# Geometry from scripts

How a TypeScript script in forgedcc makes, reads and edits UberTopo complexes, with undo and saving. The design is
[the script geometry plan](plans/2026-12-22-script-geometry.md). `tests/node/house.test.ts` is a worked example: a
two-storey house with openings and a chimney, built, checked across two documents, undone and rendered.
The [headless mode](headless.md) runs such scripts for another program, and gives them `forgedcc-script` as `forgedcc` and
`coredcc-script` as `cdcc`, without imports. There, put `forgedcc.` before the functions that this guide names without a prefix.

## The libraries
- **`forgedcc-script`** (`source/forgedcc/ts/`): forgedcc's helpers. It re-exports `ubertopo-dcc`, so a script needs
  only this import and `coredcc-script`.
  - `geometry.ts`: making, editing, columns, views.
  - `crossing.ts`: sheets that may cross.
  - `pick.ts`: picks as keys.
  - `generated.ts`: running procedural graphs, and finding parts that stand in each other.
  - `rows.ts`: from a clicked part to the table rows that made it.
  - `steps.ts`: undo steps.
  - `shading.ts`: averaged normals (`shadeSmooth`, `shadeFlat`).
- **`ubertopo-dcc`** (`extern/UberTopo/source/ubertopo/dcc/ts/`): keys, topology views and their iterators.
- **`coredcc-script`**: commands, paths, undo (`cdcc.run`, `cdcc.get`, `cdcc.set`, `cdcc.undo`, `cdcc.undoGroup`).
  coredcc's [script-hosts.md](https://github.com/joeedh/coredcc/blob/master/docs/script-hosts.md) has its rules.
- **Every edit is an UberTopo command.** The helpers check their inputs, run the command and return its outputs as
  typed arrays. There is no topology editing in TS itself, by the owner's decision: what no command does goes to
  C++ ("When no command fits").

## Keys
- **A key names an element for as long as it lives:** its persistent id as 32 lowercase hex digits. Rows (a view's
  indices, a pick's `element`) mean something only at one version; keys survive edits, undo and saving.
- **On the wire an id is 16 bytes**, and a list of ids is a `Uint8Array` of 16 bytes an element. `keysOf(ids)` and
  `idsOf(keys)` convert; `keyAt(ids, i)` reads one.
- **Ids come from a seed.** `makeComplex`'s `seed` is the name by default, so a script that builds the same thing
  again gets the same keys, in this document or another. The operators take a `seed` too (`OperatorOptions`).
- Every helper that takes elements takes keys (`string[]`) or ids (`Uint8Array`).

## Making a complex
- **`makeComplex(ctx, mesh, opts)`** makes one from flat arrays (`MeshArrays`):
  - `positions`, 3 numbers a vertex, relative to `origin`;
  - `loops`, the vertex indices of every loop back to back, and `loopSizes`, the corners of each;
  - `faceLoops`, how many loops each face has, for when a face has holes. The outer loop comes first: `[2, 1]` is a face with one hole and a
    face without any;
  - `vertIds` and `faceIds`, explicit ids in place of ids from the seed.
- **`box(ctx, size, opts)`** and **`prism(ctx, {sides, radius, height}, opts)`** make the two shapes UberTopo has.
  A box's faces come bottom, top, y = 0, y = max, x = 0, x = max.
- **Options** (`MakeOptions`): `name` ("Complex" by default), `seed`, `origin`, `projectable` (accept
  bent faces that project along an axis; a face that is flat except for rounding needs no option), `weld` (merge vertices at exactly equal positions), `object` (make a scene object; true by
  default), `returnIds`, `parent`, `select`, `location`. `makeComplex` also has `crossing`, for [sheets that cross](#sheets-that-cross).
- **The result** (`MadeComplex`): `complex` and `object` as Refs, `vertIds` and `faceIds` with `vertKeys()` and
  `faceKeys()` in input order, and `warnings`, such as faces that cross. Read them.
- One undo step. A refusal throws the command's message, which names the face or the corner.

## Reading
- **Live members** through paths, for one element at a time:
  - `complexes["Name"].faces["<key>"].weight`;
  - `complexes["Name"].verts["<key>"].co`;
  - `complexes["Name"].verts["<key>"].edgeKeys`.

  `cdcc.get` reads them; `cdcc.set` writes them as one undo step each. Setting `weight` or `co` to the value it has adds no step.
- **Topology views** for whole meshes. `topology(ctx, name)` gives a `Topology`, a copy of the complex's columns at one
  version, cached per document until the complex changes.
  - Iterators: the view's `faces()`, `verts()` and `edges()`; a face's `loops()` (the outer loop first),
    `coedges()`, `verts()` and `edges()`; a loop's `coedges()` in order, `verts()` and `edges()`; an edge's
    `coedges()` in radial order and `faces()`; a vertex's `edges()` in disk order and `faces()`. Each handle has
    `key()`, and a vertex `position()`. Handles hold rows, which mean nothing outside the view: keep keys.
  - Columns load on first use. A load after the complex changed throws **StaleView**; columns already loaded stay
    usable. A view of a complex that was deleted or renamed throws **ViewGone**. A column over one value's cap
    throws **ViewTooLarge**.
  - The helpers that edit drop the cached view. A script that edits through `cdcc.run` itself gets a stale view,
    which throws at its next load: never a wrong answer.
- **Columns:** `listColumns(ctx, name)`, `readColumn(ctx, name, domain, column, {elements, expectVersion})` (the
  elements given, in order, or the whole column in row order), `uvCoords(ctx, name, layout)`.

## Editing
- **`setPositions(ctx, name, vertices, positions, {split, expectVersion})`** moves many vertices at once. Every position is
  written before any face is checked, so a face's corners move together.
  - A move that bends a face throws, naming the face and saying by how much it would be bent. Rounding doesn't count, so a shape can
    be turned by its corners.
  - With `split: true` the faces that would bend are split into triangles first, and only those. The result has the new `version`
    and the triangles.
- **`cutBands(ctx, name, {along, count, from, to, at, faces, expectVersion})`** cuts a finished mesh into bands, so that it has corners where it
  should bend. See [Bending, twisting and smoothing](#bending-twisting-and-smoothing).
- **`triangulate(ctx, name, faces?, {expectVersion})`** splits faces into triangles, all of them without `faces`. The shape stays the same.
- **Divided faces:** the results of these three have `faceIds` with `faceKeys()`, the new faces, and `pieces()`, a map from the key of each divided face
  to the keys of its pieces. The old key is gone until undo. Materials, UVs and other values are copied to the pieces.
- **`extrude(ctx, name, faces, offset, {seed, expectVersion})`** moves faces by `offset` and joins them to where they
  were with side quads. Faces that share edges move as one region and keep their keys and values. The result
  (`Extruded`) has the moved corners, the corners they came from, the sides and the edges the sides rise from, as
  parallel id lists. The offset can have any direction.
- **`cutHole(ctx, name, face, polygon, {seed, expectVersion})`** cuts a hole in a face. The polygon is 3 numbers a
  corner, in the face's plane except for rounding, inside its outline and clear of its other holes. A bent face can't
  have a new hole, so cut holes before you bend.
- **`addFace(ctx, name, corners, {loopSizes, crossing, seed, expectVersion})`** adds a face over corners that exist, for example to close a hole.
  - The `openLoops` of `ubertopo.complex.validate` have the corners of each hole in order, also of the outside of a sheet.
  - The face is turned to fit its neighbours. Corners that don't lie in one plane are refused: use several faces, such as triangles.
- **Nothing here removes a face.** To do that, make the complex again: read it with `topology`, delete the object and its complex,
  and give `makeComplex` the changed arrays, with the old ids as `vertIds` and `faceIds` so that the keys stay. Its material and the
  values in its columns aren't carried over.
- **Columns:** `ensureColumn(ctx, name, domain, column, type)` adds one if it is missing, and
  `setColumn(ctx, name, domain, column, elements, values)` writes the values of the elements given.
- **`expectVersion`** refuses an edit unless the complex is at that version, such as the version of the view the
  inputs came from. A refused edit changes nothing, but the version still moves (the rollback writes the columns
  back), so read it again after catching one.
- Each helper is one undo step, and each throws a ScriptError naming the element when the command refuses. `cutBands` and `triangulate` add no
  undo step when there is nothing to divide, and `setPositions` and `setColumn` add none when all the values are there already.

## Bending, twisting and smoothing
A mesh bends only where it has corners, and a finished box has them only at its ends. So cut it into bands first, and then move its vertices.

**The order:**
1. Cut the holes, with `cutHole`. A bent face can't have a new hole.
2. Cut the bands, with `cutBands`. A cut that meets a hole goes on behind it. The shape doesn't change.
3. Move all vertices with one `setPositions` and `split: true`. Always use `split` for bending and twisting: without it, a move that bends any face is refused.
4. Call `shadeSmooth`, so that the bend looks smooth in pictures ("Smooth shading" below).

**Where the cuts go:**
- **`along`** is the direction in which the bands follow each other: `[0, 0, 1]` to twist about z, `[1, 0, 0]` to bend a plate that is long in x.
- **`count`** is the number of bands between `from` and `to`, which are the two ends of the mesh if they are left out. A bend in the middle needs both,
  and gets cuts there too.
- **`at`** is a list of places instead, one for each cut: `{along: [1, 0, 0], at: [0.1, 0.3, 0.7]}` for uneven bands, or a single cut.
- **A place is a distance** along `along`, or a point `[x, y, z]`, which is easier for a slanted direction. Both are in the mesh's own coordinates, before
  the object's location, rotation and scale. `position()` of a vertex gives the same ones. **A `box` starts at its origin and isn't centered on it:** its places go from 0 to
  its size, and its middle is at half its size.
- **`faces`** limits the cuts to some faces. The result's `faces` are those faces as they are now. A second call in another direction needs them:
  `cutBands(ctx, 'Plate', {along: [0, 1, 0], count: 16, faces: first.faces})`. When all faces are cut, leave `faces` out both times.
- **The result** also has `cuts`, how many cuts met the mesh, and `reach`, its two ends along the direction.

**How many bands:** 16 or more for each 45 degrees where the volume matters, so 32 for a quarter turn. This is the volume after a twist by 45 degrees, divided by the
right one:

| Shape | 1 band | 4 | 16 | 64 |
|---|---|---|---|---|
| Box, and plates of any thickness | 0.902 | 0.994 | 1.000 | 1.000 |
| Three-sided bar | 0.766 | 0.956 | 0.990 | 0.998 |
| T beam with thick walls | refused | 0.952 | 0.989 | 0.997 |

- **Lopsided shapes,** such as T beams and three-sided bars, need the most. A T beam can also come out too large by as much. One with thin walls still had 0.956 with 16 bands: use 64.
- **A twist needs cuts across it too,** or its sides look striped in every picture. Each band is two triangles that lie at an angle to each other. More bands along the twist don't
  change that angle, but narrower pieces do: 8 across are enough for the post below. The volume stays the same. A plate that is only bent doesn't need them.
- **More bands cost time.** A box with 100 cuts takes less than a second, but tens of thousands of new faces take many seconds. One call makes at most 1,000 cuts.

**Example: twist a post by 90 degrees** about its middle line.
```ts
forgedcc.box(ctx, [1, 1, 4], {name: 'Post'})
forgedcc.cutBands(ctx, 'Post', {along: [0, 0, 1], count: 32})
// Across the twist, so that the sides look smooth.
forgedcc.cutBands(ctx, 'Post', {along: [1, 0, 0], count: 8})
forgedcc.cutBands(ctx, 'Post', {along: [0, 1, 0], count: 8})
const corners = [...forgedcc.topology(ctx, 'Post').verts()]
const moved = corners.flatMap((v) => {
  // From the middle line, which is at x = y = 0.5: a box starts at its origin.
  const [x, y, z] = [v.position()[0] - 0.5, v.position()[1] - 0.5, v.position()[2]]
  const angle = (Math.PI / 2) * (z / 4)
  const [c, s] = [Math.cos(angle), Math.sin(angle)]
  return [0.5 + x * c - y * s, 0.5 + x * s + y * c, z]
})
const {version} = forgedcc.setPositions(ctx, 'Post', corners.map((v) => v.key()), moved, {split: true})
// Shade the small faces as one surface. The post's own edges stay sharp.
forgedcc.shadeSmooth(ctx, 'Post', 25)
return {version, valid: cdcc.run(ctx, 'ubertopo.complex.validate', {block: cdcc.get(ctx, 'complexes["Post"]')}).valid}
```

**Example: bend a plate by 90 degrees in its middle.** What is before x = 4 stays, the part up to x = 6 becomes an arc, and the rest points up.
```ts
const [length, width, thick, from, to] = [10, 3, 0.2, 4, 6]
forgedcc.box(ctx, [length, width, thick], {name: 'Plate'})
forgedcc.cutBands(ctx, 'Plate', {along: [1, 0, 0], count: 32, from, to})
const full = Math.PI / 2
// The middle of the thickness keeps its length, and so the plate keeps its volume. The radius must be more than half the thickness.
const radius = (to - from) / full
const corners = [...forgedcc.topology(ctx, 'Plate').verts()]
const moved = corners.flatMap((v) => {
  const [x, y, z] = v.position()
  if (x <= from) return [x, y, z]
  const angle = Math.min((x - from) / (to - from), 1) * full
  const inward = radius - (z - thick / 2)
  const rest = Math.max(x - to, 0)
  return [
    from + inward * Math.sin(angle) + rest * Math.cos(angle),
    y,
    thick / 2 + radius - inward * Math.cos(angle) + rest * Math.sin(angle),
  ]
})
forgedcc.setPositions(ctx, 'Plate', corners.map((v) => v.key()), moved, {split: true})
forgedcc.shadeSmooth(ctx, 'Plate', 25)
return {valid: cdcc.run(ctx, 'ubertopo.complex.validate', {block: cdcc.get(ctx, 'complexes["Plate"]')}).valid}
```

**Smooth shading.** A mesh is drawn with flat faces. `shadeSmooth(ctx, object, degrees)` shades the faces of an object as one surface wherever they meet at up to that angle, by averaging
their normals. `shadeFlat(ctx, object)` makes it flat again. The mesh itself doesn't change.
- **When:** after a bend, a twist or a smoothing. Once is enough, also when the mesh is edited later. The object is its name or its Ref.
- **25 degrees,** the default, suits most bends and keeps 90 degree edges sharp.
- **A real edge at or below the angle disappears,** and so does its line in `inspect`. So don't use it for low roofs, for prisms with 15 sides or more that should have flat sides, or for
  objects with shallow grooves. Take a smaller angle there, or stay flat.
- **Coarse shapes in hard light** look wrong with it: the shading is round, but the edge of the light follows the flat pieces. Cut more bands.
- **Objects that share their data** need the same angle. Otherwise the smallest counts, and flat if one has none. A render warns of it.
- More about it, and what it does inside: [Averaged normals](rendering/smooth-shading.md).

**The volume** has no command. This script gives it for a closed mesh, also with holes:
```ts
let sum = 0
for (const face of forgedcc.topology(ctx, 'Post').faces()) {
  const [first] = face.verts()
  const p = first.position()
  for (const loop of face.loops()) {
    const at = Array.from(loop.verts(), (v) => v.position())
    at.forEach((a, i) => {
      const b = at[(i + 1) % at.length]
      sum += p[0] * (a[1] * b[2] - a[2] * b[1]) + p[1] * (a[2] * b[0] - a[0] * b[2]) + p[2] * (a[0] * b[1] - a[1] * b[0])
    })
  }
}
return sum / 6
```

- **To curve a plate in two directions,** or to smooth a cube into a ball, cut it once in each direction, and then move all vertices once.
- **Without `shadeSmooth`, bent surfaces are drawn with flat triangles,** which show in close pictures and give a faint light grid in the preset `inspect`. The outline of a shape
  always shows its pieces, and more bands make it rounder.
- **To compare pictures before and after a bend,** cut the bands and call `triangulate` first, and render then. A comparison knows a face by its key, so every pixel of
  a face that was divided in between counts as changed.
- **A refused move or cut changes nothing.** A place outside the mesh is refused, and the message says how far the mesh reaches.
- **A shape that runs through itself is refused** with `FaceIntersection`. Make the radius larger or the angle smaller. Only
  [open sheets](#sheets-that-cross) can be allowed to cross.

## Sheets that cross
Two faces of one complex may cross or touch only where they share edges or corners. Else an edit there is refused with `FaceIntersection`. Leaves, grass and
cloth are meant to cross, so their faces can get permission:
- **`makeComplex` and `addFace`** have the option `crossing: true` for new faces.
- **`allowCrossing(ctx, name, faces?, {expectVersion})`** gives it to faces that exist, or without `faces` to all that bound no solid. **`forbidCrossing`** takes it
  away, which is refused while they cross. Both return `version` and `changed`, the number of faces.
- **Both faces need the permission,** and neither may bound a solid. It is saved, and pieces of a divided face and the sides of an extruded one have it too.

**When to use it:**
- **Yes:** leaves, grass, cloth, and other open sheets that are meant to cross.
- **A sheet through a solid,** such as a banner in a wall: make it an object of its own. Objects may cross.
- **Not to get rid of a refusal.** An accident isn't refused any more then. Move the faces apart, or make them share edges.

**What to know:**
- **Only the front of a face is drawn,** where its corners run counter-clockwise. A leaf seen from both sides needs a second face with corners of its own,
  turned over. It may lie at the same place, but for `shadeSmooth` leave a gap of about 0.001, or a bent leaf's normals aren't averaged.
- **Sheets that lie flat on each other and face the same way flicker,** or either one shows. Leave a gap.
- **Edges at the same place** can count as joined, though they share no corner. Sheets that enclose a space, such as six cards placed as a box, are filled
  in a [cut](rendering/views.md#cutting), and `shadeSmooth` averages two sheets that meet end to end. A gap prevents both.
- **`ubertopo.complex.validate`** lists the pairs that cross with permission in `crossings`, and [says more](headless.md#looking-inside-a-model-and-checking-an-edit).

**Example: a clump of grass.**
```ts
// 60 blades that lean out of a tuft. Each is a narrow quad with a triangle as its tip.
const [positions, loops, loopSizes] = [[], [], []]
for (let i = 0; i < 60; i++) {
  const [place, lean, height] = [i * 2.4, i * 3.9, 0.25 + 0.15 * ((i * 0.618) % 1)]
  const [x, y] = [Math.cos(place), Math.sin(place)].map((v) => 0.06 * Math.sqrt(i / 60) * v)
  const [c, s] = [Math.cos(lean), Math.sin(lean)]
  const corner = (side, out, z) => [x + out * c - side * s, y + out * s + side * c, z]
  const blade = [corner(-0.006, 0, 0), corner(0.006, 0, 0), corner(0.004, 0.04, height * 0.6), corner(-0.004, 0.04, height * 0.6), corner(0, 0.12, height)]
  // The front, and the same turned over for the back.
  for (const faces of [[0, 1, 2, 3, 3, 2, 4], [3, 2, 1, 0, 4, 2, 3]]) {
    const first = positions.length / 3
    positions.push(...blade.flat())
    loops.push(...faces.map((k) => first + k))
    loopSizes.push(4, 3)
  }
}
const {object} = forgedcc.makeComplex(ctx, {positions, loops, loopSizes}, {name: 'Grass', crossing: true})
const {valid, crossingFaces} = cdcc.run(ctx, 'ubertopo.complex.validate', {block: cdcc.get(ctx, 'complexes["Grass"]')})
return {object, valid, crossingFaces}
```

## An example
A table top with a raised part, as the headless mode and the MCP server take it. It finds a face by its position, extrudes it, and
reads the result.
```ts
const top = forgedcc.box(ctx, [2, 1, 0.1], {name: 'Top', location: [0, 0, 0.9]})
// The face whose corners are all at the top. Positions are relative to the complex, not to the world.
const face = [...forgedcc.topology(ctx, 'Top').faces()].find((f) => [...f.verts()].every((v) => v.position()[2] === 0.1))
const {sideKeys} = forgedcc.extrude(ctx, 'Top', [face.key()], [0, 0, 0.05])
// The view is from before the extrusion, so ask for a new one.
const view = forgedcc.topology(ctx, 'Top')
const heights = [...view.verts()].map((v) => v.position()[2])
return {object: top.object, sides: sideKeys().length, faces: view.count('face'), height: Math.max(...heights)}
```
It returns 4 new sides, 10 faces and a height of 0.15.

## Picks
- `pickKey(ctx, view, x, y)` gives the key of the vertex, edge or face nearest a pixel, with its `domain`, its `path`, the
  `object`, and the name of its `complex`. For a face of a [generated object](#generated-objects), `complex` is `''` and `generated` is the
  block's name.
  - It picks and reads the key with nothing in between. A script that calls `cdcc.pick` itself must do the same, since an edit between the
    two makes the row name another element.
- `elementPath(ctx, ref)` gives the path of the vertex, edge or face that a ref names, such as one from a render's `faceAt` or from the
  changed faces of a comparison. A ref can't be the start of a path, so read a face's area with
  `cdcc.get(ctx, forgedcc.elementPath(ctx, ref) + '.area')`. The path is undefined for any other ref.
- `complexOf(ctx, object)` is the name of the complex an object shows; `objectPath(ctx, object)` its path.

## Generated objects
A procedural graph of UberTopo can make a building, or a piece of ground with a road. An object shows it through a block `ubertopo.Generated`,
which saves the graph and not the geometry. For ground, UberTopo's guide
[Ground and roads](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-terrain.md) has a complete script. The command
`ubertopo.heights.new` puts the ground's heights into the document.

Four tests are worked examples: `tests/node/procedural.test.ts` a building, `tests/node/stand.test.ts` a wood, `tests/node/site.test.ts` a fenced site with a
gate that opens, camera masts, lamps, buildings, a road and trees in one graph, and `tests/node/mast_line.test.ts` a line of masts with wires between them. <!-- not in the guide tool -->

- **Making one:** `cdcc.run(ctx, 'ubertopo.generated.new', {name})` returns `object`, `block` and an empty `graph`. Add nodes and links with
  `cdcc.addGraphNode` and `cdcc.addGraphLink`. `cdcc.graphDiagnostics(ctx, 'graphs["Name"]')` says what is wrong with a graph.
- **Paths:** `graphs["Name"]` is a procedural graph, and `generated["Name"]` a block with the members `graph`, `output`, `state`, `error`, `outputs`,
  `materials`, `wires` and `faces`.
- **Changing it:** set a value in the graph, such as `graphs["Name"].nodes[#5].inputs.x`. Undo, redo and saving work as for any other value.
- **Lists:** many graphs read tables, such as the places of buildings and lamps, or the angles of cameras. Each is a list in a node's parameters, for example
  `graphs["Name"].nodes[#5].params.points`. Where a graph has such a list, more or fewer rows make more or fewer parts.
  - `cdcc.get` gives it as an array with an object for each row, such as `{key: 'l1', x: 4, y: -8, direction: 90}`. `cdcc.set` writes the whole list, one row
    (`….points[1]`) or one value (`….points[1].x`).
  - `cdcc.run(ctx, 'core.list.insert', {path})` adds a row at the end, or at `index`, and returns its `index`. With `from` it copies that row.
    `core.list.remove` (`path`, `index`) takes one away, and `core.list.move` (`path`, `from`, `to`) moves one.
  - A part's identity comes from its row's `key` and not from its position. So give a new row a key of its own, and keep the keys of the others.
  - A graph can have a second list with a value for each key, such as the angles. Then a new row needs an entry there too, or the graph fails.
- **The graphs run by themselves** before a render, `pickKey` and the headless methods. Only what changed runs.
- **`updateGenerated(ctx)`** runs them now, and returns the blocks that ran, with their state, error and times, and how many copies each shows: `wires`
  and `bodyCopies`. Call it before coredcc's own `cdcc.evaluateScene`, `cdcc.sceneResults` and `cdcc.pick`, and before you read a block's members. Otherwise they give the last output.
- **`generatedOverlaps(ctx, options)`** lists the parts that stand in each other, such as a lamp in a drive. Call it after a change. It runs the changed graphs
  first, and then the command `ubertopo.generated.overlaps`. With `cdcc.run` that command doesn't run them, and has all changed blocks in `notCompared`.
  - `objects`, `leaveOut` (names of tables), `tolerance` and `pairsPerGroup` are its options.
  - **Read `notCompared` first,** then `groups`, which has overlaps that are meant too. How to read them, and what the command can't find:
    [Looking inside a model](headless.md#looking-inside-a-model-and-checking-an-edit).
- **Materials:** the graph gives its faces names, such as `brick`, which [Several materials in one object](materials.md) explains. Make a material called
  `brick`, or assign one with `name`. A name without a material is drawn grey, with a warning.
- **Each face has a key** of two ids, `PLACEMENT/FACE`: the placed part, and the face in it. `pickKey` gives it with its path,
  `generated["Name"].faces["PLACEMENT/FACE"]`. The path's members are `class` (such as `wall`, `window`, `door` or `roof`), `material`, `area`, `thickness`,
  `normal`, `key`, `placement`, `rowKey` and `copyRowKey`. They can only be read.
  - The key still names the same face after the graph has changed, for example when a building gets more storeys. If the graph no longer makes
    the face, reading it throws NotFound. After undo the face is found again.
  - A path reads what the block shows now. After a change of the graph, call `updateGenerated` before you read it.
- **From a clicked part to its row:** `rowsOf(ctx, hit.path)` gives the rows of the graph's lists that have the part's key. To tilt a clicked camera:
  `const row = rowsOf(ctx, hit.path).find((r) => r.columns.includes('tilt'))`, then `if (row) cdcc.set(ctx, row.path + '.number', 15)`.
  - `columns` tells the lists apart. It names the columns that the list's values are written to, and is empty if another node changes the values first.
  - The key is the face's `rowKey`, the row of the part itself, such as a building, or its `copyRowKey`, the row on which a copied assembly stands, such as a
    lamp. A copy inside a copy has the row of the outer one. Without a row they are `""`.
  - **An empty result is normal:** no single row makes a tree, a fence or the ground.
  - Only texts are compared, so a general key such as `top` can also find rows of other parts.
  - A group that is used twice has each row once. A change of it changes both uses.
  - The paths go by index. Ask again after rows were added, moved or removed.
- **A cut leaves the rooms of a building open** and fills solid parts, such as the poles of a power line. Walls without thickness have no cut face, and
  their backs aren't drawn: `backFaces` "marked" shows them.
- **Wires,** such as those of a power line, are thin tubes with six sides. They belong to the block's object and are drawn as
  [copies](rendering/surfaces.md#many-copies-in-one-object). A wire has a material by name, like a face. In a cut, what a wire shares with its
  own object isn't an overlap.
  - **Between copies of a finished mast,** they follow each copy's pose:
    [Wires between copies](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-assembly-copies.md#wires-between-copies). Set the angle of a
    clicked mast's arms through `rowsOf`, as above, and only its wires move.
- **Repeated bodies:** a detailed body that the graph places 8 times or more, such as an insulator, is drawn as copies of one mesh too. That
  saves memory, and edits and first cuts take less time. Nothing has to be done for it.
  - Its faces keep their keys, materials and patterns, and `pickKey` and `faceAt` give them as before. Don't take
    `hit.instance >= 0` or a key from `result.instanceAt` for a sign of a wire: a body that is a copy has them too. The wires come first in the
    list, so `hit.instance` is less than the block's `wires` on a wire.
  - When an edit makes the eighth, or takes it away, the picture can move a little, because the object's box changes. To compare two renders, draw the
    second with `useCameraOf(first)`. The edges of the sun's shadows can still move by a pixel or so.
- **Many plants or other parts in different sizes:** UberTopo's guide
  [Woods and hedges in a procedural graph](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-vegetation.md) says how a graph makes a wood
  with a road, a clearing and a power line.
  - A placed part can have a size, the same in all directions, from 0.01 to 100. It is the column `scale` in the graph.
  - Plants of one shape are drawn as copies of one mesh, whatever their sizes. A shape with fewer than 8 plants, or with fewer than 100 triangles, is drawn in the
    object's mesh. A script sees no difference in the faces.
  - A face has the `area` and `thickness` that it has in the plant's size. No member of it is the size itself, so read that from the graph.
  - `placement` is the same for all faces of one plant, and stays the same after an edit that keeps the plant. `result.instanceAt` gives a plant's key while it is a
    copy, and `""` when it is drawn in the mesh. So use `placement` to tell plants apart.
  - A cut fills each plant in its own size. `cutAreas()` has one line for the whole object. Where two of its plants overlap, the area counts once.
  - **Limits:** 1,048,576 copies in a scene, and 20,480 that a cut goes through. The faces of all copies count towards a block's 16,777,216. A plant with
    81 faces reaches that at about 200,000 plants.
  - **Times** for a tile of 2 km with a road and 39,744 plants, on a computer with 16 threads: 2.5 s for the first update, 0.4 s after another limit for the
    glades, 0.3 s after another shape of the oaks and 1.3 s after the road moved. For a tile of 600 m the moved road takes 0.26 s, so try roads there first.
  - `tests/node/stand.test.ts` checks sizes, faces, cuts and edits with a small wood, and `tests/node/pictures/stand.ts` draws a large one. <!-- not in the guide tool -->
- **If a graph has an error, only the objects that need the failed node aren't drawn.** Such a block's `state` is `Failed`, and `error` names the graph, the node and the
  reason. If a row of a table is the cause, it names the row too, such as `for row 1 (key "store")` or `in the copy "north_east"`.
  - **Give each part of a site an object and an `output` of its own.** Then the others stay when one fails. A block with an empty `output` shows all outputs, so an error in any
    of them empties it.
  - An error that is found before the graph runs, such as two rows with the same key, fails all blocks of the graph.
  - Renders, `drawnObjects` and the document's summary warn about objects that aren't drawn, also about a block without a graph. Hidden objects aren't named.
  - They also warn about an error in an output that no object shows: `Graph site/12: ... No object shows the output 'masts', which has no value because of this.`
- **What doesn't work yet:**
  - Vertices and edges have no keys.
  - A face has no key if another face of the block has the same one. That can happen if the block shows several outputs of the graph. `pickKey` is then undefined, and
    `faceAt` gives `""`.
  - Wires have no keys. On a wire `pickKey` is undefined, also if a face is behind it. `cdcc.pick` gives its object, so a click selects the power line.

## Undo
- **Several edits as one step:** `undoGroup(ctx, label, body)`. Every command the body runs is one undo step under
  `label`, and one redo brings it all back, with the same keys.
  - A throw in the body undoes what it did, leaves nothing to redo and goes on. A view of a complex the body made is
    then ViewGone.
  - Groups nest; only the outermost records. While one is open, undo and redo are refused.
  - Top-level script code only: inside a command's exec, the command is one step already, and coredcc refuses.
- **Drags:** `withInteractive(ctx, id, inputs, body)` begins an interactive command (such as
  `ubertopo.complex.drag` with `{block}`), runs `body`, which writes through `cdcc.writeInteractive`, and commits: one
  step, or none if everything ends where it began. A throw cancels the drag, and nothing of it stays.
- **After a script stopped part way:** `recover(ctx)` cancels an open interactive command, then rewinds and closes
  any open group. What earlier steps did stays. Test suites call it after each case.
- **Script commands** (`cdcc.defineCommand`) without a `redo` are redone by running `exec` again, so they may run only
  RerunSafe commands. A complex's `cdcc.set` runs `ubertopo.complex.set`, which isn't, and neither are the
  operators. Give such a command a `redo`, even one that does nothing, since the record redoes its sub-commands.
- forgedcc's own facades (`addBox`, `render`, ...) are refused inside a model slot, such as a script object type's
  `read` or `renderGeometry.fill`, as coredcc's calls are (Busy, naming the slot).

## Saving and loading
- **Complexes save with the document**, keys and columns included (`cdcc.saveLibrary`, `cdcc.loadLibrary`).
- **A script's own object types** (`cdcc.defineObjectType`) save only with `save(key)` and `load(bytes, version)`
  in their spec. coredcc saves the parent, flags, locks and channels; `save` gives the host's own state as bytes,
  and `load` makes the object again from them and returns its key. A duplicate is `load(save(key))`. Without the
  two slots, a save refuses the document, naming the type.
- **forgedcc's host is strict:** a script defines its types inside `cdcc.defineKit(ctx, {id}, body)`; outside a kit
  the definition is refused, and leaves nothing behind.
- **A document loaded before its kit** keeps placeholders for that kit's objects. They name the kit
  (`cdcc.listPlaceholders`). Once the kit is defined, `cdcc.resolvePlaceholders(ctx)` makes them objects, while the
  history is empty (`cdcc.clearHistory` first if needed).
- `tests/node/object_save.test.ts` does all of this.

## When no command fits
- **First, compose:** most shapes come from making, extruding, cutting and moving. Make the pieces with `makeComplex`
  and the operators, inside one `undoGroup`.
- **Then, a candidate operator.** An operator UberTopo lacks is written in UberTopo, not in TS: a plain function over
  `Editor<C>` in `ops/` (extrude's is `ops/extrude.{h,cc}`), and a command in `dcc/` that checks the inputs and calls
  it (`dcc/complex_ops.h`). A script then calls it through `cdcc.run`, and forgedcc's TS may wrap it.
- **Or a C++ plugin,** compiled and loaded while forgedcc runs: a missing operation, or work on a mesh at a low level, without
  changing UberTopo first ([plugins.md](plugins.md)). A script run by the headless mode or the MCP server can't load one yet.
