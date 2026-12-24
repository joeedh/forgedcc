# forgedcc as an MCP server

**State:** draft 1 (2026-12-24), asked for by the owner. Not pressure-tested yet, and not approved.
It continues the [headless mode](2026-12-23-headless-mode.md), whose section "Later: the MCP server" this plan replaces.

## Goal
- An agent in Claude Code, or in any other MCP client, builds, inspects, renders and saves forgedcc documents without a program
  written for it. One command adds the server:
  `claude mcp add forgedcc -- node C:\dev\forgedcc\tools\headless.mjs --mcp`
- The headless mode stays as it is for programs that want plain JSON-RPC. Both use the same table of methods, the same worker, and
  the same restarts and time limits.
- **No native code, and no changes in coredcc, UberTopo or litestl.**

## What the protocol asks for now
From the [specification of 2026-07-28](https://modelcontextprotocol.io/specification/2026-07-28/changelog), the current one, and
[Claude Code's MCP page](https://code.claude.com/docs/en/mcp), both read on 2026-12-24.

- **There are two eras.** Since 2026-07-28 there is no handshake: each request carries its version, and `server/discover` says what
  the server can do. Older clients open with `initialize`. Claude Code speaks the new one from v2.1.323 (2.1.358 is installed here), and
  falls back to the old one if the server doesn't answer the first question in time.
- **A connection is not a conversation.** Several agents may use one server process, and state has to be named in each request. Our
  `document` id already does that.
- **A tool's mistake is a result, not an error:** `isError: true` with text, so that the model reads it. JSON-RPC errors are for broken
  requests.
- **A cancelled request** gets no answer, and its work should stop soon.
- **Limits in Claude Code:**

| What | Limit |
|---|---|
| A text result | over 50,000 characters or 25,000 tokens it goes to a file, and the model gets the file's name |
| The text of an error | over about 11,000 characters only the first and last 5,000 are kept |
| The server's instructions, and a tool's description when it is loaded at the start | 4,096 characters |
| A call | 30 minutes without an answer |
| Starting | 30 s; if it takes over 3 s, the new protocol may not be used |
| A server that ends during an interactive session | stays failed until the user reconnects it by hand |

- A picture in a result is shown to the model, and Claude Code also writes the original to a file and tells the model where.

## Measured
This machine, WARP, the build of master (`afe0752`), 150 boxes in the scene.

| What | Result |
|---|---|
| From start to the first answer, TypeScript already bundled | 0.4 s (1 s with a cold file cache) |
| The same when it has to be bundled first, once for each build | 1.2 s; 7 s with a cold file cache |
| First picture of a session, 768² | 0.6 s; 8.5 s the first time on a machine, before the renderer's cache is filled |
| Later pictures: 1536², 2048², four views of 768² | 0.8 s, 1.7 s, 0.8 s |
| Picture as base64: 768², 1536², 2048² | 49, 164 and 289 KB |
| `catalog`, all 76 commands | 10,400 characters |
| `document.summary` | **76,900 characters**, over the limit |

## Design

### Where it goes
- `tools/headless.mjs --mcp`: the same launcher, which then runs a second front end, `mcp.mjs`, in place of `front.mjs`.
- `source/forgedcc/ts/headless/mcp/`: `serve.ts` (starting and ending), `tools.ts` (the table as tools), `results.ts` (answers as MCP
  content), `instructions.ts`.
- It uses `Supervisor` directly. The front end in `front.ts` isn't involved.
- **The worker starts with the first tool call that needs it.** Clients may start a server only to ask about its protocol; the SDK's
  own client starts a second process just for that.

### The protocol code: the official SDK
**Recommended:** `@modelcontextprotocol/server` 2.6.0 (2026-12-17, Apache-2.0, by the protocol's own project).
- It serves both eras from one definition, and does version errors, cancellation signals and the required fields.
- The protocol changed fundamentally in July and more revisions are announced. With the SDK, following them is an update.
- Its lower layer, `Server`, takes our JSON Schemas as they are. We keep our own checks, whose messages are written for a model.
- It is bundled like the rest, and brings `zod` and `@opentelemetry/api`. It goes in `tests/node/package.json`, where esbuild is.
- `@modelcontextprotocol/client` comes with it for the tests, so the server is tested against somebody else's reading of the protocol.
- *The alternative* is code of our own, a few hundred lines for both eras. It saves the dependency, but every new revision is ours to
  read and follow.

### Tools
- **One name for each method, in both front ends.** Models' APIs often allow only letters, digits, `_` and `-` in a tool's name. The
  headless mode's methods are renamed to match: `document.new` becomes `document_new`. Descriptions and error messages name other methods, so
  two sets of names would have to be translated in every text. Nothing outside this repository uses the old names.
- **The tools** are the methods without `shutdown`, since the client ends the server:

| Tool | Reads only | May destroy | Notes |
|---|---|---|---|
| `info`, `document_summary`, `catalog`, `path_get`, `path_describe` | yes | | |
| `render` | yes | | without `path`; pictures come back as images |
| `render_to_file` | | yes | `path` is required; replaces a file |
| `document_new`, `document_open` | | yes | unsaved changes are refused without `discard` |
| `document_save` | | yes | replaces a file |
| `command_run`, `path_set`, `undo`, `redo` | | | can be undone |
| `script_run` | | yes | runs any code; the only one marked as reaching outside |
| `guide`, `script_api` | yes | | new, stage 2 |

- `render` is split so that a user can always allow looking without also allowing files to be written.
- The list never changes. Commands that come and go, such as those of later C++ plugins, are reached through `catalog` and
  `command_run`.

### Results
- **Text:** the method's JSON as it is, once. No `structuredContent`: the specification then asks for the text as well, and a client may show
  the model both.
- **Pictures:** an image after the text. A comparison has two, and the text says which is which.
- **Refusals** (`-32000`), **wrong parameters** (`-32602`) and **a process that ended** (`-32002`) become results with `isError`: the message
  first, then the status and the rest, such as what a script printed.
- **Sizes:** `document_summary` gets a parameter `limit`, 1 to 100 items a list. The headless mode's default stays 100; for MCP it is 20.
  What a script prints is kept up to 20,000 characters for MCP, not 1,000,000. The answer says what was dropped, as it does now.

### Cancelling
The worker runs one request at a time, in native code that can't be interrupted.
- **Still waiting:** it never runs.
- **Running:** it has 10 s to finish.
  - If it finishes and may have changed the document, the next result says so: "the cancelled script_run had finished; undo takes it back".
  - If it doesn't, the worker is ended and started again from the last checkpoint. The next request about the document says so, as after
    any restart. This doesn't count towards the three deaths in a row that end a session.

### The server doesn't end by itself
- After three deaths in a row the headless mode ends the session. Here that would leave the user with a failed server, so the
  server starts afresh without a document, and says so in the answer. What was in the document goes to a file first (stage 3).
- It ends when the client closes stdin.

### Several agents
- Agents of one Claude Code session share the server, and there is one open document. A second agent's `document_new` is refused while there
  are unsaved changes. If it goes ahead, the first agent's id is not found any more, and the message says which document is open.
- The instructions say that the document is shared.
- Several documents at once would mean a worker each. The design allows it later: a `Supervisor` for each document.

### What the model is told
- **Instructions,** under 4,096 characters with the important part first: what forgedcc is; start with `document_new` or `document_open`, and
  name the document in every call; find commands with `catalog`; prefer a command to a script; look at the result with `render`, and with `compareWith` after
  an edit; save with `document_save`.
- **`guide`:** without parameters the topics, with `topic` one of them as Markdown: scripts, geometry, values and paths, pictures. The texts are
  sections of [headless.md](../headless.md) and [scripting-geometry.md](../scripting-geometry.md), so there is nothing to keep in step.
- **`script_api`:** finds the functions a script can call by words in their names or comments, with their signatures. Blender's server has the
  same for its API. The index is made by the TypeScript compiler from the libraries' sources at first use, and kept beside the
  bundle.
- Tools and not MCP resources, because a model looks through its tools by itself; resources are mostly attached by a user.

### Safety
- **Scripts can do anything the user can.** So can `document_save` and `render_to_file`, for files. The client asks the user before a call, and
  rules in Claude Code allow or deny each tool by name, such as `mcp__forgedcc__script_run`. The guide says so. This is no sandbox.
- **Nothing listens on a port:** stdin and stdout only.
- **A document can hold text written by a stranger,** such as names. It reaches the model as part of a JSON value, never as
  instructions of the server.

## Tests
A ctest, `forgedcc_mcp`: the SDK's client starts the real launcher. No model, WARP, so it runs in CI. Target: under 60 s there.
- Both eras: list the tools, make a model, change it, look at it, compare, save, open the file in a second server.
- Each kind of result: text, one picture, two pictures, a refusal, wrong parameters, an unknown tool, a failing script.
- A summary of 150 objects is under 50,000 characters, and the instructions and descriptions are under 4,096.
- Cancelling: a waiting request, one that finishes and one that hangs. The request after it says what happened.
- The worker dies during a request, between two, and three times in a row: the server still answers.
- A client that only asks `server/discover` starts no worker.
- Closing stdin ends every process. stdout holds only messages.

## Stages
A new builder agent and a PR for each.
1. **The server:** the names, `--mcp`, tools, results, cancelling, restarts, sizes, instructions, `forgedcc_mcp`, and the guide `docs/mcp.md`. A
   command, `tools/headless.mjs --prepare`, bundles without starting, so that the first start is quick too.
2. **`guide` and `script_api`.**
3. **Unsaved work survives.** The client decides when the server ends, and nobody reads its stderr. When stdin closes, or after three deaths, a
   document with unsaved changes is written to `%LOCALAPPDATA%\forgedcc\recovered`, where the ten newest are kept. `info` lists them, and
   `document_open` mentions one of the same file.
4. **A trial with a real model,** if the owner agrees: a few modeling tasks in Claude Code, to see which descriptions mislead and which
   results are too long. The fixes are part of it.

## Not in this plan
- HTTP, so no server for other machines. Several open documents. Long calls as MCP tasks. Prompts and resources.
- Seeing the model in a window while the agent works.
- An entry in this repository's `.mcp.json`: every session here would start the server, also in worktrees without a build.

## For the owner to decide
1. **The SDK as a dependency.** Recommended: yes.
2. **Renaming the headless mode's methods** (`document.new` to `document_new`). Recommended: yes, while nobody depends on them.
3. **Stage 3, unsaved work.** Recommended: yes. Without it, closing Claude Code loses what the agent didn't save.
4. **Stage 4, the trial.** It uses paid model calls, so it needs its own yes when stage 2 is done.

## What this plan rests on
For the pressure test.
1. The SDK's `Server` with `serveStdio` takes raw JSON Schemas and serves both eras.
2. The SDK can be bundled from `source/` although it is installed in `tests/node/node_modules`, and adds little to the 0.4 s start.
3. `Supervisor` works without `front.ts`, and its worker can start late.
4. A worker can be ended for a cancelled request without the session counting it as a death, and the next request hears of it.
5. No method marked as reading only changes the document or writes a file.
6. Nothing outside this repository uses the headless mode's method names.
7. With `limit` 20 a summary stays under 50,000 characters.
8. When a client closes stdin, there is time to write the recovered document before the client kills the process.
9. The three deaths can end in a fresh start, not in the end of the process.
10. The TypeScript compiler can make the `script_api` index from the sources, with useful signatures.
11. The limits of Claude Code given above are the current ones.
