# Methods, values and errors of the headless mode

What a program can send to [the headless mode](../headless.md), and what comes back. The [MCP server](../mcp.md) has the same methods as tools.

## Methods
All but `info`, `cancel`, `shutdown`, `document.new`, `document.open` and those for plugins also need `document`. A parameter with a `?` can be left out.

### The session
- **`info`** describes the session: `protocol`, `versions`, `addon`, `adapter`, `log`, `timeLimit`, and `document` with its id, its
  file and whether it has `unsaved` changes (null when none is open).
- **`shutdown`** ends the session. Unsaved changes are lost. The result's `unsaved` says whether there were any.

- **`cancel`** (`id`) takes back a request that waits, or whose plugin is still being compiled. That request fails with the status `Cancelled`.
  One that already runs in forgedcc can't be stopped. forgedcc answers `cancel` immediately. The answer says whether the request was `cancelled`, and gives the `reason` when it was not. <!-- not in the guide tool -->

### Documents
- **`document.new`** (`discard?`) makes a document with an empty scene, in place of the open one.
- **`document.open`** (`path`, `discard?`) opens a file in place of the open document. If that fails, the open document stays.
  - The result has `document`, `path`, the number of `blocks`, and what the load could not read: `missingTypes`, `missingBlocks`
    and `issues`.
  - `missingNodeTypes` lists the types of nodes in graphs that forgedcc doesn't have now: for each the `type`, how many `nodes` have it, and the names of
    up to 10 `graphs`. A type such as `proc.plugin.mytools.fin` is from a C++ plugin. Load that plugin, and the graphs work again.
- Both refuse while the open document has unsaved changes. `discard: true` drops them.
- **`document.save`** (`path?`) saves to the document's file, or to `path`, which then becomes its file. An existing file is
  replaced. Nothing else ever writes the document's file.
- **`document.summary`** (`list?`, `from?`, `limit?`) lists what is in the document:

  | List | What each item has |
  |---|---|
  | `scenes` | `path`, `ref`, `name`, and whether it is `active` |
  | `objects` (of the active scene) | `path`, `ref`, `name`, `type`, `parent`, `position`, `bounds`, `data`, `hidden`. Positions and bounds are in world space. If it shows copies of meshes, such as the wires and insulators of a power line, `instances` is their number. If its parts have names, `materials`: for each `name` the `material`, and `from`, how it was found; or `materialsError` |
  | `complexes` | `path`, `ref`, `name`, the counts `verts`, `edges` and `faces`, and `bounds` in its own coordinates |
  | `graphs` | `path`, `ref`, `name`, and how many `nodes` it has. These are procedural graphs, such as one that makes a building |
  | `generated` | `path`, `ref`, `name`, `graph`, `output`, `state`, `error`, `materials`, `wires`, `bodyCopies`, `kindsWithRooms`. `warnings` is there if the graph has values or links that its nodes don't use. Such a block shows what a graph makes. `wires` and `bodyCopies` say how many copies it shows of each. `kindsWithRooms` says how many more kinds of bodies would be copies if the graph said that they are solid |
  | `materials` | `path`, `ref`, `name`, `baseColor`, `metallic`, `roughness`, `network` |
  | `lights` | `path`, `ref`, `name`, `kind`, `color` |
  | `cameras` | `path`, `ref`, `name`, `projection`, `fieldOfView` |

  - Each list has a `count`, and at most as many `items` as `limit` says. For the next ones, ask for that list alone:
    `{"list": "objects", "from": 200}`.
  - `limit` is 200 if you don't give it. <!-- not in the guide tool -->
  - The bounds of a complex don't have the location of its object in them. For where something is in the scene, take the bounds of the object.
  - The graphs that have changed run first, so the bounds and states are those of now.
  - `warnings` is there if objects aren't drawn because their graph has an error or is missing, or if a graph has an error in an
    output that no object shows. It comes with the lists `objects` and `generated`.
  - `path` goes by index, so it holds until something is added to or removed from that list. `ref` always holds.

### Commands
- **`catalog`** (`match?` or `command?`) lists the commands. `match` gives those that have all its words in their id, name or
  description. `command` gives one command in full, with its inputs and outputs, their types and defaults.
  - **To delete an object,** run `core.object.delete` with a list of `objects`. Its mesh stays in the document: `core.block.delete`, with the mesh as
    `block`, deletes that. Do it after the object, or the object is left without one.
- **`command.run`** (`id`, `inputs?`) runs a command as one undo step and returns its outputs. A command that says it changed
  nothing adds no step. An input that isn't given has its default, never the value of an earlier run.
  - Before `ubertopo.generated.overlaps` it runs the graphs that have changed, so that the command compares what they make now.

### Paths
A path names a value in the document: `scene.name`, `scene.objects["Table"].transform.location`, `complexes[0].name`.
- **`path.get`** (`path`) reads a value.
- **`path.describe`** (`path`) describes the value at the path. It returns the value's kind, range, unit and default. For a struct or a
  pointer it also lists the members (of the struct, or of the pointed-to value), and for a collection the first 100 items. Use it to find out which paths there are.
- **`path.set`** (`path`, `value`) writes a value as one undo step. Its result is null. The `weight` of a mesh's face and the `co` of its vertex add no
  step if they have the value already.
- **Lists:** `list[1]` is one item and `list[1].x` a value in it. The commands `core.list.insert` (`path`, `index?`, `from?`), `core.list.remove`
  (`path`, `index`) and `core.list.move` (`path`, `from`, `to`) change how many items there are and their order.

### Undo
- **`undo`** and **`redo`** take or repeat one step and return `canUndo` and `canRedo`. A command, a `path.set` and a script are one
  step each.
  - Some commands add no step when they find nothing to do, such as `ubertopo.complex.triangulate` on a mesh of triangles. What could be redone
    still can be. A script that ran only such commands is no step either.

### Scripts
- **`script.run`** (`code`) runs TypeScript. See [Scripts](../headless.md#scripts).

### C++ plugins
- **`plugin.load`**, **`plugin.list`**, **`plugin.remove`** and **`plugin.info`** are for commands and nodes for graphs that are written in C++ and
  added while forgedcc runs. See [C++ plugins](../plugins.md) and [Nodes for graphs](../plugins/graph-nodes.md).

### Pictures
**`render`** draws the active scene. See [Looking inside a model](../headless.md#looking-inside-a-model-and-checking-an-edit) for how to use it.

| Parameter | Meaning |
|---|---|
| `views?` | A list of `iso` (the default), `front`, `back`, `left`, `right`, `top`, `bottom`. Several make one picture with a tile for each. `camera` is the scene's own camera, and works only alone |
| `eye?`, `target?` | Together, in place of `views`: a perspective camera of your own at `eye` that looks at `target`, `[x, y, z]` with z up |
| `fov?` | With `eye`: the vertical field of view in radians, 0.8 by default |
| `width?`, `height?` | Together, in place of `size`: 16 to 2048 each |
| `ev100?` | The exposure. Left out: the scene camera's for `studio` and the view `camera`, else 15 |
| `pointShadowSize?` | Of point lights' and spots' shadow maps: 128 to 2048, 512 by default. 2048 can take over a gigabyte of GPU memory |
| `size?` | The width and height of each view in pixels: 16 to 2048, 768 by default. Several views together may be 4096 wide |
| `preset?` | `inspect` (the default) shows shapes in even light, with lines at the edges. `studio` uses the scene's lights, or a plain light if it has none, and light bounces between surfaces. See [Light and materials](../headless.md#light-and-materials) |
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
forgedcc starts a new process. **The new process restores the document to its state after the last successful request. The undo history is lost.** The
document keeps the same id. The `status` says which of two things happened:
- `Ended`: the process ended during this request, because it crashed or ran out of time. Don't send the same request again
  unchanged. For a render that took too long, ask for a smaller size or fewer views. If a request needs more time, forgedcc has to be
  started with a longer `--time-limit`.
- `NotRun`: something happened before this request that you have to know first, such as an earlier end of the process, so it was not
  run. Check that it still fits, and send it again.

C++ plugins are loaded again. The error or a `NotRun` says which. If one of their nodes made the process end, every request that shows the document
ends it again: see [When a node crashes](../plugins/graph-nodes.md#when-a-node-crashes).

If the process ends three times without a successful request in between, the session is over. <!-- not in the guide tool -->
