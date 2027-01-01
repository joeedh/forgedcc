# Headless mode with a remote protocol

State: draft 2 was pressure-tested, and **the owner approved it on 2026-12-23**. All stages are built; the PR is still to be opened.
The guide is [docs/headless.md](../headless.md). Draft 3, the same day, adds cutting, hiding and comparing to stage 3, and a fix to the renderer's cut code. That part was checked by
another agent, and **the owner approved it on 2026-12-23**.
The owner's request, 2026-12-23: "we will start with a simple headless mode with a remote protocol to drive it (this will
eventually become an mcp server)". Strategy §10. The owner also asked to look at Blender's MCP server for ideas.

## What it is
- One command starts forgedcc without a window: `node tools/headless.mjs`.
- Another program sends it requests on stdin and reads answers from stdout: open a document, run commands and scripts,
  read values, undo, render, save.
- Not in this version: an MCP server, model calls, modeling tasks, scoring, several documents or clients at once, a network
  socket, and driving a document that is open in a window.

## Decisions
- **Clients can run scripts** (the owner, 2026-12-23).
- **Clients can cut the scene, hide and isolate objects, and compare two renders** (the owner, 2026-12-23; coredcc's session
  suggested it).
- **Clients will also be able to invoke C++ plugins** once that system exists (the owner, the same day; strategy §10, "C++
  plugins"). This plan builds nothing for C++ plugins; the section "Later: C++ plugins" lists the requirements that plugins put on this design.

## The protocol
**JSON-RPC 2.0 over stdin and stdout, one message a line.** MCP's stdio transport frames its messages the same way
(specification of 2026-07-28).

- Requests run one at a time, in the order they arrive. Batches and lines over 16 MB are refused.
- stdout carries only protocol messages.

| Method | Parameters | Result |
|---|---|---|
| `info` | | versions and commits, the open document and its file, unsaved changes, the render adapter, the log file |
| `document.new` | `discard` | the document's id |
| `document.open` | `path`, `discard` | the document's id; what the load reports: missing types, issues |
| `document.save` | `path`: the open file by default | bytes written, issues |
| `document.summary` | | scenes and which is active; its objects: name, type, parent, position, data; complexes with counts and bounds; materials, lights, cameras; a ref for each |
| `catalog` | `match`, or `command` for one in full | command ids with their descriptions, or one full `apiCatalog` entry |
| `command.run` | `id`, `inputs` | the command's outputs |
| `path.get` | `path` | the value |
| `path.describe` | `path` | its kind, range and unit; for a struct or a collection, what is in it |
| `path.set` | `path`, `value` | |
| `undo`, `redo` | | what can be undone and redone now |
| `script.run` | `code` | what the script returned, and what it printed |
| `render` | `views`, `size` (768 by default), `preset`, `cut`, `hide`, `isolate`, `compareWith`, `path` | a PNG as base64, or the file's path if `path` is given; the render's `id`; warnings; with `cut`, areas and overlaps; with `compareWith`, what changed |
| `shutdown` | | |

- **Every request about a document names the document** in its `document` field, with the id that `new` or `open` returned. One document is open at a time,
  and the id of an earlier one is refused.
  - MCP requires this of anything that lasts from one request to the next. It also protects a client that has lost track.
- `document.new` and `document.open` refuse to drop unsaved changes unless `discard` is true.
- Each method is one entry in a table: name, description, JSON Schema of its parameters, and a function.

### Values as JSON
- Numbers, texts, lists and structs are plain JSON. An absent value is `null`.
- **Pointers are `{"ref": "@block(...)..."}`.** As an input, `{"path": "scene.objects[\"Table\"]"}` works too.
  - Refs stay valid for the document's life, also after a restart. An index such as `complexes[0]` may then name another one.
  - Two objects may have the same name; a path then gives the first. `document.summary` gives refs, which are exact.
- **Bytes are `{"hex": "..."}`.** Element ids are 16 bytes, so every 32 digits are one key, as commands take in `keys`.
- An enum is its key, both ways.
- Integers past 2^53, infinities and NaN come back as texts. As inputs they need a script.

### Errors
- A refused command is a JSON-RPC error with coredcc's own message, which already includes its suggestions, and
  `data.status`, such as `NotFound`:
  ```
  no command 'ubertopo.complex.boxx' (did you mean: ubertopo.complex.box, ubertopo.complex.set, ubertopo.complex.make?)
  ```
- A script that throws gives the message, the line in the script, and what it had printed.
- `command.run` doesn't use remembered inputs. Otherwise `core.object.setParent` with `keepWorld: false` would change what the
  next call does.

## Looking inside a model, and at what an edit did
All of it is parameters of `render`, over what `docs/rendering.md` describes ("Cutting", "Hiding", "Comparing two renders").
Without other parameters a render is the view `iso` with the preset `inspect`. `size` is at most 2048.
- **`cut`**: `{"side": "front", "at": 1.5}` (`cutAt`), or `{"point": [...], "normal": [...]}` for any other plane. The document
  doesn't change.
  - The result has `cutAreas`, a list of `{"object", "area", "filled"}`, and `overlaps`, a list of `{"objects", "area"}`.
- **`hide`** and **`isolate`**: lists of objects, each a `{"ref"}` or a `{"path"}`. The server turns both into the text the renderer
  expects.
  - Children aren't included. Lights and empty groups in `hide` are ignored, since nothing is drawn for them.
  - An empty `isolate` is refused: to the renderer it would mean "draw everything".
- **`compareWith`**: the `id` of an earlier render. The server draws the same picture again and compares the two
  (`compareRenders`). Only `path` can be given with it, because two different pictures can't be compared.
  - Repeated from the earlier render: its exact camera (`useCameraOf`, with `view` cleared), size, preset, cut, hidden objects, and
    the ambient occlusion radius it used, which otherwise follows the scene's size.
  - `isolate` is repeated by hiding every other object. So nothing else appears when an isolated object has been deleted.
  - An object that no longer exists is left out for that call only. Undo can bring it back.
  - If another scene is active than at the earlier render, it is refused.
- **What a comparison returns:**
  - `changes`: `same`, `changedPixels`, `shadedPixels` (only the color changed), `documentChanged`, the objects at the changed pixels, and
    their faces: how many, and the first 100.
  - `documentChanged` says whether the checkpoint's bytes differ from those at the earlier render. **So `same` with `documentChanged` means
    that something changed that this picture doesn't show:** it is cut away, hidden, behind something, outside the frame, or
    smaller than about a pixel. A change of the selection counts too.
  - The new picture, and a second one with the changes marked: orange where the shape changed, blue where only the color did.
    Neither is sent when no pixel differs.
  - `cutAreas` and `overlaps` as for any cut, and an `id` of its own.
- **Which renders are kept:** the 4 used last, comparisons included. Each takes 16 MB at 768 pixels and 117 MB at 2048. A sheet of
  several views has no `id`, because `compareRenders` refuses sheets.
  - They are lost when the worker restarts, and when another document is opened. An `id` that isn't kept gives `NotFound`.
  - Ids are never used twice in a session. Settings and results are disposed of when dropped.
- **Scripts can't render.** `forgedcc-script` and coredcc's library export nothing for it. A client renders between scripts.
- **A bug in the renderer had to be fixed first** (done in stage 3b). Objects that share one complex, such as linked duplicates, couldn't be
  cut together: "two meshes have the id 9223372036854775809". The next cut at that place then gave area 0 without a warning.

## Scripts
Some of what an agent needs works only from TypeScript today: making a complex from arrays (`make` takes them as bytes), and
reading a whole mesh through topology views.

- A script is the body of a function. It is given `ctx`, `cdcc` (coredcc's library) and `forgedcc` (`forgedcc-script`), and what
  it returns is the result. `console` is captured and returned.
- Types are allowed but not checked. `import`, `enum` and `await` don't work, and the message says so. A script that returns
  a promise is an error.
- **A script is one undo step** (`undoGroup`).
- If **a script throws, the server restores the document** to the state it had before the script:
  - `undoGroup` takes back its commands, and `recover` ends an interactive command it left open;
  - then the server saves the document to memory and compares it with the checkpoint (see below), and compares the active
    scene. When the document and the active scene both match the checkpoint, the server does nothing more, and the undo history is kept;
  - if not, because the script did something undo doesn't cover, the checkpoint is loaded. The error then says that the
    undo history is gone.
- The result is turned into JSON before the undo step closes. What has no JSON form becomes text, so an odd result never
  hides that the script worked.
- **A script can do anything the user running forgedcc can do**, files and network included. This is no sandbox.

## Who can connect
- **Only the program that started it,** through the pipes it holds. Nothing listens, so no other program can connect, and
  there is no port, password or token.
- A socket would be needed only to join a running session, which is a different feature (strategy §10, "a watched agent").

## Two processes
```
client  <-- stdin/stdout, JSON-RPC -->  front process  <-- Node's IPC -->  worker process (forgedcc.node, the document)
```
- **Clean stdout.** litestl's bindings print to stdout, from native code (`printf` in `binding_method.h`) and from TS
  (`console.log` in `bind.ts`). The front process doesn't load forgedcc.
- **What the worker prints goes to a log file.** The front process writes only a few lines to stderr. In the pressure test, a
  client that didn't read stderr made the whole session hang.
- **Checkpoints:** after every command, `path.set`, undo, redo and script that succeeded, the worker saves the document to
  memory in the front process, once the answer is sent. It keeps the active scene's id with it.
  - "Unsaved changes" means that the checkpoint differs from what was last saved or opened.
  - It takes under 3 ms for a few boxes. For 90,000 faces it takes 0.65 s, which delays the next request.
  - The user's file is written only by `document.save`.
- **An abort doesn't end the session.** The kernel aborts on a broken invariant and takes its process with it. The front
  process starts a new worker and loads the checkpoint.
  - The error says that this happened, and that the undo history is gone. If the worker died between requests, the server reports the death in
    its next answer about the document.
  - After three deaths in a row without a successful request between them, the session ends with an error.
- **The server can stop a request that never returns.** When the request exceeds a time limit (an option, 120 s by default), the server ends the worker and recovers as it does after an abort.
- **When stdin closes,** the requests already received are finished and answered, then both processes end. Unsaved changes
  are lost, and stderr says so.

## Later: the MCP server
This has its own plan now: [forgedcc as an MCP server](2026-12-24-mcp-server.md).

- A second front end over the same table: each method becomes a tool. These parts are ready for it: the framing, the
  document id, one JSON Schema a method, and a list of methods that never changes while running.
- It has to add: `server/discover`, the `_meta` fields on every request, `resultType` on results, cancellation, and results as MCP
  content (text, and images for `render`). A refused command becomes a result marked `isError`, so that the model sees it.
- Clients that follow older specifications start with `initialize` instead. Which of the two Claude Code speaks has to be
  checked then.

## Later: C++ plugins
- **Commands can appear and disappear while a session runs.** `catalog` reads them each time and nothing is kept, so
  `command.run` works for a plugin's commands without a change. The table of methods stays the same.
- **A plugin's mistake can end the worker.** The session survives that, as it does an abort.
- **A checkpoint does not contain the loaded plugins.** It contains only the document, so after a restart the server has to load the plugins again before it loads the document.
- Compiling, loading and replacing plugins will need methods of their own, designed with that system.
- **Models don't ask for permission to use them** (the owner, 2026-12-25), so there is no approval step.
- An experiment says what works so far: `docs/research/2026-12-25-cpp-plugin-experiment.md`.

## What Blender's MCP server does
`C:\dev\blender_mcp`, the official one. It is under the GPL, so we take ideas and no code.

| Blender's server | Here |
|---|---|
| The MCP server is its own process and knows nothing of Blender's API | The same: the front process |
| Talks to Blender through a TCP port, one connection a request, without authentication | stdin and stdout, so nothing listens |
| One kind of request: run this Python code | Scripts too, but also commands and paths, which describe themselves |
| Returns what the code printed, together with its result | The same |
| Ready-made summaries of the file and its objects | `document.summary` |
| Values that don't fit JSON come back as text | The same for script results |
| Shrinks images to fit a message limit | A size parameter |
| Without a window: a few tools start Blender for one call, or a background Blender stays open and serves requests | One worker keeps the document open |
| Searches the bundled documentation | Later, with the MCP server; `catalog` covers commands |

## Where it goes
- `source/forgedcc/ts/headless/`: the front process, the worker, the table of methods, values as JSON, rendering.
- `tools/headless.mjs`: starts it. It bundles the TypeScript for the given addon when that is missing or out of date, in a
  folder of its own that is then renamed into place, so two sessions can start at once. It prints only to stderr.
  - By default it takes this checkout's RelWithDebInfo addon. Without one, or without `npm ci` in `tests/node`, it says what to run.
  - The bundling steps move out of `tests/node/run.mjs` into a file both use.
- `docs/headless.md`: the guide, with a whole session as an example.
- **No changes in coredcc, UberTopo or litestl.**

## Tests
One ctest, `forgedcc_headless`: a small client starts the real program and drives it through its pipes. No model, WARP only, so
it runs in CI. Target: under 60 s there.
- Build a model by commands and by script, read it, undo, redo, save, open the file in a second session, compare.
- Every method, and every kind of value, in both directions.
- Refusals: a misspelled command, a wrong type, invalid JSON, an unknown method, an old document id, unsaved changes.
- Each failing scenario of the pressure test below.
- A cut through two overlapping boxes, and through two linked duplicates: the areas and the overlap are the exact ones. Hidden and
  isolated objects are missing from the picture, or alone in it.
- Comparing: nothing changed; an edit that is seen; one that is cut away; a material; an undo; another active scene; a hidden and
  an isolated object deleted since, and brought back by undo; an `id` that is too old, from before a restart, and of a sheet.
- An abort, during a request and between two, and a script that never ends: the document comes back, on the right scene.
- stdout holds nothing but valid messages, also when a script and native code print a lot and nobody reads stderr.
- Closing stdin answers what was sent, then ends both processes.

## Stages
A new builder agent for each, committed and pushed as it goes.
1. The two processes, starting and ending, the log, `info`, documents, `catalog`, `command.run`, paths, undo; values and errors;
   the ctest.
2. Checkpoints, restarts and time limits, then `script.run`.
3. In two parts, because only the second needs a native build:
   - 3a: `render` with cutting, hiding and comparing, `document.summary`, and the guide.
   - 3b: the fix for cutting objects that share a complex, with a test in `tests/render/cut_view/`, the ctest through CMake, and the PR.

## Stage 1: outcome
Built on 2026-12-23, on the branch `agent-harness`.

**What there is**
- The front process, the worker and the log; every method of the table except `script.run`, `render` and `document.summary`.
- `tools/headless.mjs` keeps its bundles in `build/headless/`, each in a folder named by its content. Starting takes 0.4 s, or about 5 s
  when it has to bundle.
- `tools/bundle-ts.mjs`, the bundling steps shared with `tests/node/run.mjs`.
- The ctest `forgedcc_headless`: 36 tests, 24 s with type-checking and bundling. It was run by Node against an addon built earlier in
  the main checkout. **Its registration in CMake has not been run.**

**What the plan left open**
- `catalog`, `undo`, `redo` and `document.save` need `document` too: commands are registered for each document. No document is open at the start.
- An object whose only field is `ref`, `path`, `hex` or `struct` is never a plain struct. A real struct with one such field is written
  `{"struct": {"path": ...}}`, both ways. The names of a command's inputs are not affected.
- Flags are lists of keys.
- Whole numbers past 2^53 are refused as inputs, instead of being rounded silently.
- Error codes: JSON-RPC's own; -32000 when forgedcc refuses, with `data.status`; -32001 when the session has ended.
- The exit code is 0, or 1 when the worker died.

**What differs from the plan**
- **`undo` and `redo` return `canUndo` and `canRedo` only,** not what the steps are: coredcc's TypeScript library gives no labels.
- **`info` names the adapter that was asked for.** The renderer is only made by the first render. It gives the commits of forgedcc,
  UberTopo and coredcc from this checkout's git, which says nothing about when the addon was built.
- **`shutdown` doesn't refuse when there are unsaved changes.** It returns `unsaved`, and stderr says so.
- **Until stage 2, a worker that dies ends the session,** with an error for each open request.

**What stage 2 has to know**
- **Saving the same document twice can give different bytes.** After `core.object.delete`, a save was 25 bytes larger than a save of the same document after
  loading it. So the server saves a document again right after loading it, and compares later saves with that second save. A restored checkpoint needs the same.
- The checkpoint belongs where `OpenDocument.touched` is called, and the restart at the marked place in `front.ts`. The document's id has to
  survive the restart.
- A restart loads the worker from the bundle's folder again, so nothing may delete that folder while a session runs. Old folders are not
  cleaned up yet.
- What native code printed just before an abort can be missing from the log, because C buffers it.

**What stage 3 has to know**
- A ref can't be used as a path, or as the start of one. `document.summary` should therefore give a path by index next to each ref.
- A ref's text ends with a type, and that type can differ for one object: `coredcc.Object` from a path, `coredcc.SceneObject` from a list. Clients
  have to compare the part before ` : `.

## Stage 2: outcome
Built on 2026-12-23, on the branch `agent-harness`: checkpoints, restarts, the time limit and `script.run`.

**What there is**
- `headless/supervisor.ts` in the front process holds the checkpoint and replaces a worker that died. `headless/document.ts` makes the
  checkpoint, and `headless/script/` runs scripts.
- The time limit is `--time-limit <seconds>`, 120 by default. `info` gives it. Saving to memory and loading again have a limit of
  their own, at least 120 s.
- `forgedcc_headless` has 61 tests: 27 s, or 35 s with generating, type-checking and bundling. As in stage 1 it was run by Node
  against an addon built earlier, not through CMake.

**What a client sees**
- **A worker that ended gives the error -32002,** with `data.status`:
  - `Ended`: it was during this request. The message says why, what state the document is back at, and that the undo history is gone.
  - `NotRun`: the worker ended before this request arrived. Because the request names a document, the server did **not run** the request. An error can't be overlooked as a field in a
    result can. It is given once; until then `info` has the same text as `restarted`.
- Requests that waited behind one that ended the worker do run, on the restored document.
- **`script.run`** gives `result` and `printed`. `printedDropped` counts the characters past the first 1,000,000. `resultCut` is true
  if the result was over about 16 MB or 100 levels deep.
- **A script that fails** has the error -32000 with `data`: `status` (coredcc's, or `ScriptThrew`, or `InvalidArgument` for a script that can't
  run), `line`, `column`, `printed`, and `undoHistoryLost` if so.
- In results a Map is a list of pairs, a Set and a typed array are lists, a `Uint8Array` is `{"hex"}`, and instances of classes are texts.

**What differs from the plan, or was left open**
- **A checkpoint is made after a refused command too,** since it may have changed something, and after `document.save`, for the
  file's name. Nothing is sent when nothing changed.
- **The server saves the whole document after each change.** For 90,000 faces one save took 1.9 s on this machine, while the pressure test had measured 0.65 s. The answer isn't
  delayed, but the next request is, also after a script that only read. A script that throws costs two.
- Scripts run in strict mode, so a variable without `const` or `let` is an error instead of a global that later scripts see.
- A script that returns with an interactive command open fails, and is taken back.
- The worker runs with `--experimental-vm-modules`. Without it, `import()` in a script would end the worker after the answer.
- Bundles in `build/headless` that no running session uses are removed after a day, when a new one is made. A session marks its bundle
  with its process id.

**Limits**
- What a script leaves running can still change the document later, outside its undo step. It is in the next checkpoint that is made.
- If the document can't be saved to memory, the last checkpoint stays, and the error after a restart says so. No document was found
  that does this, so it isn't tested.

**What stage 3 has to know**
- `documentChanged` can compare `OpenDocument`'s digest of its last copy with the one at the earlier render. After a restart or a reload
  the digest can differ although nothing changed.
- A script that fails may replace the document's session: take `document.ctx` anew for each request, and drop kept renders when it changes.
- The time limit holds for `render` too. A large picture on the software adapter may need more than 120 s.
- A method may return a promise. The worker waits for it before it answers.

## Stage 3a: outcome
Built on 2026-12-23, on the branch `agent-harness`: `render`, `document.summary` and the guide, without a change to native code.

**What there is**
- `headless/methods/render.ts` has the parameters and the result, and `headless/render/` the drawing, the kept renders and the lists of objects.
- `headless/summary.ts` makes the lists.
- `forgedcc_headless` has 83 tests: 45 s, or 53 s with generating, type-checking and bundling. As before it was run by Node against an
  addon built earlier, not through CMake. All render tests but one share a session.

**What differs from the plan**
- **`render` also takes the view `camera`,** the scene's own. It works only alone.
- **A picture of several views is at most 4096 pixels wide,** and its result has `tiles`, which say where each view is.
- **`document.summary` takes `list` and `from`.** Each list has at most 200 items and a count.
- Objects in results have their name beside the ref. `path` must end in `.png`; the marked picture goes to `<name>-changes.png`.
- **`isolate` always hides the others,** not only when a render is repeated. The renderer frames both the same way.
- **The scenes were read from the bytes of the saved copy,** since no function or path listed them. Stage 3b replaced that.
- **The test for cutting two linked duplicates was written but didn't run** until stage 3b.

**Measured on 1,000 objects, each with its own complex** (WARP)

| Request | Time | JSON |
|---|---|---|
| `document.summary` | 201 ms | 107 KB |
| only `objects`, 200 of them | 26 ms | 68 KB |
| only `complexes`, 200 of them | 131 ms | 38 KB |
| `render`, cut through all of them, 768 pixels | 0.8 s | 128 KB of `cutAreas` |
| `render`, one isolated | 0.3 s | |

- A summary of one mesh with 90,000 faces took 139 ms. The first render of a session took 4 to 11 s.

**Limits**
- `cutAreas` isn't limited: it lists every object that the plane meets.
- The bounds of a complex are null when its positions are too large for one value of coredcc (64 MB).
- An environment light's relative image isn't looked for beside the document's file. Only the images of materials are.

**What stage 3b has to do**
- Fix `SceneCut::apply` in `source/forgedcc/host/render/cut.cc`: a cut mesh that several objects share has to be lent once. Add a test in
  `tests/render/cut_view/`.
- Set `linkedObjectsCanBeCut` to true in `tests/node/headless/render.ts`, and take the line about linked duplicates out of the guide's "Limits".
- Run the ctest `forgedcc_headless` through CMake, which no stage has done.
- Open the PR.

## Stage 3b: outcome
Built on 2026-12-23, on the branch `agent-harness`, with a native build of this checkout.

**Cutting objects that share a complex**
- **The cause was as described.** Objects that the plane cuts alike share a cut mesh and a cut face, and `SceneCut::apply` lent each to the
  world once for every object. The second time it moved out a mesh that was already empty, and `restore` then kept the empty one.
- To **fix** this, `SceneCut::apply` no longer lends a mesh a second time in the same frame. `restore` didn't change. It also runs when the renderer
  refuses the frame.
- **Tests:** `cut_view_linked`, `cut_view_linked_places` and `cut_view_linked_overlap`, in `tests/render/cut_view/test_cut_linked.cc`. They failed with
  the reported error before the fix. They check exact areas, and the pictures against rays:
  - copies cut alike, one of them mirrored; moved and turned, so cut at other places; one hidden; overlapping, and in one place;
  - each cut twice in a row, where the second uploads nothing; and again after a render that failed.
- The headless test for two linked duplicates runs now.

**The scenes of a document**
- **The document has a collection `scenes`,** beside `complexes` (`host/host.cc`): `scenes[0]`, `scenes["Name"]`, `scenes.length`. A scene that was deleted
  and is only kept for undo isn't in it. Of two with one name, the name gives the first, as with complexes.
- `document.summary` reads it, so each scene has a `path` too. `headless/scenes.ts`, which read coredcc's file format, is gone. coredcc didn't change.
- Tests: `host_scenes`, and the headless tests of the summary.

**Test runs, all through CMake**
- `forgedcc_headless`: 83 tests, 68 s beside two other suites. `forgedcc_smoke`: 24 tests, 54 s. `forgedcc_script_geometry`: 30 tests, 35 s.
- The cut tests, `cut_view` and `render_cut`: 71, on the software and the hardware adapter.
- **The four tests of `script_geometry.test.ts` that failed earlier pass.** The addon used then was built at 09:37, before the commits of
  11:15 and 11:21 that they test (`41d5c7a`, `7240f03`).

**Not tested:** linked duplicates in `forgedcc_render_dump`, a Debug build, and MSVC.

**Left to do:** the PR.

## Pressure test
By a fresh agent on 2026-12-23, on draft 1, with a throwaway front and worker process and a hostile client. The findings marked †
were run again, or checked in the specification, for draft 2.

### Survived
- An abort and a hang don't end the session. A real access violation in the addon ended its process in 0.2 s, without a dialog.
- No worker is left behind when the front process is killed.†
- Objects, refs, element ids, selection and materials are the same after a restore. Two saves of one document are identical.†
- Two processes are justified: a clean stdout, and a way to stop a hang. The front process was about 40 lines.

### Broke, and what changed
| Claim in draft 1 | What was found | Change |
|---|---|---|
| A script that throws changes nothing | Not what undo doesn't cover: `setScene` left no scene; after `clearHistory` a box stayed † | Compare with the checkpoint, and load it only if they differ |
| Nothing a script does lasts beyond it | An interactive command left open made every later request fail as `Busy` | `recover` after each script † |
| A restore gives the same session | With two scenes, 5 of 6 restores came back on the wrong one | The active scene's id is kept |
| Everything else goes to stderr | Unread, it filled up and the session hung | A log file |
| A failure always has a request to answer | A script's timer killed the worker after its answer | The next answer says so |
| Closing stdin ends both processes | Three requests just sent got no answer | They are finished first |
| The catalog says which inputs are pointers | Not for lists of pointers | `{"ref"}` and `{"path"}` say it themselves |
| `path.get` and the catalog are enough to find things | The catalog lists only commands | `path.describe`, more in the summary |
| Requests don't affect each other | `keepWorld: false` was remembered for the next call | Remembered inputs are off |
| MCP can reuse every request | It wants an explicit id for an open document † | `document` on every request |
| Most Blender tools restart Blender | Only a few do | Row corrected |

- **Dropped to keep it simple:** saving checkpoints less often for large documents, cutting long bytes, and most render options. Cutting, hiding and comparing came back in draft 3.
- **After an ordinary script error the saved bytes are the same as before it** †: tried with edits, a deletion, a move and a refused
  edit, each followed by a throw. So the undo history is normally kept.

### Draft 3: cutting, hiding and comparing
By another fresh agent on 2026-12-23, on the built addon with the software adapter. † as above.

- **Survived:** both forms of `cut`, planes that miss the scene, scaled and mirrored objects, sheets counted once, both lists together, chains of
  comparisons, undo in between, 16 MB a render at 768 pixels, and an edited scene camera.

| Claim | What was found | Change |
|---|---|---|
| Cutting works for any objects | Not for those that share a complex † | Fixed first, in stage 3 |
| Deleted objects can be dropped from the lists | The last isolated one gone meant "draw everything"; a hidden one brought back by undo counted as a change | Hide the others instead; drop for one call only |
| A sentence explains `same` | A new material is `same` too, with 115,729 recolored pixels | `documentChanged` and `shadedPixels` |
| The comparison's picture is enough | Changed parts are flat orange, so the new shape can't be seen | Both pictures |
| Keeping 4 renders is cheap | 470 MB each at 4096 pixels | At most 2048 |
| The same settings are repeated | A comparison across two scenes reported every object | Refused |
| Results are small | 3,600 changed faces are 0.4 MB of JSON | The first 100, and a count |

- **Left as it is:** where faces of two objects lie in one plane, an unrelated edit can flip which one shows, and the other object is
  then reported too.

### Not tested
- Comparing on the hardware adapter, and comparing after a checkpoint is loaded.
- An abort caused by the kernel itself: no request was found that causes one. `process.abort()` stood in for it.
- Ctrl+C, times on CI, and a checkpoint that can't be loaded again.
