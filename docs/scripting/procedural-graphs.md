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
