# Procedural graphs from scripts

How a script makes an object from a procedural graph of UberTopo, changes it and reads its faces. Meshes that a script makes and edits itself are in
[Geometry from scripts](../scripting-geometry.md).

## Generated objects
A procedural graph of UberTopo can make a building, or a piece of ground with a road. An object shows it through a block `ubertopo.Generated`,
which saves the graph and not the geometry. For ground, UberTopo's guide
[Ground and roads](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-terrain.md) has a complete script. The command
`ubertopo.heights.new` puts the ground's heights into the document.

Four tests are worked examples: `tests/node/procedural.test.ts` a building, `tests/node/stand.test.ts` a wood, `tests/node/site.test.ts` a fenced site with a
gate that opens, camera masts, lamps, buildings, a road and trees in one graph, and `tests/node/mast_line.test.ts` a line of masts with wires between them. <!-- not in the guide tool -->

- **Making one:** `cdcc.run(ctx, 'ubertopo.generated.new', {name})` returns `object`, `block` and an empty `graph`. Add nodes and links with
  `cdcc.addGraphNode` and `cdcc.addGraphLink`. `cdcc.graphDiagnostics(ctx, 'graphs["Name"]')` says what is wrong with a graph.
- **Twisted and bent shapes,** such as a twisted tower: [Twisting and bending a shape](#twisting-and-bending-a-shape).
- **Barriers and pipes along a bend:** [A barrier that follows a bend](#a-barrier-that-follows-a-bend).
- **Houses in the shape of an L, pitched roofs, set-back floors:** [an example](#houses-with-their-own-outline-and-a-pitched-roof).
- **Lakes and rivers:** [an example](procedural-water.md). **Bridges and culverts:** [another](procedural-bridges.md).
- **Nodes of your own in C++:** [a guide](../plugins/graph-nodes.md). <!-- not in the guide tool -->
- **A drive that joins a road:** the nodes `road.mouth`, `terrain.level_mouth` and `corridor.apron`. UberTopo's guide
  [A drive that joins the road](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-drive-joins-road.md) says how to link them.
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
    [Looking inside a model](../headless.md#looking-inside-a-model-and-checking-an-edit).
- **Materials:** the graph gives its faces names, such as `brick`, which [Several materials in one object](../materials.md) explains. Make a material called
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
  [copies](../rendering/surfaces.md#many-copies-in-one-object). A wire has a material by name, like a face. In a cut, what a wire shares with its
  own object isn't an overlap.
  - **Between copies of a finished mast,** they follow each copy's pose:
    [Wires between copies](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-assembly-copies.md#wires-between-copies). Set the angle of a
    clicked mast's arms through `rowsOf`, as above, and only its wires move.
- **Repeated bodies:** a detailed body that the graph places 8 times or more, such as an insulator, is drawn as copies of one mesh too. That
  saves memory, and edits and first cuts take less time.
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
  - A face has the `area` and `thickness` that it has in the plant's size. A face has no member that gives the plant's size itself, so read the size from the graph.
  - `placement` is the same for all faces of one plant, and stays the same after an edit that keeps the plant. `result.instanceAt` gives a plant's key while it is a
    copy, and `""` when it is drawn in the mesh. So use `placement` to tell plants apart.
  - A cut fills each plant in its own size. `cutAreas()` has one line for the whole object. Where two of its plants overlap, the area counts once.
  - **Limits:** 1,048,576 copies in a scene, and 20,480 that a cut goes through. The faces of all copies count towards a block's 16,777,216. A plant with
    81 faces reaches that at about 200,000 plants.
  - **Times** for a tile of 2 km with a road and 39,744 plants, on a computer with 16 threads: 2.5 s for the first update, 0.3 s after another
    shape of the oaks and 1.3 s after the road moved. For a tile of 600 m the moved road takes 0.26 s, so try roads there first. <!-- not in the guide tool -->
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

## Twisting and bending a shape
Two nodes change a finished shape, and two more move [placed parts](#generated-objects) along with it: `proc.shape.twist` turns it more and more along its length, for a twisted tower, a baluster or a corkscrew.
`proc.shape.bend` bends it along an arc, for a curved terrace, a leaning tower or the arm of a lamp. UberTopo's guide explains
[twisting](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-buildings.md#twisting-a-shape) and
[bending](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-buildings.md#bending-a-shape) with all their errors.
For a mesh that no graph makes, use [cutBands and setPositions](../scripting-geometry.md#bending-twisting-and-smoothing).

- **Inputs of both:** `shape`, `axis`, `angle`, `extent` and `bands`. **Outputs:** the new `shape`, and `end`, the frame at the end of the axis.
  - `angle` is in degrees, over the whole `extent`. `extent` is in metres along the axis, and 0 reaches to the end of the shape.
  - `axis` is a frame, for example from `proc.frame.make` with `at`, `x` and `z`. Without it the shape turns about the origin with z up. So put the middle of a tower
    at the origin.
  - A bend goes from `z` towards `x` of the axis. For a terrace along x with its gardens towards +y, take `z` (1, 0, 0) and `x` (0, 1, 0). The bend's radius is 57.3 × `extent` /
    `angle`, and the shape can't reach its centre.
- **Cut windows and doors first.** Twisted walls become triangles, and `proc.face.openings` needs flat walls. After a bend, upright walls are still flat.
- **Give `bands` when the angle will change.** The faces then keep their keys and materials at every angle. With 0 the node takes a band for each 10 degrees, so another
  angle can mean other faces.
  - Take one band for each storey of a tower and for each window or house of a terrace. Then no cut goes through a window.
  - A band can turn by 45 degrees at most.
- **Wide thin plates need more bands when they are twisted:** at least `angle` × width / thickness / 34. That is for plates with
  windows or bumps on one side only. Solid bars and towers don't need it.
- **A shape that stands in itself** is found only by `proc.body.finish` with `check` = `full`. The default `quick` lets it pass. Use `full` at least once after you have
  chosen the angle and the bands.
- **Materials come after the twist or bend.** The column `band` of `proc.shape.faces` then has the number of each face's band, so that every house of a terrace can have a
  color of its own.
- **For a part at the end,** such as a lamp's head, take the frame `end`. It is at the end of `extent`, so a bar that is longer goes on beyond it.
- **Finish parts that are seen from below with `inside` = `solid`,** such as a balcony or a lamp. The bottom of a building with rooms (`empty`) isn't drawn from below.

**Parts that follow the shape,** such as balconies, lamps, downpipes and posts: place them on the straight shape, for example with `proc.place.at`, and give their table to
`proc.place.twist` or `proc.place.bend`. The outputs are the moved `items`, and the same `end`.
- **Give both nodes the same `axis`, `angle`, `extent` and `bands`,** as the example does with inputs of the graph. With other values the parts stand beside the
  walls, without an error.
- **`extent` has to be given.** 0 is an error here, because a table doesn't know where the shape ends.
- **On a twisted wall** parts can be up to width × angle of a band (in radians) / 4 beside it: 0.39 m for 12 m and 7.5 degrees. So cut windows
  and doors instead of placing them, and:
  - Put balconies at the floors, where parts are exactly on the wall, with a band and a row in `storeys` of `proc.extrude` for each storey.
  - Divide a large blank wall into flush panels before the twist. For storeys of 3 m: `proc.layout.grid` with `spacing` 3, `margin` 0, `width` 1.5, `height` 2.9 and
    `sill` 0.05, `wall` as the `class` of its rows, and `proc.face.openings` with `depth` 0. That leaves 0.05 m.
  - Make a tall part, such as a door in front of the wall, as a shape of its own, and twist that with the same values. A placed one doesn't lean with the wall.
  - [UberTopo's guide](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-buildings.md#parts-on-twisted-walls) has each step and the gaps.
- When **a wall is bent along the axis,** parts stand on the wall everywhere. Between two cuts a part lies flat against the wall. Each cut is a corner of the wall, and a part at a cut turns to the angle halfway
  between the two sides of the corner.
- **Parts keep their form.** A wide balcony stays straight on a curved wall. What has to curve, such as a handrail, is a shape to bend.
- **Attached parts are refused.** Move their parents first, and attach them afterwards with `proc.place.mate`.
- **All parts keep their keys** when the angle changes.

**Smooth shading:** the picture shows every band until the object gets [averaged normals](../rendering/smooth-shading.md).
- **After a bend** `shadeSmooth(ctx, object)` is enough, with its 25 degrees. Neighbouring bands are only as far apart as the angle of one band.
- **After a twist use 45 degrees:** `shadeSmooth(ctx, object, 45)`. The two triangles of a band meet at about `angle` × width / `extent`, and more bands don't change that. For a
  bar of 5 cm that turns once in 70 cm it is 26 degrees, so the default leaves it faceted. If the result is more than 40, give a limit a little above it.
- With a limit of 45 degrees, **corners of 90 degrees stay sharp,** and the edges of windows and doors also stay sharp. Shallower edges don't: the ridge of a roof with a slope below 22 degrees, or a chamfer.

**Example: a twisted tower with windows and balconies.**
```ts
const {object} = cdcc.run(ctx, 'ubertopo.generated.new', {name: 'Tower'})
const graph = 'graphs["Tower"]'
// Adds a node. An input is a value, or [node, output] for a link.
const add = (type, inputs, params = {}) => {
  const node = cdcc.addGraphNode(ctx, graph, 'proc.' + type)
  for (const [name, value] of Object.entries(params)) cdcc.set(ctx, `${graph}.nodes[#${node}].params.${name}`, value)
  for (const [name, value] of Object.entries(inputs)) {
    if (Array.isArray(value)) cdcc.addGraphLink(ctx, graph, value[0], value[1], node, name)
    else cdcc.set(ctx, `${graph}.nodes[#${node}].inputs.${name}`, value)
  }
  return node
}
// The column `number` of some rows, times one number and plus another.
const column = (rows, by, plus) => {
  const number = add('attr.get', {items: [rows, 'items']}, {name: 'number'})
  const product = add('column.math', {a: [number, 'values'], number: by}, {op: 'mul'})
  return [add('column.math', {a: [product, 'values'], number: plus}, {op: 'add'}), 'values']
}
// The tower and its balconies get the same values, which are inputs of the graph.
const input = cdcc.addGraphNode(ctx, graph, 'graph.input')
const change = {}
for (const [name, type, value] of [['angle', 'float', 60], ['extent', 'float', 24], ['bands', 'int', 8]]) {
  change[name] = [input, `#${cdcc.addGraphInterface(ctx, graph, 'input', name, type)}`]
  cdcc.set(ctx, `${graph}.inputs["${name}"].default`, value)
}
// An outline of 12 by 9 m around the origin, counter-clockwise, and 8 storeys of 3 m.
let corner
for (const [key, x, y] of [['a', -6, -4.5], ['b', 6, -4.5], ['c', 6, 4.5], ['d', -6, 4.5]]) {
  corner = add('corner.add', {key, x, y, ring: 0, ...(corner && {before: [corner, 'items']})})
}
const profile = add('profile.make', {before: [corner, 'items']})
const rows = add('series', {first: 0, count: 8})
const storeys = add('attr.set', {items: [rows, 'items'], values: column(rows, 0, 3)}, {name: 'height'})
const block = add('extrude', {profile: [profile, 'profile'], storeys: [storeys, 'items'], base: 0, parapet: 0})
// Windows in all walls, before the twist.
const faces = add('shape.faces', {shape: [block, 'shape']})
const kind = add('attr.get', {items: [faces, 'faces']}, {name: 'class'})
const isWall = add('column.is', {a: [kind, 'values'], text: 'wall'})
const walls = add('filter', {items: [faces, 'faces'], flags: [isWall, 'flags']})
const grid = add('layout.grid', {walls: [walls, 'match'], spacing: 2, margin: 0.4, width: 1.2, height: 1.7, sill: 0.75})
const windows = add('face.openings', {shape: [block, 'shape'], openings: [grid, 'openings'], depth: 0.2})
// A band for each storey.
const twist = add('shape.twist', {shape: [windows, 'shape'], ...change})
const body = add('body.finish', {shape: [twist, 'shape'], inside: 'empty'}, {check: 'full'})
const part = add('proto.make.body', {content: [body, 'body']})
const placed = add('place.set', {prototype: [part, 'prototype'], frame: [add('frame.make', {}), 'frame']})
// A balcony at each floor, solid and 15 cm thick, placed at the straight wall and twisted with it.
const one = add('series', {first: 0, count: 1})
const thick = add('attr.set', {items: [one, 'items'], values: column(one, 0, 0.15)}, {name: 'height'})
const outline = add('profile.rect', {width: 3, depth: 1.3})
const slab = add('extrude', {profile: [outline, 'profile'], storeys: [thick, 'items'], base: 0, parapet: 0})
const balcony = add('proto.make.body', {content: [add('body.finish', {shape: [slab, 'shape'], inside: 'solid'}), 'body']})
const floors = add('series', {first: 1, count: 7})
const at = add('column.vec3', {x: column(floors, 0, 0), y: column(floors, 0, -5.15), z: column(floors, 3, 0)})
const frames = add('attr.set', {items: [floors, 'items'], values: [add('column.frame', {at: [at, 'values']}), 'values']}, {name: 'frame'})
const straight = add('place.at', {frames: [frames, 'items'], prototype: [balcony, 'prototype']})
const balconies = add('place.twist', {items: [straight, 'items'], ...change})
// The object shows all outputs.
const output = cdcc.addGraphNode(ctx, graph, 'graph.output')
for (const [name, node] of [['tower', placed], ['balconies', balconies]]) {
  const socket = cdcc.addGraphInterface(ctx, graph, 'output', name, 'proc.coll')
  cdcc.addGraphLink(ctx, graph, node, 'items', output, `#${socket}`)
}
forgedcc.shadeSmooth(ctx, object, 45)
const [{state, error}] = forgedcc.updateGenerated(ctx)
return {object, state, error, angle: `${graph}.inputs["angle"].default`}
```
It returns the state `Ready`, and the path of the angle. `cdcc.set` changes it for the tower and its balconies together.

`tests/node/bent_shapes.test.ts` and `tests/node/pictures/bent_shapes.ts` have a terrace, bars, a coil, a lamp and a railing as well.
`tests/node/placed_maker.ts` has balconies with rails, lamps, downpipes, bollards and the posts of a garden wall. <!-- not in the guide tool -->

## A barrier that follows a bend
A crash barrier, a curb, a handrail or a pipe is a section that `proc.sweep` moves along a path. `proc.sweep` takes only straight runs without heights, and the line of a road
has bends and heights. `proc.curve.chords` makes a path of short straight pieces out of such a line. UberTopo's guide
[A crash barrier](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-barriers.md#a-crash-barrier) has all errors and limits.

- **Inputs of `proc.curve.chords`:** `curve`, `deviation`, `angle`, `from` and `to`. **Output:** the new `curve`.
  - `deviation` is the largest distance between the line and the pieces, 0.02 m if you don't set it. `angle` is the largest turn between two pieces, 5 degrees. The
    stricter one decides: `angle` in bends with a radius below 21 m, `deviation` in wider ones. Smaller numbers give more pieces.
  - `from` and `to` are metres along the line. `to` = 0 is its end.
- **Take the road's own line,** the one that `proc.corridor.fit` gets, for example from `proc.ground.follow`. The barrier then climbs with the road. `proc.corridor.fit` itself
  refuses the path of pieces.
- In the coordinates of **the barrier's cross section,** x points to the left of the road's line and y points up from it. So a barrier on the right of the road has negative x.
- **Posts need the path of pieces too:** link `proc.curve.stations` to the output of `proc.curve.chords`, with `spread` = `exact`. On the road's own line they would stand up to
  `deviation` beside the beam.
  - Let them end 5 cm below the top of the beam. Close to a corner between two pieces a post isn't exactly at the beam.
  - The pieces are a few centimetres shorter than the bend, so the last post can be missing. Make the beam 1 m longer than a multiple of the `spacing`, and set `anchor` to 0.5.
- **When the bend changes,** the beam and the posts move with it. Set a material by the class of the section's sides, not on single pieces: these are counted from the start of the bend,
  and another `deviation` moves them.
- **`shadeSmooth(ctx, object)` hides the pieces.** The outline keeps its small corners. A smaller `deviation` makes them finer.

**Example: a barrier with posts on the outside of a bend.**
```ts
cdcc.run(ctx, 'render.material.new', {name: 'steel', baseColor: [0.6, 0.62, 0.64], roughness: 0.4, metallic: 0.7})
const {object} = cdcc.run(ctx, 'ubertopo.generated.new', {name: 'Barrier'})
const graph = 'graphs["Barrier"]'
// Adds a node. An input is a value, or [node, output] for a link.
const add = (type, inputs, params = {}) => {
  const node = cdcc.addGraphNode(ctx, graph, 'proc.' + type)
  for (const [name, value] of Object.entries(params)) cdcc.set(ctx, `${graph}.nodes[#${node}].params.${name}`, value)
  for (const [name, value] of Object.entries(inputs)) {
    if (Array.isArray(value) && typeof value[1] === 'string') cdcc.addGraphLink(ctx, graph, value[0], value[1], node, name)
    else cdcc.set(ctx, `${graph}.nodes[#${node}].inputs.${name}`, value)
  }
  return node
}
// The line of a road that turns to the left with a radius of 40 m. The first and the last point have no bend.
const line = add('curve.alignment', {}, {points: [
  {key: 'a', x: -60, y: 0, radius: 0, transition: 0},
  {key: 'b', x: 0, y: 0, radius: 40, transition: 10},
  {key: 'c', x: 30, y: 52, radius: 0, transition: 0},
]})
// From 20 to 91 m along the line, as straight pieces.
const pieces = add('curve.chords', {curve: [line, 'curve'], from: 20, to: 91})
// The beam, 4.6 m to the right of the line.
const corners = [['a', -4.68, 0.44], ['b', -4.6, 0.5], ['c', -4.6, 0.69], ['d', -4.68, 0.75]]
const section = add('section.make', {closed: true}, {corners: corners.map(([key, x, y]) => ({key, x, y, class: 'beam'}))})
const beam = add('sweep', {section: [section, 'section'], curve: [pieces, 'curve'], material: 'steel'})
const solid = (shape) => add('proto.make.body', {content: [add('body.finish', {shape: [shape, 'shape'], inside: 'solid'}), 'body']})
const rail = add('place.set', {prototype: [solid(beam), 'prototype'], frame: [add('frame.make', {}), 'frame']})
// A post every 2 m behind the beam, from 0.5 m below the road to 0.7 m above it.
const stations = add('curve.stations', {curve: [pieces, 'curve'], spacing: 2, anchor: 0.5}, {spread: 'exact'})
const behind = add('frame.make', {at: [0, -4.75, -0.5]})
const stands = add('place.turn', {items: [stations, 'items'], by: [behind, 'frame']})
const one = add('series', {first: 0, count: 1})
const number = add('attr.get', {items: [one, 'items']}, {name: 'number'})
const tall = add('column.math', {a: [number, 'values'], number: 1.2}, {op: 'add'})
const height = add('attr.set', {items: [one, 'items'], values: [tall, 'values']}, {name: 'height'})
const outline = add('profile.rect', {width: 0.1, depth: 0.14})
const post = add('extrude', {profile: [outline, 'profile'], storeys: [height, 'items'], base: 0, parapet: 0})
const posts = add('place.at', {frames: [stands, 'items'], prototype: [solid(post), 'prototype']})
const output = cdcc.addGraphNode(ctx, graph, 'graph.output')
for (const [name, node] of [['beam', rail], ['posts', posts]]) {
  const socket = cdcc.addGraphInterface(ctx, graph, 'output', name, 'proc.coll')
  cdcc.addGraphLink(ctx, graph, node, 'items', output, `#${socket}`)
}
forgedcc.shadeSmooth(ctx, object)
const [{state, error}] = forgedcc.updateGenerated(ctx)
return {object, state, error, radius: `${graph}.nodes[#${line}].params.points[1].radius`}
```
It returns the state `Ready`, and the path of the radius. `cdcc.set` changes it for the beam and the posts together.

`tests/node/barrier_maker.ts` has a barrier along a road on hills, and `tests/node/pictures/barrier.ts` draws it. <!-- not in the guide tool -->

## Houses with their own outline and a pitched roof
UberTopo's guide [Buildings from a procedural graph](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-buildings.md) has all steps of a
building, such as windows, doors and materials, and all errors.

**The outline** comes from `proc.profile.pick`. Its parameter `corners` is a list with a row for each corner, and its input `name` says which outline of the list is used.
- **A row** is `{key, outline, corner, x, y, ring}`. `outline` is the name of the outline, and `corner` that of the corner in it. `key` has to be different in the whole list.
- **Give the outer corners in order, counter-clockwise,** with the `ring` 0. The corners of a courtyard have the `ring` 1, those of a second one 2.
- **The name of a corner is also that of the wall from it to the next corner.** Faces keep their keys as long as these names stay.
- `proc.outline_corner.add` adds a corner whose `x` and `y` come from other nodes. Link its output `items` to the input `before` of the next one or of `proc.profile.pick`.

**The roof** is `proc.roof.pitched`. It takes the shape from `proc.extrude`, whose `parapet` has to be 0. `pitch` is how far the roof rises in 1 m.
- `kind` = `hip` makes a slope on every side. `gable` turns the ends of wings into upright walls: two on an L, three on a T. The node chooses them.
- `shed`, a single slope, works only on a rectangle along x and y.
- **A square that is turned gets no gables.** Neither does an end with a cut-off corner. A round tower should have 32 to 48 sides.
- Slopes have the class `roof`, as flat roofs do, and gables have the class `gable`.

You can give a house an upper floor that is set back by adding a second body on top of the first one. Make the smaller outline with `proc.profile.inset`, which moves every side of an outline inwards by `distance` metres. A negative `distance` moves the sides outwards.
Give the `proc.extrude` of the upper floor the height of the lower one as its `base`.
- A wing vanishes without an error when the distance reaches half its width. If the outline would fall apart or nothing would be left, the error names the distance.

**Many houses in a table:** make one house in a group with a `row` as its input, as UberTopo's guide shows under "Buildings in a table".
- In the group, `proc.row.text` with the parameter `name` = `key` gives the row's key. Link it to the `name` of `proc.profile.pick`, which has the outlines of all houses.
- Link a rectangle from `proc.profile.rect` to its input `otherwise`. Every row without an outline of its own gets it. So does a row whose name is misspelled, without an error.
- `rowsOf` doesn't find the corners of a clicked house, because their `key` isn't that of the house. Look for the house's name in their `outline`.
- **In UberTopo's example site** a new building needs a row in each of seven lists. The guide
  [A site with buildings](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-sites.md#recipes) names them, and says how to give a building an outline and a roof.

**Example: an L-shaped house whose upper floor is set back by 1 m, with a gable roof.**
```ts
const {object} = cdcc.run(ctx, 'ubertopo.generated.new', {name: 'House'})
const graph = 'graphs["House"]'
// Adds a node. An input is a value, or [node, output] for a link.
const add = (type, inputs, params = {}) => {
  const node = cdcc.addGraphNode(ctx, graph, 'proc.' + type)
  for (const [name, value] of Object.entries(params)) cdcc.set(ctx, `${graph}.nodes[#${node}].params.${name}`, value)
  for (const [name, value] of Object.entries(inputs)) {
    if (Array.isArray(value)) cdcc.addGraphLink(ctx, graph, value[0], value[1], node, name)
    else cdcc.set(ctx, `${graph}.nodes[#${node}].inputs.${name}`, value)
  }
  return node
}
const corners = [['a', 0, 0], ['b', 12, 0], ['c', 12, 5], ['d', 6, 5], ['e', 6, 11], ['f', 0, 11]]
  .map(([corner, x, y]) => ({key: 'house ' + corner, outline: 'house', corner, x, y, ring: 0}))
const lower = add('profile.pick', {name: 'house'}, {corners})
const upper = add('profile.inset', {profile: [lower, 'profile'], distance: 1})
// One storey of 3 m, for both floors.
const one = add('series', {first: 0, count: 1})
const number = add('attr.get', {items: [one, 'items']}, {name: 'number'})
const three = add('column.math', {a: [number, 'values'], number: 3}, {op: 'add'})
const storey = add('attr.set', {items: [one, 'items'], values: [three, 'values']}, {name: 'height'})
const floor = (profile, base) => add('extrude', {profile: [profile, 'profile'], storeys: [storey, 'items'], base, parapet: 0})
const roof = add('roof.pitched', {shape: [floor(upper, 3), 'shape'], kind: 'gable', pitch: 0.75})
const output = cdcc.addGraphNode(ctx, graph, 'graph.output')
for (const [name, shape] of [['ground floor', floor(lower, 0)], ['upper floor', roof]]) {
  const body = add('body.finish', {shape: [shape, 'shape'], inside: 'empty'})
  const part = add('proto.make.body', {content: [body, 'body']})
  const placed = add('place.set', {prototype: [part, 'prototype'], frame: [add('frame.make', {}), 'frame']})
  const socket = cdcc.addGraphInterface(ctx, graph, 'output', name, 'proc.coll')
  cdcc.addGraphLink(ctx, graph, placed, 'items', output, `#${socket}`)
}
const [{state, error}] = forgedcc.updateGenerated(ctx)
return {object, state, error, setback: `${graph}.nodes[#${upper}].inputs.distance`}
```
It returns the state `Ready`, and the path of the distance between the walls of both floors.

`tests/node/outlined_house_maker.ts` makes the same house with materials, and `tests/node/site_maker.ts` the site. <!-- not in the guide tool -->
