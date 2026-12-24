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

## The tools
| Tool | What it does | Marked as |
|---|---|---|
| `info` | Versions, the open document and its file, the log file | reading |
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

**What is different from the headless mode:**
- **Names** have an underscore where the methods have a dot, because the APIs of Claude and OpenAI allow no dots.
- **There is no `shutdown`.** The client ends the server.
- **`render` is two tools.** `render` gives the picture itself, and `render_to_file` writes it to `path`. A user can then allow looking without also
  allowing files to be written.
- **`document_summary`** gives 20 items a list. `limit` asks for up to 200.
- **Relative paths** start at the project's folder (`CLAUDE_PROJECT_DIR`, which Claude Code sets), or at the server's working folder if there is
  none. Answers give full paths.
- **Whole numbers past 2^53** can't be given as parameters. Set them with a script.

## Results
- **A result is the method's JSON as text.** Pictures come after it as images. A comparison has two, first the scene as it is now and then
  the same with the changes marked. It has none if no pixel changed.
- **A long text is cut** at 30,000 characters. A line at its end says how long it was and how to ask for less.
- **An error is a result as well,** marked with `isError`, so that the model reads it. The message comes first, then the status, and for a
  script the line and what it printed. It is cut at 10,000 characters.
- **Only a tool that doesn't exist** is an error of the protocol. The message lists the tools.

## Several calls, and cancelling
- **Calls run one after the other,** in the order they arrive.
- **A call that is cancelled while it waits never runs.** One that is already running can't be stopped: it runs to its end or to the time
  limit, and its answer is dropped. **What it did to the document stays,** and nothing says so yet. After cancelling a change, look at the document
  before going on. `undo` takes back a command, a value or a script that finished.
- **One document is open at a time.** The agents of one Claude Code session share the server, the document and its undo history, so one
  agent's `undo` may take back another's edit. Agents that work at the same time need a server each. In Claude Code, a subagent gets its
  own through `mcpServers` in its file.

## What a script can do
- **Everything the user can do.** `script_run` runs with the rights of the user who started the client, so it can read and write any file and
  use the network. There is no sandbox.
- **What it is given,** and examples, are in [headless.md](headless.md#scripts) and [Geometry from scripts](scripting-geometry.md).
- **`document_save` and `render_to_file` write files** wherever they are told to, and replace what is there.
- **A document can hold texts written by a stranger,** such as names. They reach the model as values in a result. The server's instructions
  say that such texts are data and not instructions, but that is no guarantee.

## Allowing and denying tools
Claude Code asks before it calls a tool, unless a rule allows or denies it. A tool's name in a rule is `mcp__forgedcc__` and the name from the table,
where `forgedcc` is the name given to `claude mcp add`. This example, for a `settings.json`, allows everything that only reads, and denies scripts:
```json
{
  "permissions": {
    "allow": [
      "mcp__forgedcc__info",
      "mcp__forgedcc__document_summary",
      "mcp__forgedcc__catalog",
      "mcp__forgedcc__path_get",
      "mcp__forgedcc__path_describe",
      "mcp__forgedcc__render"
    ],
    "deny": ["mcp__forgedcc__script_run"]
  }
}
```
- **The marks in the table are hints for the client.** They enforce nothing, but the rules do.
- **Allowing `script_run` allows all the rest,** since a script can do what every other tool does.

## When something goes wrong
- **forgedcc's process ends during a call,** because it crashed or ran out of time. It is started again, and the document is as it was after the last
  successful call. The undo history is gone. The error says all this.
- **It ends three times without a successful call in between.** The server stays, but every call then gives an error. Reconnect it (in Claude
  Code, with `/mcp`), and open the last saved file.
- **Unsaved work is lost when the server ends,** which the client decides: at the end of its session, for example. Have the agent save.
- **The log** has all that forgedcc printed. `info` names the file. There is none before the first call.
- **The server doesn't connect.** Run its command by hand. What is wrong is printed there, such as a build that is missing. If it works, it
  prints nothing and waits.
