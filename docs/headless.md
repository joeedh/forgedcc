# Headless mode

forgedcc without a window, driven by another program: a script, a test, or a language model with tools. The program
starts it, sends requests on its stdin and reads answers from its stdout. This guide is for whoever writes that program,
and for a model that uses one. For Claude Code and other clients of the Model Context Protocol, the same methods are
tools of an [MCP server](mcp.md), so no program is needed. The design is [the headless plan](plans/2026-12-23-headless-mode.md).

## Starting it
```
node tools/headless.mjs [--addon <forgedcc.node>] [--log <file>] [--time-limit <seconds>] [--bundles <folder>] [--prepare]
```
- **What it needs:** Node 22.13 or newer, a RelWithDebInfo build ([building.md](building.md)), and `npm ci` run once in
  `tests/node`.
- **`--addon`:** the native image to load. By default it is this checkout's own build.
- **`--log`:** the file for everything forgedcc prints. By default it is a new file in the system's temporary folder, and
  `info` says which.
- **`--time-limit`:** how long one request may take, 120 seconds by default.
- **`--bundles`:** where the bundled TypeScript is kept, `build/headless` by default. The first start after a change bundles it
  again, which takes about 5 seconds. Later starts take about half a second.
- **`--prepare`:** only bundles, and ends, so that the next start is a quick one.
- **`FORGEDCC_ADAPTER`**, an environment variable, chooses what renders: `warp` (software, the default) or `hardware`.
- **To end it,** send `shutdown` or close its stdin. Requests that were already sent are answered first. The exit code is 0, or
  1 if forgedcc's process ended too often to go on.

## The protocol
- **JSON-RPC 2.0, one message a line.** A request is one line of JSON, and so is its answer.
- **Parameters are given by name,** in an object. A parameter that the method doesn't have is an error.
- **Requests run one at a time,** in the order they arrive. You can send the next before the last is answered.
- **A request without an `id` runs but gets no answer.** Batches, and lines over 16 MB, are refused.
- **stdout carries only answers.** A few messages for people go to stderr.
- forgedcc keeps **one document open** at a time. `document.new` and `document.open` return an id, which you pass as
  `document` in every request about that document.

## A whole session
This client builds a table, finds that its legs run into the top, and repairs it. The lines are copied from a run. Refs, bytes and
pictures are shortened with `…`, and so are the paths. `->` marks what the client sends, and `<-` what it reads.

**Start, and make a document.**
```
-> {"jsonrpc":"2.0","id":1,"method":"info","params":{}}
<- {"jsonrpc":"2.0","id":1,"result":{"protocol":1,"versions":{"forgedcc":"3392eab…","ubertopo":"9690290…","coredcc":"e4f03c5…","node":"24.22.1"},"addon":{"path":"…\\forgedcc.node","modified":"2026-12-23T17:37:31.129Z"},"document":null,"adapter":"warp","log":"…\\forgedcc-headless\\2026-12-23T20-54-13-930Z-7920.log","timeLimit":120}}
-> {"jsonrpc":"2.0","id":2,"method":"document.new","params":{}}
<- {"jsonrpc":"2.0","id":2,"result":{"document":"doc-61a880d3"}}
```

To **run a command**, first find it with `catalog` and then call it. In this example the first call misspells an input, and the error suggests the right name.
```
-> {"jsonrpc":"2.0","id":3,"method":"catalog","params":{"document":"doc-61a880d3","match":"complex box"}}
<- {"jsonrpc":"2.0","id":3,"result":[{"id":"ubertopo.complex.box","description":"Makes a box from origin to origin + size, …"}]}
-> {"jsonrpc":"2.0","id":4,"method":"command.run","params":{"document":"doc-61a880d3","id":"ubertopo.complex.box","inputs":{"name":"Top","sise":[2,1,0.1]}}}
<- {"jsonrpc":"2.0","id":4,"error":{"code":-32000,"message":"ubertopo.complex.box has no input 'sise' (at offset 0) (did you mean: size?)","data":{"status":"NotFound"}}}
-> {"jsonrpc":"2.0","id":5,"method":"command.run","params":{"document":"doc-61a880d3","id":"ubertopo.complex.box","inputs":{"name":"Top","size":[2,1,0.1],"location":[0,0,0.9]}}}
<- {"jsonrpc":"2.0","id":5,"result":{"object":{"ref":"@block(coredcc, dff4…) : coredcc.Object"},"complex":{"ref":"@block(ubertopo, db26…) : ubertopo.Complex"},"vertIds":{"hex":"631dd574…"},"faceIds":{"hex":"aab018ea…"},"warnings":[]}}
```

**Make the legs with a script,** then look at what is there. Only the first of the five objects is shown here.
```
-> {"jsonrpc":"2.0","id":6,"method":"script.run","params":{"document":"doc-61a880d3","code":"let n = 0\nfor (const x of [0.05, 1.85]) {\n  for (const y of [0.05, 0.85]) forgedcc.box(ctx, [0.1, 0.1, 1], {name: `Leg ${++n}`, location: [x, y, 0]})\n}\nreturn n"}}
<- {"jsonrpc":"2.0","id":6,"result":{"result":4,"printed":""}}
-> {"jsonrpc":"2.0","id":7,"method":"document.summary","params":{"document":"doc-61a880d3","list":"objects"}}
<- {"jsonrpc":"2.0","id":7,"result":{"objects":{"count":5,"from":0,"items":[{"path":"scene.objects[0]","ref":"@block(coredcc, dff4…) : coredcc.Object","name":"Top","type":"ubertopo.Complex","parent":null,"position":[0,0,0.9],"bounds":{"min":[0,0,0.9],"max":[2,1,1]},"data":{"ref":"@block(ubertopo, db26…) : ubertopo.Complex"},"hidden":false}, …]}}}
```

**Look at it,** first from outside, then cut open through the two front legs.
```
-> {"jsonrpc":"2.0","id":8,"method":"render","params":{"document":"doc-61a880d3","size":512}}
<- {"jsonrpc":"2.0","id":8,"result":{"id":"render-608dcc87","width":512,"height":512,"warnings":[],"png":"iVBORw0KGgoA…"}}
-> {"jsonrpc":"2.0","id":9,"method":"render","params":{"document":"doc-61a880d3","size":512,"views":["front"],"cut":{"side":"front","at":0.1}}}
<- {"jsonrpc":"2.0","id":9,"result":{"id":"render-df15c446","width":512,"height":512,"warnings":[],"cutAreaCount":3,"cutAreas":[{"object":{"ref":"@block(coredcc, dff4…) : coredcc.Object"},"name":"Top","area":0.2,"filled":true},{"object":{"ref":"@block(coredcc, e957…) : coredcc.Object"},"name":"Leg 1","area":0.1,"filled":true},{"object":{"ref":"@block(coredcc, 9845…) : coredcc.Object"},"name":"Leg 3","area":0.1,"filled":true}],"overlapCount":2,"overlaps":[{"objects":[{"ref":"@block(coredcc, dff4…) : coredcc.Object"},{"ref":"@block(coredcc, e957…) : coredcc.Object"}],"names":["Top","Leg 1"],"area":0.01},{"objects":[{"ref":"@block(coredcc, dff4…) : coredcc.Object"},{"ref":"@block(coredcc, 9845…) : coredcc.Object"}],"names":["Top","Leg 3"],"area":0.01}],"png":"iVBORw0KGgoA…"}}
```
`overlaps` says that both legs share an area of 0.01 with the top: they are 0.1 too long. In the picture those two squares are yellow.

The next requests **shorten the legs** and then draw the same picture again.
```
-> {"jsonrpc":"2.0","id":10,"method":"script.run","params":{"document":"doc-61a880d3","code":"for (let i = 1; i <= 4; i++) cdcc.set(ctx, `scene.objects[\"Leg ${i}\"].transform.scale`, [1, 1, 0.9])"}}
<- {"jsonrpc":"2.0","id":10,"result":{"result":null,"printed":""}}
-> {"jsonrpc":"2.0","id":11,"method":"render","params":{"document":"doc-61a880d3","compareWith":"render-df15c446"}}
<- {"jsonrpc":"2.0","id":11,"result":{"id":"render-336e209a","width":512,"height":512,"warnings":[],"cutAreaCount":3,"cutAreas":[{"object":{"ref":"@block(coredcc, dff4…) : coredcc.Object"},"name":"Top","area":0.2,"filled":true},{"object":{"ref":"@block(coredcc, e957…) : coredcc.Object"},"name":"Leg 1","area":0.09,"filled":true},{"object":{"ref":"@block(coredcc, 9845…) : coredcc.Object"},"name":"Leg 3","area":0.09,"filled":true}],"overlapCount":0,"overlaps":[],"png":"iVBORw0KGgoA…","changes":{"documentChanged":true,"same":false,"changedPixels":1200,"shadedPixels":138,"objects":[{"object":{"ref":"@block(coredcc, dff4…) : coredcc.Object"},"name":"Top"}],"faces":{"count":0,"first":[]},"png":"iVBORw0KGgoA…"}}}
```
`overlaps` is empty now. The second picture, in `changes`, marks the two squares in orange.

**Save, and end.** An undo and a redo show that the four edits of the script are one step.
```
-> {"jsonrpc":"2.0","id":12,"method":"path.get","params":{"document":"doc-61a880d3","path":"scene.objects[\"Leg 1\"].transform.scale"}}
<- {"jsonrpc":"2.0","id":12,"result":[1,1,0.9]}
-> {"jsonrpc":"2.0","id":13,"method":"undo","params":{"document":"doc-61a880d3"}}
<- {"jsonrpc":"2.0","id":13,"result":{"canUndo":true,"canRedo":true}}
-> {"jsonrpc":"2.0","id":14,"method":"redo","params":{"document":"doc-61a880d3"}}
<- {"jsonrpc":"2.0","id":14,"result":{"canUndo":true,"canRedo":false}}
-> {"jsonrpc":"2.0","id":15,"method":"document.save","params":{"document":"doc-61a880d3","path":"table.forge"}}
<- {"jsonrpc":"2.0","id":15,"result":{"path":"…\\table.forge","bytes":14654,"issues":{"total":0,"first":[]}}}
-> {"jsonrpc":"2.0","id":16,"method":"shutdown","params":{}}
<- {"jsonrpc":"2.0","id":16,"result":{"unsaved":false}}
```

## Methods
Every method with its parameters, how values are written, and what the errors mean: [Methods, values and errors](headless/methods.md).

**C++ plugins** add commands and nodes for procedural graphs while forgedcc runs. [Their guide](plugins.md) says how, and
[a page of its own](plugins/graph-nodes.md) is about the nodes.

## Scripts
Use a script to make a mesh from numbers, to read a whole mesh, or to do many edits as one step.
- forgedcc runs **`code`** as the body of a function. The answer has the function's return value in `result` and its `console` output in `printed`.
- **It is given:**
  - `ctx`, the document, which most functions take first;
  - `cdcc`, coredcc's library: `cdcc.run`, `cdcc.get`, `cdcc.set` and more;
  - `forgedcc`, the library for geometry: `forgedcc.box`, `forgedcc.makeComplex`, `forgedcc.extrude`, `forgedcc.cutHole`,
    `forgedcc.addFace`, `forgedcc.topology` and more. See [Geometry from scripts](scripting-geometry.md). It also says how to
    [bend, twist or smooth a mesh](scripting-geometry.md#bending-twisting-and-smoothing), with `forgedcc.cutBands` and `forgedcc.setPositions`.
- **`cdcc.run(ctx, id, inputs)` runs any command** that `catalog` lists, and returns its outputs. For some commands an input that isn't
  given has the value of an earlier run, unlike with `command.run`. For the defaults, add `{lastUsed: false}` as a fourth parameter.
  - Commands name their inputs differently, so look one up with `catalog` and `command` before its first use.
  - Where an input takes an object, a mesh or another block, give what `cdcc.get` returns for its path:
    `cdcc.run(ctx, 'ubertopo.complex.validate', {block: cdcc.get(ctx, 'complexes[0]')})`. `{path: …}` doesn't work in a script.
- **`cdcc.get(ctx, path)` and `cdcc.set(ctx, path, value)`** read and write one value, by the paths that `path.describe` explains.
- **Read the parts of a transform one by one:** `location`, `rotationEuler` and `scale`. `cdcc.get` of the whole `transform` gives only a reference.
- One undo takes back **everything a script did**. If the script throws, forgedcc leaves the document as it was before.
  - Undo doesn't cover everything a script can do, such as changing the active scene. If such a script fails, the document is loaded
    again, and `undoHistoryLost` in the error says that the undo history is gone.
- **Types are allowed but not checked.** `import`, `enum` and `await` don't work, and a script can't return a promise.
- **Declare variables** with `const` or `let`. Nothing is kept from one script to the next.
- **A script can't render.** Render between two scripts.
- **Results become JSON.** A Map is a list of pairs, a Set is a list, and what has no form in JSON is a text. `printedDropped` and
  `resultCut` say that something was too long.

**Example: a house.** A box with a window cut into its front wall, and a roof made from corners and faces.
```ts
const walls = forgedcc.box(ctx, [4, 3, 2.5], {name: 'Walls'})
const roof = forgedcc.makeComplex(ctx, {
  positions: [0, 0, 0,  4, 0, 0,  4, 3, 0,  0, 3, 0,  0, 1.5, 1,  4, 1.5, 1],
  loops: [0, 3, 2, 1,  0, 1, 5, 4,  2, 3, 4, 5,  1, 2, 5,  3, 0, 4],
  loopSizes: [4, 4, 4, 3, 3],
}, {name: 'Roof', location: [0, 0, 2.5]})
// A box's faces are bottom, top, front, back, left, right.
forgedcc.cutHole(ctx, 'Walls', walls.faceKeys()[2], [1, 0, 1,  2, 0, 1,  2, 0, 2,  1, 0, 2])
return {walls: walls.object, roof: roof.object}
```
The result is `{"walls": {"ref": "…"}, "roof": {"ref": "…"}}`.

**Example: find what isn't closed.** An edge with only one face is an open border, so a mesh that has one isn't a solid.
```ts
const open = {}
const count = cdcc.get(ctx, 'complexes.length')
for (let i = 0; i < count; i++) {
  const name = cdcc.get(ctx, `complexes[${i}].name`)
  const found = cdcc.run(ctx, 'ubertopo.complex.validate', {block: cdcc.get(ctx, `complexes[${i}]`)})
  if (found.openEdgeCount > 0) open[name] = found.openLoops.map((loop) => loop.vertKeys)
}
return open
```
After the first example the result has one loop for `Walls`, the four corners of the window, because the walls have no thickness.
A loop can be the outside of a sheet too. If it is a hole, `forgedcc.addFace(ctx, 'Walls', open.Walls[0])` closes it.

**To make another scene active,** take its ref from `document.summary` and run `cdcc.setScene(ctx, new cdcc.Ref("@block(…) : coredcc.Scene"))`.
Undo doesn't take that back.

## Looking inside a model, and checking an edit
**Cutting** leaves out part of the scene for one picture. The document doesn't change.
- `{"side": "front", "at": 1.5}` cuts at 1.5 on the axis that `front` looks along (y), and leaves out what is in front of it. `views` is
  not set by it, so give `["front"]` too to look straight at the cut.
- `{"point": …, "normal": …}` is any other plane. What the normal points to is left out.
- **`cutAreas`** gives the area of each object's cut face. `filled: false` means that the object has no cut face there. Either it isn't a
  closed solid, and a warning says so, or the plane goes only through its open rooms and through walls without thickness.
  An object isn't listed when the cut goes through more copies than it can cut (20,480), and some of its copies are left out. A warning says so.
- **A room inside thick walls** can come out filled, as if it were solid, until it is marked as empty. The command
  `ubertopo.complex.setOccupancyAt` does that: its `object` is the object with the room, its `point` any point in the room, in world coordinates,
  and its `value` is `EMPTY`.
  - [Rendering](rendering/views.md#cutting) has more about it, under "Rooms that stay open". <!-- not in the guide tool -->
- **`overlaps`** gives the area where the cut faces of two objects lie on each other. An empty list means that nothing overlaps in this
  plane. It says nothing about other planes. An object that is listed with itself has copies that overlap.

**Hiding and isolating** take a list of objects, each a `{"ref"}` or a `{"path"}`.
- The children of an object aren't included.
- The picture is framed around what is left, so `isolate` also gives a close look at one object.

**Comparing** shows what an edit did:
1. Render, and keep the `id`.
2. Edit.
3. Render with `{"compareWith": id}`. It draws the same picture again: the same camera, size, cut, and hidden or isolated objects.

What `changes` says:
- **It covers only what this picture shows.** A part that is hidden behind another in it isn't listed, also if it was added or deleted.
- `same`: no shape changed in the picture. `changedPixels` counts the pixels where one did.
- `shadedPixels`: pixels where only the color changed. For example, **a material change** gives `same: true` with `shadedPixels` above 0.
  - **Compare `inspect` pictures,** or give the first render `"bouncedLight": false`. With bounced light, moving one object changes the
    color of most of a room a little.
- `documentChanged`: something in the document changed, seen or not. When `documentChanged` and `same` are true and
  `shadedPixels` is 0, the picture does not show the edit. The edited thing may be cut away, hidden, behind something, outside the picture or very small. Look from another side. Changing the
  selection counts too. It is null if forgedcc could not tell.
- `objects`: what is seen at the changed pixels, before or after.
- `faces`: how many of their faces are seen there, and the first 100, each as a ref. A generated building's face says what it is: read
  `class` under its path.
- `png`, a second picture: the new one with the changes marked, orange for shape and blue for color. With `path` it is a second file,
  named `<name>-changes.png`.
- Neither picture is given when no pixel differs.

**Commands that check geometry** answer without a picture. `catalog` with `command` describes each in full.
- `ubertopo.complex.validate` lists the faults of a complex, such as faces that cross, each with the key of the face. Edits check only what
  they touch, so run it after building or editing.
  - **It accepts a mesh that isn't closed.** `openEdgeCount` is 0 for a closed one. `openLoops` has the corners of each hole, or of the outside of a
    sheet, and `ubertopo.complex.addFace` closes a hole with them as `keys`.
  - **Sheets can have [permission to cross](scripting-geometry.md#sheets-that-cross),** such as leaves. Those pairs aren't faults: they are in `crossings`, up to
    256, and `crossingsMore` is true if there are more. More pairs than you meant are a mistake that no edit refuses.
  - `crossingFaces` counts the faces with the permission, and `crossingUnused` those of them that bound a solid, where it does nothing.
  - `crossingsJoined` has the pairs that edges join to each other. If the mesh is meant to enclose something, read `crossingsJoinedNote`.
  - **It looks at one mesh only,** so it doesn't notice two objects that run into each other.
- `ubertopo.complex.overlaps` finds objects that run into each other: in the whole scene, or `objects` against the scene. Run it after placing or moving
  parts.
  - **Parts that only touch don't overlap,** such as a chair that stands on a floor. `clearance` gives `MEETING` for both.
  - Each pair in `overlaps` has a `point` in both objects and `ballDiameter`, the widest ball that fits in both: how thick the shared part is, not how
    far to move one.
  - **Read `notes`,** also when nothing overlaps: they name open meshes, which aren't compared, and closed rooms taken as empty. Pairs in `undecided`
    have no answer.
  - For round parts in round holes raise `tolerance`: their flat facets overlap a little.
- `ubertopo.generated.overlaps` lists parts of [generated objects](scripting/procedural-graphs.md#generated-objects) that stand in each other, such as a lamp in a
  drive, in all objects of the scene and within each. The command above doesn't look at those. Run it after changing a graph or one of its tables.
  - `command.run` runs the changed graphs first. In a script call `forgedcc.generatedOverlaps(ctx)`, which does that too.
  - **Read `notCompared` first.** It has the objects that weren't compared and why, such as an error in their graph. If it isn't empty, the list isn't complete.
  - **You decide what is a mistake.** `groups` also has overlaps that are meant, such as posts in the ground. Each group is two tables of parts, with
    the materials that are crossed. Those in which few of a table's parts overlap come first (`partsB` 1 of `allPartsB` 6), and most mistakes are there.
    To see what an edit did, compare the groups with those from before it.
  - `pairs` names some of the parts by the keys of their table rows, with a `point` to look at.
  - **It can't find** gaps, missing parts, parts that stand in the air or only touch, wires, or a generated part in an object that isn't generated.
- `ubertopo.complex.contentHash` gives a text that changes when anything stored in the complex does. It isn't a test for equal shapes.
- `ubertopo.complex.thickness`, `thicknessAt` and `clearance` measure walls and gaps. An output that has no value is null: a
  solid block has no wall, so its `min` is null and `wallCount` is 0. In a script the output is missing instead.

**Which ids can be compared:**
- The 4 renders used last are kept. An older one gives `NotFound`.
- They are lost when another document is opened, when forgedcc's process was started again, and when a failed script made the document
  load again.
- A picture of several views has no id.
- The scene that was active at the earlier render has to be active.

## Light and materials
`studio` pictures use the scene's lights, each in its real unit, and a camera's exposure. `inspect` ignores both. In a scene without lights,
`studio` has a plain light of its own: a sun from the front left and an even grey sky.

**Example: daylight.** A sun, a blue sky, and a camera whose exposure fits them.
```ts
const run = (id, inputs) => cdcc.run(ctx, id, inputs, {lastUsed: false})
const at = (name) => `scene.objects["${name}"].data`
const sun = run('render.light.newObject', {name: 'Sun', kind: 'sun', location: [-4, -8, 9]}).object
run('render.lookAt', {object: sun, target: [2, 1.5, 0]})
run('render.light.newObject', {name: 'Sky', kind: 'environment'})
cdcc.set(ctx, at('Sky') + '.color', [0.35, 0.6, 1])
cdcc.set(ctx, at('Sky') + '.luminance', 12000)
const camera = run('render.camera.newObject', {name: 'Camera', location: [-4, -7, 3]}).object
run('render.lookAt', {object: camera, target: [2, 1.5, 1.2]})
cdcc.set(ctx, at('Camera') + '.exposure', 14)
run('render.scene.setCamera', {camera})
```
Then render with `{"views": ["camera"], "preset": "studio", "samples": 64}`.

- forgedcc paints the background in the sky's color. The sky is grey if you give it no color. There is no ground until you make one, such as a wide, thin box.
- The view `camera` uses **the camera's exposure**. In `studio`, every view uses it. Without a camera it is 15, for which a sun and a sky
  with their first values look a little dark. `ev100` gives another: one step less makes the picture twice as bright.
  `render.scene.setCamera` chooses between several cameras.
- **A picture that isn't square** takes `width` and `height` in place of `size`. A camera has no aspect of its own: its field of view is the
  vertical one, and the width follows. In [the viewer](viewer.md), a `camera` render gives the window its shape.
- **Soft shadows** need samples and a light with a size: a sun's `angle` (0.0093 for the real one), a point light's or a spot's `radius`, or an area light.
- **Angles are in radians,** also a camera's `fieldOfView`.
- forgedcc computes **light that bounces** between surfaces. Light from the sky falls only on surfaces that the sky can reach. A room that no light reaches is really dark: give it a lamp.
  - It takes about a second for each new picture of a furnished house, and for each view. `"bouncedLight": false` leaves it out, for a quick look.
  - Dim rooms lit only through a window have soft blotches on their walls. For the final picture, give `"rays": 128`: a new picture of a
    furnished room at 768 pixels then takes 2.4 seconds in place of 0.9 on a graphics card.
  - Mirrors show one color, not the room.
  - [Bounced light](rendering/bounced-light.md) has times and limits. <!-- not in the guide tool -->
- **Rooms by day** need a lower exposure than the outside: about 10 with the sky of the example, where the outside has 14.
- **Rooms by lamplight** make the best pictures of an inside. Without a sun, a point light below the ceiling with its first 1 000 candela and an
  exposure of about 6 suit a large room.
- **What `samples` costs:** on a graphics card almost nothing. The software adapter takes 5 to 30 seconds for 64 samples at 768 pixels, the
  most inside a furnished room. At 2048 that can take over 2 minutes, longer than a request may take, so use 8 to 16 there.
- **Materials:** `render.material.new` makes one, and `render.material.assign` gives it to an object or to a mesh. Colors are linear, so 0.2 is a
  medium grey and brick red is about `[0.4, 0.06, 0.04]`. Nothing is transparent: for a window, leave the opening empty.
  - **A mesh can name its parts,** such as `brick` and `glass`. Each is drawn with the material assigned to the object with that `name`, or else with the
    document's only material called so, or else with the object's single material. `document.summary` lists the names and what they mean. Meshes made
    with forgedcc's commands have no names yet, so leave out `name` for them.
  - [Several materials in one object](materials.md) has the whole rule and the warnings. <!-- not in the guide tool -->

## Limits
- **There is no sandbox.** A script can do anything that the user who started forgedcc can do, with files and the network too. Run only
  scripts you would run yourself.
- **Only the program that started it can use it.** Nothing listens on a port. <!-- not in the guide tool -->
- A restart of forgedcc's process clears **the undo history**.
- After each change, forgedcc **saves the whole document** to memory. A restart loads that copy. For a few boxes that takes a few
  milliseconds. What didn't change is taken from the last save, so with 4,000 boxes, or with a mesh of 90,000 faces, moving one object
  costs about a quarter of a second. Changing that mesh itself costs about 0.4 seconds, and making 4,000 boxes 0.9 seconds. The answer comes
  first, so it is the next request that waits. Many small edits of a large document are faster in one script.
- **That copy is also kept in memory,** up to three times: in both of forgedcc's processes, and once more for the parts that are reused.
- **The very first render on a machine is slow:** 6 to 8 seconds, more when the machine is busy. What it compiles is kept on disk,
  so the first render of a later session takes 0.6 seconds on the software adapter and about 1.1 on a
  graphics card. A look not drawn before (a new environment, say) can add up to 3 seconds. Later renders of a small scene take 0.1 to 0.25 seconds at 768 pixels.
  - [Rendering](rendering.md) says where on the disk that is. <!-- not in the guide tool -->
- **A new `studio` picture of a furnished house** takes about 1 second more at 512 pixels, and 2.0 to 2.7 at 1024 by 768, for each view: light
  is gathered on the processor. An unchanged picture is quick again.
- **`cutAreas` and `overlaps` list at most 200 each,** those with the largest areas. `cutAreaCount` and `overlapCount` are the numbers
  of all of them.
- **Scenes with thousands of objects draw faster on a graphics card.** Start forgedcc with `FORGEDCC_ADAPTER=hardware`: with 4,000 boxes
  a second picture took about 0.25 seconds on an RTX 5050, against 0.4 to 0.6 on the software adapter. A cut through all of them took 0.6 to 0.7
  seconds, against 1.0 to 1.2, and forgedcc's process then used about 1.9 GB of memory on either. The pixels can differ slightly between the two.
- **Relative image paths of a material** start at the folder of the document's file, so save the document first. An environment light's
  image needs an absolute path.
