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
- **One document is open at a time.** `document.new` and `document.open` give an id, and every request about the document
  names it as `document`.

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

**Find a command and run it.** The first try has a misspelled input, and the error suggests the right name.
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

**Shorten the legs, and draw the same picture again.**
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
All but `info`, `cancel`, `shutdown`, `document.new`, `document.open` and those for plugins also need `document`. A parameter with a `?` can be left out.

### The session
- **`info`** describes the session: `protocol`, `versions`, `addon`, `adapter`, `log`, `timeLimit`, and `document` with its id, its
  file and whether it has `unsaved` changes (null when none is open).
- **`shutdown`** ends the session. Unsaved changes are lost. The result's `unsaved` says whether there were any.

- **`cancel`** (`id`) takes back a request that waits, or whose plugin is still being compiled. That request fails with the status `Cancelled`.
  One that already runs in forgedcc can't be stopped. The answer comes at once: `cancelled`, and if not, the `reason`. <!-- not in the guide tool -->

### Documents
- **`document.new`** (`discard?`) makes a document with an empty scene, in place of the open one.
- **`document.open`** (`path`, `discard?`) opens a file in place of the open document. If that fails, the open document stays.
  - The result has `document`, `path`, the number of `blocks`, and what the load could not read: `missingTypes`, `missingBlocks`
    and `issues`.
- Both refuse while the open document has unsaved changes. `discard: true` drops them.
- **`document.save`** (`path?`) saves to the document's file, or to `path`, which then becomes its file. An existing file is
  replaced. Nothing else ever writes the document's file.
- **`document.summary`** (`list?`, `from?`, `limit?`) lists what is in the document:

  | List | What each item has |
  |---|---|
  | `scenes` | `path`, `ref`, `name`, and whether it is `active` |
  | `objects` (of the active scene) | `path`, `ref`, `name`, `type`, `parent`, `position`, `bounds`, `data`, `hidden`. Positions and bounds are in world space. If it shows copies of meshes, such as the wires of a power line, `instances` is their number. If its parts have names, `materials`: for each `name` the `material`, and `from`, how it was found; or `materialsError` |
  | `complexes` | `path`, `ref`, `name`, the counts `verts`, `edges` and `faces`, and `bounds` in its own coordinates |
  | `graphs` | `path`, `ref`, `name`, and how many `nodes` it has. These are procedural graphs, such as one that makes a building |
  | `generated` | `path`, `ref`, `name`, `graph`, `output`, `state`, `error`, `materials`, `wires`. Such a block shows what a graph makes |
  | `materials` | `path`, `ref`, `name`, `baseColor`, `metallic`, `roughness`, `network` |
  | `lights` | `path`, `ref`, `name`, `kind`, `color` |
  | `cameras` | `path`, `ref`, `name`, `projection`, `fieldOfView` |

  - Each list has a `count`, and at most as many `items` as `limit` says. For the next ones, ask for that list alone:
    `{"list": "objects", "from": 200}`.
  - `limit` is 200 if you don't give it. <!-- not in the guide tool -->
  - The bounds of a complex don't have the location of its object in them. For where something is in the scene, take the bounds of the object.
  - The graphs that have changed run first, so the bounds and states are those of now.
  - `warnings` is there if objects aren't drawn because their graph failed or is missing. It comes with the lists `objects` and
    `generated`.
  - `path` goes by index, so it holds until something is added to or removed from that list. `ref` always holds.

### Commands
- **`catalog`** (`match?` or `command?`) lists the commands. `match` gives those that have all its words in their id, name or
  description. `command` gives one command in full, with its inputs and outputs, their types and defaults.
  - **To delete an object,** run `core.object.delete` with a list of `objects`. Its mesh stays in the document: `core.block.delete`, with the mesh as
    `block`, deletes that. Do it after the object, or the object is left without one.
- **`command.run`** (`id`, `inputs?`) runs a command as one undo step and returns its outputs. An input that isn't given has its
  default, never the value of an earlier run.

### Paths
A path names a value in the document: `scene.name`, `scene.objects["Table"].transform.location`, `complexes[0].name`.
- **`path.get`** (`path`) reads a value.
- **`path.describe`** (`path`) says what is there: its kind, range, unit and default, the members of a struct or of what a pointer
  points to, and the first 100 items of a collection. Use it to find out which paths there are.
- **`path.set`** (`path`, `value`) writes a value as one undo step. Its result is null.

### Undo
- **`undo`** and **`redo`** take or repeat one step and return `canUndo` and `canRedo`. A command, a `path.set` and a script are one
  step each.

### Scripts
- **`script.run`** (`code`) runs TypeScript. See [Scripts](#scripts-1).

### C++ plugins
- **`plugin.load`**, **`plugin.list`**, **`plugin.remove`** and **`plugin.info`** add commands written in C++ while forgedcc runs, for what no
  command offers. See [C++ plugins](plugins.md).

### Pictures
**`render`** draws the active scene. See [Looking inside a model](#looking-inside-a-model-and-checking-an-edit) for how to use it.

| Parameter | Meaning |
|---|---|
| `views?` | A list of `iso` (the default), `front`, `back`, `left`, `right`, `top`, `bottom`. Several make one picture with a tile for each. `camera` is the scene's own camera, and works only alone |
| `size?` | The width and height of each view in pixels: 16 to 2048, 768 by default. Several views together may be 4096 wide |
| `preset?` | `inspect` (the default) shows shapes in even light, with lines at the edges. `studio` uses the scene's lights, or a plain light if it has none, and light bounces between surfaces. See [Light and materials](#light-and-materials) |
| `samples?` | For `studio`: how many frames are averaged into the picture, 1 to 256, 1 by default. 64 gives soft shadows to lights with a size, and smooth edges |
| `bouncedLight?` | For `studio`: whether light bounces between surfaces, and the sky lights only what it reaches. True by default |
| `rays?` | For bounced light: the rays from each point where light is gathered, 4 to 256, 32 by default. 128 make the blotches in dim rooms fainter, and take almost three times as long |
| `sunShadowSplit?` | The sun's shadow map: `auto`, the default, splits it in four on wide ground. For an animation give `always` or `never` |
| `cut?` | Cuts the scene by a plane: `{"side": "front", "at": 1.5}`, or `{"point": [x, y, z], "normal": [x, y, z]}` |
| `hide?` | Objects to leave out |
| `isolate?` | The only objects to draw |
| `compareWith?` | The id of an earlier render, to draw again. Only `path` can be given with it |
| `path?` | A `.png` file to write, instead of getting the picture in the answer |

The result:
- `png`: the picture as base64. With `path`, the file's full `path` instead. <!-- not in the guide tool -->
- `id`, to compare a later render with. A picture of several views has `tiles` instead, which say where each view is.
- `width`, `height`, and `warnings`, which are worth reading: they say what the renderer could not draw as asked. Some
  suggest a setting that only a build's own code can use, such as `backFaces`.
- `cutAreas` and `overlaps`, with `cut`, and how many there are of each in `cutAreaCount` and `overlapCount`.
- `changes`, with `compareWith`.

## Values
- Numbers, texts, booleans, lists and structs are plain JSON. A value that is absent is null.
- **An object or other block is `{"ref": "@block(…) : coredcc.Object"}`.** Where a method takes one, `{"path": "scene.objects[0]"}`
  works too, but not inside a script.
  - A ref names the same thing for as long as the document lives, also after a restart or in the saved file.
  - A ref can't be used as a path, or as the start of one. For the ref of a face, edge or vertex, `forgedcc.elementPath(ctx, "<ref>")` in a script gives
    the path.
  - The type after ` : ` can differ for one and the same object. To compare two refs, compare what is before it.
- **Two objects may have the same name.** A path with a name then gives the first. Use refs, or paths by index.
- **Bytes are `{"hex": "…"}`.** The ids of vertices, edges and faces are 16 bytes each, so every 32 digits are one key.
- **An enum is its key,** and flags are a list of keys. In a script, `cdcc.get` and `cdcc.run` give an enum as its number, and take the key
  as well as the number. `path.describe` and `catalog` list both.
- **Whole numbers past 2^53, infinities and NaN come back as texts.** To write one, use a script.
- **A struct with a single field named `ref`, `path`, `hex` or `struct`** is written `{"struct": {"path": "…"}}`, so that it isn't taken for
  one of the above.

## Errors
### Codes
An error has a `code`, a `message` that says what is wrong, and mostly `data` with a `status`.

| Code | What it means | What to do |
|---|---|---|
| -32700 | The line isn't valid JSON | Correct the client. The answer's `id` is null |
| -32600 | It is JSON but not a request, or it is a batch or too long | Correct the client |
| -32601 | There is no such method | The message lists the methods |
| -32602 | A parameter is missing, unknown or of the wrong kind | The message names it |
| -32000 | forgedcc refused the request | See [Refused requests](#refused-requests) |
| -32002 | forgedcc's process ended and was started again | See [When forgedcc's process ends](#when-forgedccs-process-ends) |
| -32001 | The session is over | Start a new one, and open the last saved file |
| -32603 | A mistake in forgedcc | Report it, with the log file |

### Refused requests
The message says why, often with a suggestion, and the document is unchanged. The `status` is the kind of refusal. These are the common ones:
- `NotFound`: no such command, input, path, file, document or kept render.
- `InvalidArgument`, `TypeMismatch`, `OutOfRange`: a value that doesn't fit.
- `FailedPrecondition`: not possible now, such as opening a file while there are unsaved changes.
- `ScriptThrew`: the script itself threw. Errors from a script also have `line`, `column` and `printed`.
- `Unsupported`: not in this build, such as rendering in a build without the renderer.

### When forgedcc's process ends
It is started again. **The document is then back at its state after the last successful request, and its undo history is gone.** The
document's id still holds. The `status` says which of two things happened:
- `Ended`: the process ended during this request, because it crashed or ran out of time. Don't send the same request again
  unchanged. For a render that took too long, ask for a smaller size or fewer views. If a request needs more time, forgedcc has to be
  started with a longer `--time-limit`.
- `NotRun`: something happened before this request that you have to know first, such as an earlier end of the process, so it was not
  run. Check that it still fits, and send it again.

C++ plugins are loaded again. The error or a `NotRun` says which.

If the process ends three times without a successful request in between, the session is over. <!-- not in the guide tool -->

## Scripts
Use a script to make a mesh from numbers, to read a whole mesh, or to do many edits as one step.
- **`code` is the body of a function.** What it returns is `result`, and what it prints with `console` is `printed`.
- **It is given:**
  - `ctx`, the document, which most functions take first;
  - `cdcc`, coredcc's library: `cdcc.run`, `cdcc.get`, `cdcc.set` and more;
  - `forgedcc`, the library for geometry: `forgedcc.box`, `forgedcc.makeComplex`, `forgedcc.extrude`, `forgedcc.cutHole`,
    `forgedcc.addFace`, `forgedcc.topology` and more. See [Geometry from scripts](scripting-geometry.md).
- **`cdcc.run(ctx, id, inputs)` runs any command** that `catalog` lists, and returns its outputs. For some commands an input that isn't
  given has the value of an earlier run, unlike with `command.run`. For the defaults, add `{lastUsed: false}` as a fourth parameter.
  - Commands name their inputs differently, so look one up with `catalog` and `command` before its first use.
  - Where an input takes an object, a mesh or another block, give what `cdcc.get` returns for its path:
    `cdcc.run(ctx, 'ubertopo.complex.validate', {block: cdcc.get(ctx, 'complexes[0]')})`. `{path: …}` doesn't work in a script.
- **`cdcc.get(ctx, path)` and `cdcc.set(ctx, path, value)`** read and write one value, by the paths that `path.describe` explains.
- **Read the parts of a transform one by one:** `location`, `rotationEuler` and `scale`. `cdcc.get` of the whole `transform` gives only a reference.
- **A script is one undo step.** If it throws, the document is as it was before.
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
  An object isn't listed when the cut goes through more copies than it can cut (16,384), and some of its copies are left out. A warning says so.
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
- `shadedPixels`: pixels where only the color changed. **After a change of a material `same` is true** and this is above 0.
  - **Compare `inspect` pictures,** or give the first render `"bouncedLight": false`. With bounced light, moving one object changes the
    color of most of a room a little.
- `documentChanged`: something in the document changed, seen or not. **If it is true, `same` is true and `shadedPixels` is 0, the edit
  is not in this picture:** it is cut away, hidden, behind something, outside the picture or very small. Look from another side. Changing the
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
  - **It looks at one mesh only,** so it doesn't notice two objects that run into each other.
- `ubertopo.complex.overlaps` finds objects that run into each other: in the whole scene, or `objects` against the scene. Run it after placing or moving
  parts.
  - **Parts that only touch don't overlap,** such as a chair that stands on a floor. `clearance` gives `MEETING` for both.
  - Each pair in `overlaps` has a `point` in both objects and `ballDiameter`, the widest ball that fits in both: how thick the shared part is, not how
    far to move one.
  - **Read `notes`,** also when nothing overlaps: they name open meshes, which aren't compared, and closed rooms taken as empty. Pairs in `undecided`
    have no answer.
  - For round parts in round holes raise `tolerance`: their flat facets overlap a little.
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

- **The sky's color is also the background.** Without a color it is grey. There is no ground until you make one, such as a wide, thin box.
- **Only the view `camera` uses a camera's exposure.** The other views have 15, for which a sun and a sky with their first values look a little
  dark. One step less makes the picture twice as bright. `render.scene.setCamera` chooses between several cameras.
- **Soft shadows** need samples and a light with a size: a sun's `angle` (0.0093 for the real one), a point light's or a spot's `radius`, or an area light.
- **Angles are in radians,** also a camera's `fieldOfView`.
- **Light bounces between surfaces,** and the sky lights only what it reaches. A room that no light reaches is really dark: give it a lamp.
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
- **The undo history is lost** when forgedcc's process has to be started again.
- **Each change costs a save of the whole document** to memory, which is what a restart goes back to. For a few boxes that takes a few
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
