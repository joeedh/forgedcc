# The viewer

A small Electron window that opens a `.forge` file and lets you look around it. It never changes or saves the file.
The design is [the viewer plan](plans/2026-12-29-forge-viewer.md).

## Starting it
```
pnpm install
pnpm viewer path/to/file.forge
```
- **What it needs:** what [the headless mode](headless.md) needs: a RelWithDebInfo build, `npm ci` run once in
  `tests/node`, and Node 22.13 or newer on the `PATH`.
- The file is optional: you can also open one with the button or Ctrl+O, or drop it on the window.

| Environment variable | Meaning |
|---|---|
| `FORGEDCC_ADDON` | The `forgedcc.node` to draw with, instead of this checkout's build |
| `FORGEDCC_ROOT` | The checkout whose `tools/headless.mjs` is run, instead of the viewer's own |
| `FORGEDCC_ADAPTER` | `hardware` (the viewer's default) or `warp` |

## Using it
- **Orbit:** drag with the left button. **Pan:** drag with the right or middle button. **Zoom:** the wheel.
- **Frame:** the button or F. **Reload** the file: the button or F5, which keeps the camera.
- **Toolbar:** the named views, and `inspect` (shapes in even light, with lines at the edges) or `studio` (the scene's
  lights).
- **Objects:** unchecking one hides it.
- **The line at the bottom** has the picture's size and time, and whatever of the file isn't drawn.

## With a model
```
pnpm viewer --mcp [--port <n>] [file.forge]
```
The viewer then serves the [MCP server](mcp.md)'s tools at `http://127.0.0.1:7345/mcp`. It shows the line that adds it to
Claude Code, `claude mcp add --transport http …`, in the window and the terminal. The window follows what the model does.
- You and the model work on the same single document. The model saves it; the viewer never does.
- **Opening a file** is refused while the model has unsaved changes. After it, the model's next call about the document
  is refused once, which tells it what you opened.
- When you click **Reload**, the viewer fetches the model's document again and does not open the file on disk.
- **Closing the window** writes unsaved work where [the MCP server keeps it](mcp.md). Ctrl+C in the terminal may not.
- The model's relative paths start in the folder where you ran `pnpm viewer`.

**After a crash.** forgedcc's process can end while the model works, and is then started again
([what the model is told](mcp.md)). The window shows the document again by itself, except when C++ plugins with
[nodes for graphs](plugins/graph-nodes.md) are loaded:
- **Then it waits,** and keeps the last picture. Every request for the objects or a picture runs the graphs. A node that crashes would
  end the process again each time.
- The line at the bottom of the window tells you that the viewer is waiting, and names the nodes. The viewer can't tell whether one of them was the cause, so it also waits after
  other crashes.
- **It goes on by itself** after the model loads, replaces or removes a plugin.
- **Reload tries at once,** and so does opening a file. Moving the camera or hiding an object doesn't.

**Who can connect.** The server can run scripts and compile plugins, so a caller can run code as you. It listens only on
127.0.0.1, asks every request for a token, and refuses web pages. The token is in the line above and in the viewer's user
data folder, and stays the same from one run to the next. Don't paste the line anywhere others can read it. While the
viewer is closed, another program on this machine could listen on its port and be sent the token by your client.

**Limits.** A client of the protocol before 2026-07-28 can't cancel a call over HTTP: it runs anyway. An edit of an image
file on disk, outside forgedcc, is drawn at the next change or move of the camera.

## How it works
`main.mjs` runs `tools/headless.mjs` and sends it `document.open`, `document.summary` and `render` with `eye` and
`target`. The page gets each picture as a PNG, so what you see is forgedcc's own renderer.
- `shown.mjs` asks for the document, and decides when to wait after a crash. It needs no Electron.
- With `--mcp`, the headless mode tells the viewer when the model may have changed something, when its process ended and which nodes come from
  plugins (`crashed`), and when a plugin was loaded or removed (`plugins`). `source/forgedcc/ts/headless/mcp/http.ts` lists these messages.

## Limits
- The picture is square.
- **The scene's camera.** A document with a camera opens in it, and `studio` takes its exposure. Orbiting, panning, zooming,
  Frame or a named view leaves it for your own camera, which starts from the same place without its roll. The `camera`
  button goes back. A model aims the window by moving the scene's camera, and its `camera` renders give the window their
  shape.
- Without a camera, `studio` draws at 15 EV100, so a room lit only by lamps is nearly black.
- Its window isn't covered by ctest. `render`'s `eye` and `target` are, and so is what it asks for after a crash (`forgedcc_mcp_plugins`).
