# forgedcc as an MCP server

**State:** draft 2 (2026-12-24), asked for by the owner. Pressure-tested; what broke is at the end. The owner approved the SDK and
building stages 1 to 3 (2026-12-24). Stages 1 and 2 are merged (#83, #84). Stages 3 and 4 are merged (#85): stage 4,
the trial, changed the guide. **The plan is done.**
It continues the [headless mode](2026-12-23-headless-mode.md), whose section "Later: the MCP server" this plan replaces.

## Goal
- An agent in Claude Code (or in any other MCP client) builds, inspects, renders and saves forgedcc documents without a program
  written for it. One command adds the server:
  `claude mcp add forgedcc -- node C:\dev\forgedcc\tools\headless.mjs --mcp`
- The headless mode stays as it is, for programs that want plain JSON-RPC. Both use the same table of methods, the same worker, and
  the same restarts and time limits.
- **No native code, and no changes in coredcc, UberTopo or litestl.**

## What the protocol asks for now
From the [specification of 2026-07-28](https://modelcontextprotocol.io/specification/2026-07-28/changelog), the current one, and
[Claude Code's MCP page](https://code.claude.com/docs/en/mcp), both read on 2026-12-24.

- **There are two eras.** Since 2026-07-28 there is no handshake: each request carries its version, and `server/discover` says what
  the server can do. Older clients open with `initialize`. Claude Code speaks the new one from v2.1.323 (2.1.358 is installed here), and
  falls back to the old one if the server doesn't answer the first question in time.
- Several agents may share one server process over one connection, so each request has to name the state it uses. Our
  `document` id already does that.
- When a tool fails, the server answers with a normal result that has `isError: true` and some text, so that the model reads it. JSON-RPC errors are for broken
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
| A long call in the main conversation | after 2 minutes it goes on in the background |
| A server that ends during an interactive session | stays failed until the user reconnects it by hand; `claude -p` and the Agent SDK start it again |
| Closing the server on Windows | stdin is closed, and 300 ms later its processes are killed |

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
- It uses `Supervisor` directly, in place of `front.ts`. `Supervisor` takes one request at a time, while the SDK runs calls side by side, so
  **every call goes through a queue**. Without it, one call gets the answer of another.
- `Supervisor` and the queue live outside the SDK's server object, which may be made twice when a client changes to the older protocol.
- **Relative paths** start at `CLAUDE_PROJECT_DIR` when it is set, as Claude Code advises, and at the working folder otherwise. Answers give
  full paths.
- **A slow first start does no harm.** Bundling with a cold file cache takes 7 s, and Claude Code may then use the older protocol for that
  session. The server also supports the older protocol, with the same tools, and it starts well within the 30 s. `docs/mcp.md` has the user
  run `--prepare` before `claude mcp add`, which avoids it; nothing runs it by itself. A question that the client gave up on may still be
  waiting in stdin when the server is ready, with `initialize` behind it, so a test sends both at once.
- **The worker starts with the first tool call that needs it.** Clients may start a server only to ask about its protocol; the SDK's
  own client starts a second process just for that.

### The protocol code: the official SDK
**Decided:** `@modelcontextprotocol/server` 2.6.0 (2026-12-17, Apache-2.0, by the protocol's own project).
- It serves both eras from one definition, and does version errors, cancellation signals and the required fields.
- The protocol changed fundamentally in July and more revisions are announced. With the SDK, following them is an update.
- Its lower layer, `Server`, takes our JSON Schemas as they are. We keep our own checks, whose messages are written for a model.
- It is bundled like the rest, and brings `zod` and `@opentelemetry/api`. It goes in `tests/node/package.json`, where esbuild is. esbuild
  finds it from `source/` only through `NODE_PATH`; an alias to its folder doesn't work.
- **It adds 0.1 s to a start,** measured before stage 1: 190 ms from start to the first answer, against 82 ms for a bare Node script
  (medians of 15). The bundle is 850 KB. The limit set for it was 0.2 s. One definition answered both `initialize` and `server/discover`.
- Its input buffer ends the connection above 10 MiB by default. It is raised to 32 MiB.
- `@modelcontextprotocol/client` comes with it for the tests, so the server is tested against somebody else's reading of the protocol.
- *The alternative* was code of our own, a few hundred lines for both eras. It would have saved the dependency, but every new revision
  would have been ours to read and follow.

### Tools
- **Only the MCP tools get new names** (owner, 2026-12-24): the method `document.new` is the tool `document_new`. The headless mode keeps its
  names.
  - MCP allows dots in a tool's name, and so does Gemini. The APIs of Claude and OpenAI allow only letters, digits, `_` and `-`, so a client
    would have to change the name on the way to the model.
  - Descriptions and error messages name other methods. The worker is told which front end it serves, and writes the names in that style.
    Texts are not searched and replaced afterwards, since they can hold a user's own words.
- **The tools** are the methods without `shutdown`, since the client ends the server:

| Tools | Marked as |
|---|---|
| `info`, `document_summary`, `catalog`, `path_get`, `path_describe`, `render`, and later `guide` and `script_api` | reading only |
| `document_new`, `document_open`, `document_save`, `command_run`, `path_set`, `undo`, `redo`, `render_to_file` | changing something |
| `script_run` | changing something, and reaching outside the program |

- What isn't marked counts as reaching outside, so each tool says explicitly that it doesn't.
- `render` has no `path` and gives images. `render_to_file` needs a `path`, and replaces a file that is there.
- `render` is split so that a user can always allow looking without also allowing files to be written.
- The list never changes. Commands that come and go (those of later C++ plugins, for example) are reached through `catalog` and
  `command_run`.

### Results
- **Text:** the method's JSON as it is, once. No `structuredContent`: the specification then asks for the text as well, and a client may show
  the model both.
- **Pictures:** an image after the text. A comparison returns two images, and the text identifies each one.
- The server turns refusals (`-32000`), wrong parameters (`-32602`) and a process that ended (`-32002`) into results with `isError`. Each result gives the message
  first, then the status and the rest, such as what a script printed.
- **Sizes.** One rule for every tool, since names, cuts, comparisons and scripts can all make a long result:
  - Text over 30,000 characters is cut there. A line says how long it was and how to ask for less. The limit in tokens decides this
    number: 25,000 tokens are 30,000 characters even at 1.2 characters a token, and lists of numbers and ids have few characters a token.
  - An error's text is cut at 10,000, with the message first.
  - `document_summary` also gets a parameter `limit`, 1 to 200 items a list. The headless mode's default stays 200; for MCP it is 20.

### Cancelling
The worker runs one request at a time, in native code that can't be interrupted.
- **Still waiting:** it never runs.
- **Running:** it runs to its end, or to the time limit. Its answer is dropped. The next call waits until then.
- **If it changed something,** the next call that names the document isn't run. It gets a notice first, as after a restart today. The notice
  says what happened, in words that fit the tool:
  - a command, a value or a script: it finished, and `undo` takes it back;
  - `document_new` or `document_open`: the id of the document that is open now;
  - `document_save` or `render_to_file`: the file that was written.
- Refusing one call matters: if another command ran first, `undo` would take back the wrong one.
- Notices are a list, so a second one doesn't replace the first.
- **If a cancelled call also ended forgedcc's process,** as at the time limit, its answer would have said that the undo history is gone. That answer is
  dropped, so the next call has to say it. (Found while building stage 1.)

### The server doesn't end by itself
- After three deaths of the worker in a row the headless mode ends the session. Here that would leave the user with a failed server, so
  a new `Supervisor` starts from the same checkpoint, and the answer says so.
- Only if the checkpoint can't be opened does it start without a document. The checkpoint is written to a file first, and the answer names it.
- It ends when the client closes stdin. The SDK then aborts the running calls in the same way as a cancellation, and the server has to
  tell the two apart.

### Unsaved work
The client decides when the server ends, and nobody reads its stderr.
- When stdin closes, the front process **first** writes the last checkpoint, if it has unsaved changes, and only then ends the worker. Writing
  14 MB takes 32 ms, and there are 300.
- It goes to `%LOCALAPPDATA%\forgedcc\recovered`, where the ten newest are kept. `info` lists them, and `document_open` mentions one of the
  same file.
- **What is still lost:** the last edit, if the client closes while it runs or before its checkpoint is made (0.3 s after moving one of
  4,000 boxes), and everything unsaved if the client is killed without closing stdin.

### Several agents
- Agents of one Claude Code session share the server, and there is one open document. A second agent's `document_new` is refused while there
  are unsaved changes. If it goes ahead, the first agent's id is not found any more, and the message says which document is open.
- **Undo is shared as well:** one agent's `undo` may take back what another did. The instructions say that document and history are
  shared, and that agents working at the same time need a server each. In Claude Code a subagent can have its own, through `mcpServers` in
  its file.

### What the model is told
- **Instructions,** under 4,096 characters with the important part first: what forgedcc is; start with `document_new` or `document_open`, and
  name the document in every call; find commands with `catalog`; prefer a command to a script; look at the result with `render`, and with `compareWith` after
  an edit; save with `document_save`.
- **`guide`:** without parameters the topics, with `topic` one of them as Markdown: scripts, geometry, values and paths, pictures. The texts are
  sections of [headless.md](../headless.md) and [scripting-geometry.md](../scripting-geometry.md), so there is nothing to keep in step.
- **`script_api`:** finds the functions a script can call by words in their names or comments, with their signatures. Blender's server has the
  same for its API. The index is made by the TypeScript compiler from the libraries' sources at first use (1.5 s, 164 functions), and
  kept beside the bundle. It also gives the types that a signature names.
- Tools and not MCP resources, because a model looks through its tools by itself; resources are mostly attached by a user.

### Safety
- **Scripts can do anything the user can.** So can `document_save` and `render_to_file`, for files. The client asks the user before a call, and
  rules in Claude Code allow or deny each tool by name, such as `mcp__forgedcc__script_run`. The guide says so. This is no sandbox.
- The server uses only stdin and stdout, and it listens on no port.
- **A document can hold text written by a stranger,** such as names. It reaches the model as part of a JSON value, never as
  instructions of the server.

## Tests
A ctest, `forgedcc_mcp`: the SDK's client starts the real launcher. No model, WARP, so it runs in CI. Target: under 60 s there.
- Both eras: list the tools, make a model, change it, look at it, compare, save, open the file in a second server.
- Each kind of result: text, one picture, two pictures, a refusal, wrong parameters, an unknown tool, a failing script.
- Long results: 150 objects, long names, a cut and a comparison of many objects, a script's result, a script's error. The instructions and
  descriptions are under 4,096 characters.
- Calls sent side by side each get their own answer.
- No description, instruction or error message of the MCP server has a method name with a dot, and the headless mode's have no tool name.
- Cancelling: a waiting call, each kind of running one, two in a row. The call after it says what happened.
- The worker dies during a call, between two, and three times in a row: the server still answers, with the document.
- Closing stdin with unsaved changes, idle and during a script, and killing the processes after 300 ms: the recovered file opens.
- A client that only asks `server/discover` starts no worker. One that sends `server/discover` and then `initialize` gets the older protocol.
- Closing stdin ends every process. stdout holds only messages.

## Stages
A new builder agent and a PR for each.
1. **The server:** the tools' names, `--mcp`, the queue, tools, results, sizes, paths, instructions, `forgedcc_mcp`, and the guide
   `docs/mcp.md`. Cancelled calls that still wait are dropped. A command, `tools/headless.mjs --prepare`, bundles without starting, so that
   the first start is quick too.
2. **When things go wrong:** notices after a cancellation, starting again after three deaths, and unsaved work.
3. **`guide` and `script_api`.**
4. **A trial with a real model,** if the owner agrees: a few modeling tasks in Claude Code, to see which descriptions mislead and which
   results are too long. The fixes are part of it.

## For forge-planner
Not urgent. `script_api` shows a model the comments in `bind/ts` of coredcc, so a function without one is only a signature. In the order of use:
- **`run`:** its comment doesn't say that an input left out can have the value of an earlier run (`lastUsed` is true by default). A script is more
  likely to get `run` wrong than any other function in this list. For now, forgedcc's guide explains this behaviour of `run`.
- **Without a comment:** `undo`, `redo`, `canUndo`, `canRedo`, `historyState`; `float`, `list`, `quat`, `payload`, `enumParam`, `flagsParam`,
  `pointerParam`; `removeGraphNode`, `removeGraphLink`, `graphDiagnostics`, `disableDrivers`, `driverDiagnostics`.
- **From the trial (stage 4):**
  - An unknown input is refused with `has no input 'complex' (at offset 0)`. The names of the inputs there are would have saved the model a call.
  - An unknown member `rotation` of a transform suggests `location`, not `rotationEuler`.
  - `core.object.delete` and `core.block.delete` have no description, so `catalog` doesn't say that the first leaves the object's data behind.

## For the UberTopo session
Not urgent, for the same reason. In `dcc/ts` these have no comment: `DOMAIN_EDGE`, `DOMAIN_FACE`, and the classes `Topology`, `VertView`, `EdgeView`,
`FaceView`, `LoopView` and `CoedgeView`. **Done** in [UberTopo#19](https://github.com/joeedh/UberTopo/pull/19).

From the trial (stage 4), in the order of use:
- **A check whether two solids overlap.** `clearance` gives `MEETING` for parts that touch and for parts that run into each other, so the model that
  built a house tested 327,888 points by script. **Built:** `ubertopo.complex.overlaps` ([UberTopo#16](https://github.com/joeedh/UberTopo/pull/16)).
- **`validate` accepts an open mesh,** and its description doesn't say so. An output with the number of open edges, or a sentence, would do.
  **Built:** `openEdgeCount`, `openLoops` and a sentence ([UberTopo#19](https://github.com/joeedh/UberTopo/pull/19)).
- **Adding a face** to a complex, to close a hole. **Built:** `ubertopo.complex.addFace` (the same pull request), and `forgedcc.addFace` for scripts.

## Not in this plan
- HTTP, so no server for other machines. Several open documents. Long calls as MCP tasks. Prompts and resources.
- Seeing the model in a window while the agent works.
- An entry in this repository's `.mcp.json`: every session here would start the server, also in worktrees without a build.

## The owner's decisions
1. **The SDK as a dependency:** yes, and with it building stages 1 to 3 (2026-12-24).
2. **Names:** only the MCP tools are renamed; the headless mode keeps its own (2026-12-24). Draft 2 had proposed renaming both.
3. **Unsaved work goes to a recovery folder** (part of stage 2): yes (2026-12-24).
4. **Stage 4, the trial.** It uses paid model calls, so it needed its own yes. The owner answered the request with having Claude Max
   and the holidays' doubled usage, which was taken as a yes (2026-12-24).

## The pressure test
A fresh agent, 2026-12-24. It ran the headless mode, a prototype that drives `Supervisor` without `front.ts`, a stand-in package through
esbuild, and a TypeScript index. It read the SDK's source and didn't install it.

| Claim of draft 1 | Result |
|---|---|
| The SDK's `Server` takes our schemas and serves both eras | held, read only |
| The SDK can be bundled from `source/` | only with `NODE_PATH`; its start time was measured later (0.1 s) |
| `Supervisor` works without `front.ts` | **broke:** two calls at once, and the first got no answer while the second got the first one's |
| A cancelled request can be ended without counting as a death | not today: three ended the session |
| Tools marked as reading only don't change the document | held |
| Nothing outside uses the method names | held |
| With 20 items a summary stays under 50,000 characters | **broke:** 20 boxes with long names gave 130,000 |
| There is time to write the unsaved document when stdin closes | **broke** as planned: a running script held the end up for 2.9 s of the 0.3 there are |
| After three deaths the server can go on | held, even with the document |
| The compiler can make the `script_api` index | held |
| Claude Code's limits | held; three were missing |

**What changed in draft 2**
- A queue in front of `Supervisor`, and full paths from `CLAUDE_PROJECT_DIR`.
- One size limit for all results. Draft 1 limited only summaries and printed text, but cuts (68,000 characters with 600 boxes), comparisons
  (75,000) and script results (up to 16 MB) are long too.
- A cancelled call that is running is no longer ended after 10 s. That lost the undo history even for a picture, and could end the session if
  it hit a worker that was just restoring the document.
- A cancelled change makes the next call a notice, in place of a remark in a result that came after another change.
- Three deaths keep the document. Draft 1 dropped it although the checkpoint was good.
- The front process writes unsaved work before anything else. It moved to stage 2, with the restarts.
- The headless mode's default for a summary is 200 items a list, not 100.
- Several documents at once are no longer prepared for, since each agent can have its own server.

**After the review of the pull request:** the cut went from 40,000 to 30,000 characters because of the limit in tokens, and the plan now says what
a slow first start does.

**What stage 1 changed**
- Whole numbers past 2^53, and numbers too large for JSON, are refused. The SDK parses the arguments before we see them, and would hand on a rounded
  number or null.
- When the client closes, a call that still runs has 1.5 s to end, not the headless mode's 30 s. The SDK's client kills the server after 2 s, and
  forgedcc's process would outlive it.
- A prepared start takes 0.3 s to the answer to `initialize`.

**What stage 2 changed**
- When `undo` or `redo` is cancelled, the server now sends a notice as well. The list under "Cancelling" had left them out.
- To decide whether something changed, the server looks first at the undo history and then at the document's bytes. Setting a value that was already set changes no bytes but adds a
  step, and without a notice `undo` would take back the wrong one. If a change can't be taken back by `undo` (switching the active scene, for example), the notice
  says so.
- **A script that failed** gives a notice too if it cost the undo history.
- There are two kinds of notice. The server drops a notice about the document when another document is opened, but keeps a notice about a file. After a restart, "undo takes it
  back" is left out of those that wait, since the history is gone.
- **What a script did outside the document,** such as writing a file, isn't known, so there is no notice for it.
- **After three deaths** two more cases came up. If forgedcc's process can't start at all, the document is kept and each call tries again. If a document
  that can't be opened can't be written to a file either, it stays in memory.
- If a call that was still running ends in time, the server writes the copy twice. The first write holds what was known when stdin closed, and the second, newer one replaces it.
  If that call saved the document, the copy is removed.
- **The original file and the time** are in a small JSON file beside each copy. It is written first, so a copy never lacks one.
- The server never removes a copy that somebody saved to. A model that opens a copy and saves without a path would otherwise lose its work to the limit
  of ten.
- **The folder** has a fallback for systems without `LOCALAPPDATA`, and `FORGEDCC_RECOVERED` names another. The tests use that, so the
  renderer's cache stays where it is.
- **Measured:** from closing stdin until the copy is there, 10 ms for one box and 27 ms for 4,000 boxes (14 MB).
- The server does not handle a cancellation that arrives after it has already sent the answer. The client drops that answer, and gets no notice.

**What stage 3 changed**
- **Names in the texts.** The plan said that there was nothing to keep in step, but the documents name the headless mode's methods, such as
  `document.summary`, and a model has `document_summary`. `guide` replaces those names in code, and leaves `cdcc.run` and paths alone. A test checks
  that none is left. Links become the name of a topic or plain text.
- **Seven topics, not four:** `documents`, `errors` and `limits` came on top of scripts, geometry, values and pictures.
- **Left out of the topics:** the parts about JSON-RPC and `shutdown`, marked in the documents with a comment where they are single lines, and four sections
  of the geometry guide. A script of `script_run` is one undo step and has no window, so "Undo" and "Picks" would mislead there. "Saving
  and loading" is about object types that a script defines, and "When no command fits" about changing UberTopo.
- **The index is made with the bundle,** not at first use: beside the bundling, in a process of its own, so a prepared start doesn't wait for it and the
  first search is quick. Without TypeScript's compiler, which `npm ci` installs with esbuild, there is no bundle at all.
- **The index has more than 164 functions:** 210 functions, classes and constants, and the types they name. All that a script is given is in it, and
  a test compares the two.
- **The documents were reworded** where a model would have been misled: what the statuses mean, the statuses of a restart, the room that
  comes out filled, and `cdcc.run`'s inputs, which can have the values of an earlier run.
- **An example was added to the geometry guide,** and the scripts of all topics are now run by the test. Those of `headless.md` had never been tested.
- We extended comments in forgedcc's library, starting with `box`. The comment now says that a box's size is given as three lengths, not as two corners.
- Because `script_api` doesn't search commands, its answer when nothing matches now tells the model to use `catalog` for them.
- **Measured:** a prepared start takes 0.31 s to the answer to `initialize`, as before. `--prepare` takes 4.4 to 5.5 s in place of 4.0 to 4.6 on the same busy machine.
  `script_api` answers in about 20 ms the first time, when it reads the index, and in 5 ms or less after that.
- **Not covered:** a pull request that changes only the documents doesn't start CI (`paths-ignore` in `ci.yml`), although `forgedcc_mcp` tests
  their texts now. The next one with code would show a mistake.

**Stage 4, the trial** (2026-12-24)
- **How:** three runs of Claude Code 2.1.358 with Sonnet 5.6, each a fresh session with only the 17 tools of forgedcc and a limit of $3, on the software
  adapter. The prompts named no tools and asked at the end what was unclear.

  | Task | Turns | Time | Cost | Failed calls of forgedcc |
  |---|---|---|---|---|
  | A round side table with four legs | 15 | 29 s | $0.14 | 0 |
  | A house with walls, a door and three windows, checked for overlaps | 21 | 92 s | $0.30 | 1 |
  | A bookcase with two faults, a shelf through its side and a shelf without a bottom | 31 | 82 s | $0.35 | 3, one of them thrown on purpose |

- **All three were right,** checked afterwards from the saved files: all parts closed and valid, no overlap in 20 cuts, both faults repaired, and the
  original bookcase unchanged.
- **What worked without a hint:** each run read `guide` before its first script, and looked functions up in `script_api` and commands in `catalog`. No box
  was made from two corners. No result was cut.
- The guide now covers these things, which had misled the model:
  - `{"path": …}` for a block doesn't work in a script, and an enum is a number there.
  - `validate` accepts an open mesh, and looks at one mesh only. Nothing said that no command finds overlaps.
  - Deleting an object leaves its mesh behind.
  - No function adds a face.
  - The empty place in a picture of five views is black and looked like a view that failed. `renderSheet` now fills it with the background's color.
- **What the trial doesn't show:** three runs, one a task, with one model, and with no other tools beside forgedcc's. In a usual session Claude Code may load
  the tools only when it searches for them. The fixed guide hasn't been tried with a model.

**A harder trial** (2026-12-24)
- **How:** as before, with the corrected guide. The owner allowed three runs. One of them was a session of five requests.

  | Task | Turns | Time | Cost | Failed calls of forgedcc |
  |---|---|---|---|---|
  | Five changes to the house of the first trial, one after the other: a door, higher walls, an inner wall, colors with a picture in daylight, the inner wall out again | 61 | 126 s | $0.55 | 0 |
  | A house with two floors, stairs, a roof, colors and light, and two pictures | 36 | 180 s | $0.58 | 0 |
  | An office of 685 objects with seven planted faults | 30 | 119 s | $0.51 | 0 |

- **All three were right,** checked from the saved files. The repaired office has the same names and bounds as one built without the faults. All meshes are
  closed and valid. In 42 cuts through each of the two houses nothing overlaps.
- **The corrected guide helped:** in the first trial there were four failed calls, one of them on purpose, and now none. The models deleted a mesh with its object and knew that
  `validate` accepts an open mesh.
- **What cost the most tries was light.** The guide said nothing about it, so both models that made a picture searched for the exposure and the sky's
  color. Now there is a topic `light` with an example.
- **Light from the sky went through walls.** `studio` turns shadows from the environment on, but they need more than one sample, and `render` had
  no way to ask for that. Now it has `samples`. The default stays 1: light doesn't bounce, so with 64 samples a room by day is almost black, and the
  software adapter takes 5 seconds for them at 768 pixels.
- **Small things,** now in the guide or the descriptions: angles are in radians; bounds of a complex don't have its object's location; what `faceLoops`
  holds; a comparison covers only what its picture shows; 200 objects don't fit into one answer; nothing is transparent.
- **Still open:** each model wrote its own test for overlaps, which was in the request to the UberTopo session and is a command now. Nothing adds a face.
- **What it doesn't show:** still one model and one run a task, with no other tools beside forgedcc's. The topic `light` hasn't been tried with a model.
