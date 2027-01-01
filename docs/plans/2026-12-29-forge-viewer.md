# A basic viewer for `.forge` files

## Goal
An Electron window that opens a `.forge` file and lets a person look around it. It never changes or saves the file.

## Design
- **The headless mode draws.** The viewer's main process starts `node tools/headless.mjs` and speaks its JSON-RPC
  ([headless.md](../headless.md)). Pictures are the renderer's own, and Electron loads no native code.
  - It needs a RelWithDebInfo build, `npm ci` in `tests/node`, and `node` 22.13 or newer on the `PATH`.
  - `FORGEDCC_ADAPTER` is `hardware` unless the environment says otherwise: WARP is too slow to orbit with.
- **Rejected design:** the viewer does not draw the meshes again with WebGL. Drawing them with WebGL would be a second renderer that shows materials, lights,
  copies and script objects differently.
- **One addition to the headless mode:** `render` takes `eye` and `target` (both or neither), a perspective camera in
  place of `views`.
  - `drawn` with `RenderSettings.lookFrom`. `lookFrom` turns `frameAll` off, so `nearClip` and `farClip` are set from
    the distance between the two: distance / 1000 and distance × 1000.
  - `compareWith` works unchanged, because it copies the earlier result's camera.
  - Refused: only one of the two, together with `views`, or the two at the same point.
  - The MCP server's `render` and `render_to_file` get the parameters too, from the same table.
- **Files:** `apps/viewer/`: `package.json` (Electron is a dependency of the root's, whose `pnpm viewer` starts it), `main.mjs` (window, menu, file dialog),
  `headless.mjs` (the client), `preload.cjs`, `index.html`, `viewer.js`, `camera.mjs` (orbit math).
- **Window:** a square picture, an object list, and a toolbar.
  - Open (button, Ctrl+O, a path on the command line, or a file dropped on the window) and reload (F5).
  - Left drag orbits, right or middle drag pans, the wheel zooms, F frames the scene.
  - Toolbar: named views, `inspect` or `studio`.
  - Named views are `eye`/`target` directions in perspective; `views` is never sent.
  - Elevation stays within ±89.9°, and the zoom within 1/100 to 20 times the framed sphere's radius (vertical field of view 0.8 rad).
  - The status line shows render warnings, missing types and blocks, load issues and the summary's warnings.
  - Objects are told apart by `ref`; a reload drops hidden refs that are gone.
  - Object list: a checkbox hides an object.
- **Framing:** the union of the objects' `bounds` from `document.summary`. Objects past its first 200 are asked for page
  by page.
- **Speed:** the viewer keeps only one request in flight. Moves that arrive meanwhile are folded into the next. While dragging,
  the picture is 512 pixels; at rest it is the pane's size, at most 2048.

## Electron's safety settings
- `contextIsolation` on, `nodeIntegration` off. The preload offers only: open, render, the file dialog, and a dropped file's path (`webUtils.getPathForFile`).
- The page has a content security policy that allows its own scripts and `data:` images.
- Names from a document are written with `textContent`, never as HTML.
- A `.forge` file may hold scripts and name plugins. The viewer only calls `document.open`, `document.summary` and
  `render`.

## Checks
- `tests/node/headless/render.ts`: `eye` and `target` draw, differ from `iso`, and the refusals.
- The viewer by hand: open a saved house, orbit, hide an object, and a screenshot.
- The viewer's code isn't in ctest: it would need Electron in CI.

## Limits
- `studio` with `eye`/`target` uses exposure 15 EV100, not the scene camera's, so a lamp-lit room is nearly black (the named
  views of `render` do the same).
- The picture is square.
- Each picture is kept for a later comparison (4 at most, about 120 MB each at 2048).

## Pressure test (2026-12-29)
A fresh agent ran experiments on the hardware adapter.
- **Survived:** `lookFrom` with the clip planes, straight up and down, `compareWith`, framing from bounds (copies too, and
  paging at 1120 objects), speed (40 to 100 ms at 512), empty and junk files, the MCP server's tests.
- **Broke, and changed above:** named views jumped on the first drag (orthographic, then perspective); the exact pole spins
  the picture; unbounded zoom goes inside solids; load problems were silent; a reload could name a removed object.
- **Not measured:** the pressure test took no measurements on WARP or of bounced light in a heavy interior.
