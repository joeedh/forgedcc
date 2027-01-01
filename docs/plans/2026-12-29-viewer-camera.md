# Plan: the viewer shows what the model renders (2026-12-29)

One new branch and PR from the merged `master`. Order: 1, 2 (server), then 3, 4 (viewer needs them).

## 1. Shadow resolution setting
- `render` and `render_to_file` take `pointShadowSize` (128 to 2048, default 512), as the warning says.
- It is kept with the render, so `compareWith` draws with the same value.

## 2. Width and height
- `render` takes `width` and `height` (16 to 2048). `size` stays as the shorthand for a square.
- Giving `size` with either of them is refused. Sheets of several views use width × height tiles.

## 3. Exposure from the scene camera
- Today only the `camera` view uses its EV100; `iso`, `front` and `eye`/`target` use 15.
- New rule: if the scene has a camera, every view takes its EV100. Without one, 15 as now.
- `render` also takes `ev100` to override it.
- Native change in `host/render/document.cc`, opt-in by a setting, so scripts' `forgedcc::render` is unchanged.

## 4. The window uses the scene camera
- The render result reports the camera used; `eye`/`target` renders also take `fov`.
- The viewer draws at its pane's aspect, and opens in the scene camera when there is one.
- A new `camera` button returns to it.
- A model aims the window by moving that camera: the window follows until you orbit, pan or zoom.
- Orbiting starts from the camera's position and field of view. Its roll and orthographic projection are dropped.

## Checks
- A fresh agent tries to break this plan first; findings go in `docs/plans/`.
- Tests for each new parameter, the exposure rule and `compareWith`; docs updated.
- Rebuild the library scene with realistic light values and a 16:9 camera, and compare the window to the render.
- Needs a native build (about 10 GB; 14 GB was free). I check the disk first.

## Pressure test (2026-12-29)
A fresh agent read the code (no experiments).
- **Survived:** `pointShadowSize` is native and bound, named views already frame non-square pictures, only the `camera`
  view takes the camera's EV100, an opt-in leaves scripts unchanged, a camera edit already notifies the viewer.
- **Broke, and changed:**
  - A camera has no aspect. The window takes the aspect of the model's last `camera` render (a `shot` notification).
  - The viewer does not orbit about `cameraTarget`, which works badly as a pivot. The viewer takes where the view ray first enters an object's box,
    kept within the zoom limits, which also keeps the clip planes usable.
  - Forcing `ev100` needs its own flag, since the camera's always wins: two settings, `sceneExposure` and `forceEv100`.
  - The camera's EV100 is taken for `studio` only, so `inspect` looks as before.
  - A sheet's height is limited too, and its tiles are not square.
- **Settled:** `width` and `height` are given together. `compareWith` keeps the earlier exposure. Cubes of 2048 take up
  to 1.6 GB of GPU memory, which the docs say. An orthographic camera's orbit starts at the pivot like any other.
