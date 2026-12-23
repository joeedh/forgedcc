# Headless mode with a remote protocol

State: draft 1, 2026-12-23, not yet pressure-tested. Waits for the owner's approval before anything is built.
The owner's request, 2026-12-23: "we will start with a simple headless mode with a remote protocol to drive it (this will
eventually become an mcp server)". Strategy §10. The owner also asked to look at Blender's MCP server for ideas.

## What it is
- One command starts forgedcc without a window: `node tools/headless.mjs [file]`.
- Another program sends it requests on stdin and reads answers from stdout: open a document, run commands and scripts,
  read values, undo, render, save.
- Not in this version: an MCP server, model calls, modeling tasks, scoring, several documents or clients at once, a network
  socket, and driving a document that is open in a window.

## The protocol
**JSON-RPC 2.0 over stdin and stdout, one message a line.** This is also how MCP's stdio transport frames its messages
(specification of 2026-07-28), so the MCP server can reuse the framing and every request.

- Requests run one at a time, in the order they arrive. Batches aren't accepted.
- stdout carries only protocol messages. Everything else goes to stderr.

| Method | Parameters | Result |
|---|---|---|
| `info` | | versions and commits, the open file, whether there are unsaved changes, the render adapter |
| `document.new` | `discard` | |
| `document.open` | `path`, `discard` | what the load reports: missing types, issues |
| `document.save` | `path`: the open file by default | bytes written, issues |
| `document.summary` | | the scene's objects: name, type, parent, position, data; the complexes with counts and bounds |
| `catalog` | `match`, or `command` for one in full | command ids with their descriptions, or one full `apiCatalog` entry |
| `command.run` | `id`, `inputs` | the command's outputs |
| `path.get` | `path` | the value |
| `path.set` | `path`, `value` | |
| `undo`, `redo` | | what can be undone and redone now |
| `script.run` | `code` | what the script returned, and what it printed |
| `render` | views, size, preset, object to frame, cut, `path` | a PNG as base64, or the file's path if `path` is given; warnings |
| `shutdown` | | |

- `document.new`, `document.open` refuse to drop unsaved changes unless `discard` is true.
- Each method is one entry in a table: name, description, JSON Schema of its parameters, and a function. The MCP server
  will turn each entry into a tool.

### Values as JSON
- Numbers, texts, lists and structs are plain JSON.
- **A pointer comes back as `{"ref": "@block(...)..."}`.** As an input, a pointer may be that object or a datapath, such as
  `complexes["Table"]` or `scene.objects["Table"]`. The server knows from the catalog which inputs are pointers.
- **Bytes are `{"hex": "..."}`.** Element ids are 16 bytes, so every 32 digits are one key, as commands take in `keys`.
  Past 64 KB only the size is given, and a script can read the rest.
- Integers past 2^53, infinities and NaN are texts.

### Errors
- A refused command is a JSON-RPC error with coredcc's own message, which already includes its suggestions, and
  `data.status`, such as `NotFound`:
  ```
  no command 'ubertopo.complex.boxx' (did you mean: ubertopo.complex.box, ubertopo.complex.set, ubertopo.complex.make?)
  ```
- A script that throws gives the message, the line in the script, and what it had printed.

## Scripts
Clients can send scripts (the owner, 2026-12-23). Some of what an agent needs works only from TypeScript today:
- `make` takes positions and faces as bytes, which nobody can write by hand in JSON. `makeComplex` in a script can;
- reading a whole mesh needs the topology views.

How a script runs:
- It is the body of a function. It is given `ctx`, `cdcc` (coredcc's library) and `forgedcc` (`forgedcc-script`), and what it
  returns is the result. `console.log` is captured and returned. Types are allowed but not checked.
- **A script is one undo step, and a script that throws changes nothing.** `undoGroup` already does both.
  - So `undo` can't be called inside a script, and scripts don't use `await`.
- **A script can do anything the user running forgedcc can do**, files and network included. This is no sandbox. Blender's
  server is the same, and says so of its own "weak sandbox".

## Who can connect
- **Only the program that started it,** through the pipes it holds. Nothing listens, so no other program can connect, and
  there is no port, password or token.
- A socket would be needed only to join a running session, which is a different feature (strategy §10, "a watched agent").

## Two processes
```
client  <-- stdin/stdout, JSON-RPC -->  front process  <-- Node's IPC -->  worker process (forgedcc.node, the document)
```
- **Clean stdout.** litestl's bindings print to stdout, from native code (`printf` in `binding_method.h`) and from TS
  (`console.log` in `bind.ts`). The front process doesn't load forgedcc, and sends all the worker prints to stderr.
- **An abort doesn't end the session.** The kernel aborts on a broken invariant and takes its process with it.
  - The front process answers the request with an error, starts a new worker, and loads the last checkpoint.
  - The error says so, and says that the undo history is gone and how many changes were lost, if any.
- **A request that never returns can be stopped.** After a time limit (120 s, an option), the worker is ended in the same way.
- **Checkpoints:** after a request that changed the document, the worker saves it to memory in the front process, once
  the answer is sent. If a save takes more than 0.2 s, at most one every 30 s. The user's file is written only by `document.save`.
- **When the client goes away,** stdin closes, and both processes end. Unsaved changes are lost, and stderr says so.

## What was tried
On 2026-12-23, with the addon already built in `C:\dev\forgedcc`:

| Question | Result |
|---|---|
| Time until a worker has loaded the addon | 38 ms |
| A small message between the processes, there and back; 32 MB there and back | 0.05 ms; 52 ms |
| The worker aborts (`process.abort()`) | the front process sees exit code 134 after 0.1 s; no dialog |
| The worker hangs in a loop | the front process can end it |
| The front process is killed while the worker is in a loop | the worker ended too |
| A script in `undoGroup` | one undo step; after a throw nothing is left; one that changes nothing adds no step |
| Running TypeScript without a build step | Node's `stripTypeScriptTypes` works, and prints a warning that it is experimental |
| Saving to memory | under 3 ms for a few boxes; 0.65 s and 23 MB for 90,000 faces; the history is unchanged |
| A pointer input given as text | refused by coredcc, so the server must convert it |
| Three views of a small scene at 512², on the software adapter | 2.5 s |

## What Blender's MCP server does
`C:\dev\blender_mcp`, the official one. It is under the GPL, so we take ideas and no code.

| Blender's server | Here |
|---|---|
| The MCP server is its own process and knows nothing of Blender's API | The same: the front process |
| Talks to Blender through a TCP port, one connection a request, without authentication | stdin and stdout, so nothing listens |
| One kind of request: run this Python code | Scripts too, but also commands and paths, which describe themselves in the catalog |
| Returns what the code printed, together with its result | The same |
| Ready-made summaries of the file and its objects | `document.summary` |
| Values that don't fit JSON come back as text | The same for script results |
| Shrinks images to fit a message limit | A size parameter, 768 by default |
| Without a window, most tools start Blender again for each call and load the file | One worker keeps the document open |
| Searches the bundled documentation | Later, with the MCP server; `catalog` covers commands |

## Where it goes
- `source/forgedcc/ts/headless/`: the front process, the worker, the table of methods, values as JSON, rendering.
- `tools/headless.mjs`: starts it. It bundles the TypeScript for the given addon when that is missing or out of date, as
  `tests/node/run.mjs` does; the shared part moves to a file both use. By default it takes the RelWithDebInfo addon.
- `docs/headless.md`: the guide, with a whole session as an example.
- **No changes in coredcc, UberTopo or litestl.**

## Tests
One ctest, `forgedcc_headless`: a small client starts the real program and drives it through its pipes. No model, WARP only, so
it runs in CI. Target: under 30 s.
- Build a model by commands and by script, read it, undo, redo, save, open the file in a second session, compare.
- Every method, and every kind of value, in both directions.
- Refusals: a misspelled command, a wrong type, invalid JSON, an unknown method, unsaved changes.
- An abort and a script that never ends: the document comes back, and the next request works.
- stdout holds nothing but valid messages, also when a script and native code print.
- Closing stdin ends both processes.

## Stages
A new builder agent for each, committed and pushed as it goes.
1. The two processes, starting and ending, `info`, documents, `catalog`, `command.run`, paths, undo; values and errors; the ctest.
2. `script.run`, checkpoints, aborts and time limits.
3. `render`, `document.summary`, the guide. Then the PR.

## Later: the MCP server
- A second front end over the same table of methods. MCP's current specification has no opening handshake; each request
  carries its version, and `server/discover` is required. Older clients still use `initialize`. Which of the two Claude Code
  speaks has to be checked then.
- Results become MCP content: text, and images for `render`. A refused command becomes a result marked `isError`, so that the
  model sees it.

## Decisions
- **Clients can run scripts** (the owner, 2026-12-23).
- **Clients will also be able to invoke C++ plugins** once that system exists (the owner, the same day; strategy §10, "C++
  plugins"). Nothing is built for it now. The table of methods and the catalog must leave room for it.

## For the owner to decide
- The plan, once it is pressure-tested.

## Pressure test
Not done yet.
