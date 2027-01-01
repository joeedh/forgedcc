# MCP server

forgedcc as a server of tools for language models. With it, an agent in Claude Code, or in any other program that speaks the
[Model Context Protocol](https://modelcontextprotocol.io), builds, inspects, renders and saves forgedcc documents. It offers the
methods of the [headless mode](headless.md) as tools, so that guide describes most of what they do. This one says how to add the server, and what
is different.

## Adding it to Claude Code
```
node C:\dev\forgedcc\tools\headless.mjs --prepare
claude mcp add forgedcc -- node C:\dev\forgedcc\tools\headless.mjs --mcp
```
- **What it needs** is the same as for the headless mode: Node 22.13 or newer, a RelWithDebInfo build
  ([building.md](building.md)), and `npm ci` run once in `tests/node`.
- **Run `--prepare` first, and again after each build or update.** It bundles the TypeScript and ends. Without it the next start does
  that, which can take 7 seconds or more, and Claude Code then uses an older version of the protocol for that session. The tools are the same
  in both.
- **A prepared start takes about 0.3 seconds.** The first tool call takes longer, since it starts the process that loads forgedcc.
- **Options** such as `--time-limit 600` go at the end of the command. They are those of the headless mode.
- **To render on the graphics card,** add `--env FORGEDCC_ADAPTER=hardware` before the `--`. The default is the software adapter.
- **For other clients,** the command is `node`, with the path of `headless.mjs` and `--mcp` as its arguments. The server speaks over stdin and
  stdout, in the protocol's revision of 2026-07-28 and in the older ones that start with `initialize`.

## In the viewer
`pnpm viewer --mcp` serves the same tools over HTTP and shows the document as the model changes it. See
[the viewer](viewer.md#with-a-model).

## The tools
| Tool | What it does | Marked as |
|---|---|---|
| `guide` | Explains how to work with forgedcc, by topic | reading |
| `script_api` | Finds the functions that a script can call, with their parameters | reading |
| `info` | Versions, the open document and its file, the log file, documents that were not saved | reading |
| `document_summary` | Lists scenes, objects, complexes, materials, lights and cameras | reading |
| `catalog` | Finds commands, and describes one in full | reading |
| `path_get`, `path_describe` | Reads a value, and says which values there are | reading |
| `render` | Shows the scene as a picture | reading |
| `document_new`, `document_open`, `document_save` | Makes, opens or saves the document | changing |
| `command_run` | Runs a command | changing |
| `path_set` | Writes a value | changing |
| `undo`, `redo` | Takes back or repeats one step | changing |
| `render_to_file` | Writes a picture to a `.png` file | changing |
| `script_run` | Runs TypeScript | changing, and reaching outside forgedcc |
| `plugin_info`, `plugin_list` | Says whether C++ plugins work here and where the headers are, and lists those that are loaded | reading |
| `plugin_load` | Compiles a [C++ plugin](plugins.md) and loads its commands and nodes | changing, and reaching outside forgedcc |
| `plugin_remove` | Removes a plugin's commands and nodes | changing |

**What is different from the headless mode:**
- **Names** have an underscore where the methods have a dot, because the APIs of Claude and OpenAI allow no dots.
- **There is no `shutdown` and no `cancel`.** The client ends the server, and cancels calls as the protocol says.
- **`render` is two tools.** `render` gives the picture itself, and `render_to_file` writes it to `path`. A user can then allow looking without also
  allowing files to be written.
- **`document_summary`** gives 20 items a list. `limit` asks for up to 200.
- **Relative paths** start at the project's folder (`CLAUDE_PROJECT_DIR`, which Claude Code sets), or at the server's working folder if there is
  none. Answers give full paths.
- **Whole numbers past 2^53** can't be given as parameters. Set them with a script.

## How a model learns to use it
A model that has never seen forgedcc guesses, for example that a box takes two corners. Two tools answer such questions, and the server's
instructions and the description of `script_run` point to them.
- **`guide`** gives the topics with a line each, or one `topic` as Markdown: `scripts`, `geometry`, `bending`, `crossing`, `procedural`, `graph_bending`, `graph_barriers`, `graph_houses`, `graph_water`, `graph_bridges`, `values`, `documents`, `pictures`,
  `light`, `errors`, `plugins`, `cpp_errors`, `operators`, `cpp_nodes`, `cpp_node_values`, `cpp_node_changes` and `limits`. The texts are sections of the [headless mode's guide](headless.md), of
  [Geometry from scripts](scripting-geometry.md), of [Procedural graphs from scripts](scripting/procedural-graphs.md), of [Lakes and rivers](scripting/procedural-water.md), of [Bridges and culverts](scripting/procedural-bridges.md), of [C++ plugins](plugins.md) and of
  [Nodes for graphs in C++ plugins](plugins/graph-nodes.md), with the tools' names in place of the methods'.
- **`script_api`** finds functions of `cdcc` and `forgedcc` by `match`: a name such as `box`, several names, or words for what a function does, such
  as `cut hole`. It answers with the signature, the comment and the types of the parameters, for the best matches in full and for others in a
  line each. Without `match` it lists all names. Commands aren't in it: `catalog` finds those.
- **Both answer at once,** also before there is a document and while another call runs. They don't start forgedcc's process.
- **For whoever changes these documents:**
  - Their texts are part of the bundle, so a change to them makes the next start bundle again, as a change to the code does.
  - `<!-- not in the guide tool -->` leaves the paragraph, list item or table row it stands in out of `guide`.
  - `forgedcc_mcp` runs every `ts` example of the topics. The one in `cpp_nodes` needs a plugin, so `forgedcc_headless_plugins` runs it, after compiling the
    plugins of [their guide](plugins/graph-nodes.md).
- **For whoever changes the libraries:** the comments in the source are what `script_api` shows. `tools/script-api.mjs` makes its index
  together with the bundle.

## Results
- **A result is the method's JSON as text.** Pictures come after it as images. A comparison has two, first the scene as it is now and then
  the same with the changes marked. It has none if no pixel changed.
- **A long text is cut** at 30,000 characters. A line at its end says how long it was and how to ask for less.
- The server returns **an error as a result**, marked with `isError`, so that the model reads it. The message comes first, then the status, and for a
  script the line and what it printed. It is cut at 10,000 characters.
- **`guide` and `script_api`** answer with plain text, not JSON.
- The server reports a protocol error only for **a tool that doesn't exist**. The message lists the tools.

## Several calls, and cancelling
- **Calls run one after the other,** in the order they arrive.
- **A call that is cancelled while it waits never runs,** and neither does a `plugin_load` whose plugin is still being compiled: the compiler is
  ended. Any other call that is already running can't be stopped: it runs to its end or to the time
  limit, and its answer is dropped. The document **keeps the changes** that the cancelled call made.
- After such a call, the server **does not run the next call** that names the document. It answers that call with an error, once, which says what the cancelled call did:
  - A command, a value or a script finished as one undo step, so `undo` takes it back. If `undo` can't, the error says that.
  - An `undo` or `redo` did its step.
  - `document_new` or `document_open`: the id of the document that is open now.
  - `document_save` or `render_to_file`: the file that was written.
  - `plugin_load` or `plugin_remove`: the plugin that is loaded or removed now.
  - It ended forgedcc's process, for example at the time limit: the document is as it was before the call, and the undo history is gone.
- **A cancelled call that only read, was refused or changed nothing** leaves no such error. forgedcc doesn't know what a script did outside the
  document, such as writing a file, so it doesn't report that.
- **`info` shows the same text** as `notice`, without using it up.
- **One document is open at a time.** The agents of one Claude Code session share the server, the document and its undo history, so one
  agent's `undo` may take back another's edit. Agents that work at the same time need a server each. In Claude Code, a subagent gets its
  own through `mcpServers` in its file.

## What a script can do
- **Everything the user can do.** `script_run` runs with the rights of the user who started the client, so it can read and write any file and
  use the network. There is no sandbox.
- **What it is given,** and examples, are in [headless.md](headless.md#scripts), [Geometry from scripts](scripting-geometry.md) and
  [Procedural graphs from scripts](scripting/procedural-graphs.md).
- **A C++ plugin can do as much** as a script, and a mistake in it can end forgedcc's process.
- **`document_save` and `render_to_file` write files** wherever they are told to, and replace what is there.
- **A document can hold texts written by a stranger,** such as names. They reach the model as values in a result. The server's instructions
  tell the model to treat such texts as data and not as instructions, but a model may still follow them.

## Allowing and denying tools
Claude Code asks before it calls a tool, unless a rule allows or denies it. A tool's name in a rule is `mcp__forgedcc__` and the name from the table,
where `forgedcc` is the name given to `claude mcp add`. This example, for a `settings.json`, allows everything that only reads, and denies scripts
and C++ plugins:
```json
{
  "permissions": {
    "allow": [
      "mcp__forgedcc__guide",
      "mcp__forgedcc__script_api",
      "mcp__forgedcc__info",
      "mcp__forgedcc__document_summary",
      "mcp__forgedcc__catalog",
      "mcp__forgedcc__path_get",
      "mcp__forgedcc__path_describe",
      "mcp__forgedcc__plugin_info",
      "mcp__forgedcc__plugin_list",
      "mcp__forgedcc__render"
    ],
    "deny": ["mcp__forgedcc__script_run", "mcp__forgedcc__plugin_load"]
  }
}
```
- A client reads the **marks in the table** as hints. The marks enforce nothing, but the client's permission rules do.
- **Allowing `script_run` or `plugin_load` allows all the rest,** since a script or a plugin can do what every other tool does.
- Add `mcp__forgedcc__plugin_load` and `mcp__forgedcc__plugin_remove` to `allow` so that a model can use plugins **without asking you**. forgedcc itself
  never asks.

## When something goes wrong
- **forgedcc's process ends during a call,** because it crashed or ran out of time. It is started again, and the document is as it was after the last
  successful call. The undo history is gone. C++ plugins are loaded again, except one that ends the process while it is loaded. The error says all this.
- **A node of a C++ plugin ends it in every call that shows the document.** Load a corrected plugin or remove it first: see
  [When a node crashes](plugins/graph-nodes.md#when-a-node-crashes).
- forgedcc's process may **end three times** without a successful call in between. The error then says so, and the server still goes on with the document. Don't
  send the same call a fourth time.
- **The document can't be opened again** after such an end. It is written to a file in the folder for unsaved work (see below), the error
  names the file, and the server goes on without a document. If the file can't be written either, the document stays in memory, and
  each call tries both again.
- **The process can't start,** for example while forgedcc is being built. Each call tries it again, and the document is kept.
- **The log** has all that forgedcc printed. `info` names the file. There is none before the first call.
- **The server doesn't connect.** Run its command by hand. What is wrong is printed there, such as a build that is missing. If it works, it
  prints nothing and waits.

## Unsaved work
The client decides when the server ends: at the end of its session, for example. Nothing but `document_save` writes the document's own file, so
have the agent save. If it didn't, the server writes a copy as soon as the client closes the connection.
- **Where:** `%LOCALAPPDATA%\forgedcc\recovered`. On systems other than Windows it is `$XDG_STATE_HOME/forgedcc/recovered`, or
  `~/.local/state/forgedcc/recovered` if that variable isn't set. `FORGEDCC_RECOVERED` names another folder.
- **What:** a `.forge` file with the document's name, the time and its id. A small `.json` file beside it says which file the document came from.
- **Getting it back:** `info` lists the copies in `recovered`, the newest first, each with its `path`, the original `file` (null if it was never
  saved) and the `time`. `document_open` opens them like any other file. When it opens a file of which there is a newer copy, its result says
  so, also in `recovered`.
- **Save an opened copy to its own place,** by giving `document_save` a path. Without one it saves to the copy.
- **The ten newest are kept.** Older ones are removed when the next is written. A copy that somebody has saved to is theirs, so it is neither listed
  nor removed.
- **It is quick:** the file is there 10 ms after the connection closed, and after 30 ms for a document of 14 MB. Claude Code on Windows ends the
  server's processes after 300 ms.

**What is still lost:**
- An edit that is running when the client closes the connection, unless it ends before the client stops the server.
- The last edit of a large document, if the client closes in the moment after it. forgedcc then hasn't made its copy in memory yet, which takes
  0.3 seconds with 4,000 boxes.
- Everything unsaved, if the client is killed in a way that also kills the server at once.
- Everything unsaved, if the folder can't be written. In that case the server writes a message to stderr and still exits.
