# `pnpm viewer --mcp`: the viewer serves an MCP server

## Goal
A person starts the viewer, connects a model to it, and watches in the window what the model does. Both use one
document.

## Design
- **HTTP, not stdio.** A stdio server is started by its client, and here the person starts the viewer. Electron's main
  process also can't read stdin reliably on Windows. `tools/headless.mjs --mcp` stays the stdio server.
- The command `tools/headless.mjs --mcp --http <port>` starts the MCP server of `mcp/serve.ts` over HTTP:
  - `createMcpHandler` of the SDK on a `node:http` server, at `http://127.0.0.1:<port>/mcp`, with the same tools.
  - All clients share one `Session`, so one document and one queue of calls.
  - **stdin and stdout are the parent's** (the viewer's), JSON-RPC lines with the headless mode's method names:
    `info`, `document.open`, `document.summary`, `render`. They go into the same queue.
  - To the parent it also writes notifications: `listening` once, `failed` if the port is taken, and `changed` after
    every call of a tool that isn't marked as reading. The viewer then asks `info`.
  - The end of stdin ends it, as for the stdio server: unsaved work is written to the recovered folder.
- **The parent's requests leave the model's state alone:**
  - They don't consume the notices that the model's next request is owed.
  - Their renders are not kept, so they don't push the model's out of the 4 that `compareWith` can use.
  - They have no id for the supervisor, so a crash during one is told to the model.
- **Opening a file in the window** doesn't pass `discard: true` in this mode, so it can't drop the model's unsaved work.
  After it, the model's next request about the document is refused once, saying which file the person opened.
- **The viewer:** `pnpm viewer --mcp [--port <n>] [file.forge]`; port 7345 by default.
  - It prints, and shows in the window, the `claude mcp add --transport http …` line.
  - On `changed` it reads the objects again and draws. The camera stays, unless the document is another one or had no
    objects.
  - Relative paths of the model start where `pnpm viewer` was run.

## Security
The server runs scripts and compiles plugins, so whoever can call it can run code as the user.
- It listens on 127.0.0.1 only.
- Every request needs `Authorization: Bearer <token>`. The token is random, made once, and kept in Electron's user data
  folder, so that the client's setting stays valid. It reaches the server in an environment variable.
- A request with a `Host` or an `Origin` that isn't localhost is refused (DNS rebinding, web pages).
- The body is limited to 32 MB, as for stdio.
- The token is visible in the window and the terminal, to the person who started it.

## Checks
- A test in `tests/node/mcp/` with the SDK's HTTP client: tools run; no token, a wrong token and a foreign `Origin` are
  refused; the parent's render leaves a kept render and a notice alone.
- By hand: the viewer with a client that makes a box, and a screenshot of the window showing it.

## Pressure test (2026-12-29)
A fresh agent ran experiments with the SDK.
- **Survived:** `createMcpHandler` behind a small adapter in both eras, cancelling on 2026-07-28, one session behind a
  server per request, the Host and Origin checks, a taken port.
- **Broke, and changed:**
  - The session's methods have the MCP names; the parent's are translated.
  - Windows kills the child with Electron, so the viewer waits for it before it quits.
  - The SDK's body limit is 4 MB: set to 32 MB. Responses are streamed, so that a queued call isn't taken for dead.
  - The parent's requests are sent without notices, and a crash during one is told to the client also when the
    supervisor gives up.
  - "Opened by the person" is a notice that replacing the document keeps.
  - `changed` from the checkpoint would miss a document that can't be saved, and plugin changes: it follows the call.
  - The viewer doesn't start a dead server again, which would lose the document silently.
- **Left as limits:** legacy clients can't cancel; a squatter on the port while the viewer is closed gets the token.
