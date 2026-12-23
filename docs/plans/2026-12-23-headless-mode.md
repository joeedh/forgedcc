# Headless mode with a remote protocol

State: draft 2, 2026-12-23, pressure-tested. Waits for the owner's approval before anything is built.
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
- **Clients will also be able to invoke C++ plugins** once that system exists (the owner, the same day; strategy §10, "C++
  plugins"). Nothing is built for it now; "Later: C++ plugins" says what it asks of this design.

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
| `render` | `views`, `size` (768 by default), `preset`, `path` | a PNG as base64, or the file's path if `path` is given; warnings |
| `shutdown` | | |

- **Every request about a document names it:** `document`, the id that `new` or `open` gave. One document is open at a time,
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

## Scripts
Some of what an agent needs works only from TypeScript today: making a complex from arrays (`make` takes them as bytes), and
reading a whole mesh through topology views.

- A script is the body of a function. It is given `ctx`, `cdcc` (coredcc's library) and `forgedcc` (`forgedcc-script`), and what
  it returns is the result. `console` is captured and returned.
- Types are allowed but not checked. `import`, `enum` and `await` don't work, and the message says so. A script that returns
  a promise is an error.
- **A script is one undo step** (`undoGroup`).
- **A script that throws leaves the document as it was:**
  - `undoGroup` takes back its commands, and `recover` ends an interactive command it left open;
  - then the server saves the document to memory and compares it with the checkpoint (see below), and compares the active
    scene. If both are the same, nothing else happens and the undo history stays;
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
  - The error says that this happened, and that the undo history is gone. If the worker died between requests, the next
    answer about the document says so.
  - After three deaths in a row without a successful request between them, the session ends with an error.
- **A request that never returns can be stopped.** After a time limit (120 s, an option), the worker is ended in the same way.
- **When stdin closes,** the requests already received are finished and answered, then both processes end. Unsaved changes
  are lost, and stderr says so.

## Later: the MCP server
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
- **A checkpoint holds the document, not the plugins.** After a restart they have to be loaded again before the document.
- Compiling, loading and replacing plugins will need methods of their own, designed with that system.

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
- An abort, during a request and between two, and a script that never ends: the document comes back, on the right scene.
- stdout holds nothing but valid messages, also when a script and native code print a lot and nobody reads stderr.
- Closing stdin answers what was sent, then ends both processes.

## Stages
A new builder agent for each, committed and pushed as it goes.
1. The two processes, starting and ending, the log, `info`, documents, `catalog`, `command.run`, paths, undo; values and errors;
   the ctest.
2. Checkpoints, restarts and time limits, then `script.run`.
3. `render`, `document.summary`, the guide. Then the PR.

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

- **Dropped to keep it simple:** saving checkpoints less often for large documents, cutting long bytes, and render options
  beyond views, size, preset and path.
- **After an ordinary script error the saved bytes are the same as before it** †: tried with edits, a deletion, a move and a refused
  edit, each followed by a throw. So the undo history is normally kept.

### Not tested
- An abort caused by the kernel itself: no request was found that causes one. `process.abort()` stood in for it.
- Ctrl+C, times on CI, and a checkpoint that can't be loaded again.
