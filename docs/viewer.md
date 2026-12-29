# The viewer

A small Electron window that opens a `.forge` file and lets you look around it. It never changes or saves the file.
The design is [the viewer plan](plans/2026-12-29-forge-viewer.md).

## Starting it
```
cd apps/viewer
npm install
npm start -- path/to/file.forge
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

## How it works
`main.mjs` runs `tools/headless.mjs` and sends it `document.open`, `document.summary` and `render` with `eye` and
`target`. The page gets each picture as a PNG, so what you see is forgedcc's own renderer.

## Limits
- The picture is square.
- `studio` draws with a fixed exposure (15 EV100), not the scene camera's, so a room lit only by lamps is nearly black.
- It isn't covered by ctest. `render`'s `eye` and `target` are.
