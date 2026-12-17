# Rendering from a script

What a script can ask of `forgedcc::render` and read from its result. Each stage of the
[renderer's pipeline](plans/2026-12-17-renderer-pipeline-implementation.md) adds its settings here.
The code is in `source/forgedcc/host/render/` (`settings.h`, `result.h`, `document.cc`).

## Calling it
- `forgedcc::render(host, settings)` draws the document's scene offscreen, writes the files asked for, and returns a
  `forgedcc::RenderResult`. Make the settings with `construct('forgedcc::RenderSettings')`; every field has a default.
- From TypeScript, through coredcc's layer: `fd.render(host, s)`, as in `tests/node/smoke.test.ts`. Dispose of the
  settings and the result (`using`).
- A render that fails has only its `status` (and `adapter`). Its message says what is wrong and what to do.
- The renderer is one per process, on the adapter `FORGEDCC_ADAPTER` names: `warp` (the default) or `hardware`.

## Settings
| Field | Default | Meaning |
|---|---|---|
| `width`, `height` | 512 | The image's size, 1 to 16384 |
| `picture` | true | Draw the picture. False runs only what ids, depth or normals need; a picture file is then refused |
| `frameAll` | true | Place the camera so the whole scene fills the image, from the front, right and above |
| `eye`, `target`, `up` | (6, −8, 5), origin, +z | The camera, when `frameAll` is false |
| `orthographic`, `fovY`, `orthoHeight` | false, 0.8, 10 | The projection; `fovY` is vertical, in radians |
| `nearClip`, `farClip` | 0.1, 1000 | `frameAll` sets both |
| `sunDirection`, `sunColor`, `sunIntensity`, `sunShadowed` | | The settings' sun, in relative units |
| `environmentColor`, `environmentPath`, `environmentIntensity` | | The settings' environment; a path names a Radiance `.hdr` |
| `exposure` | 1 | Multiplies the picture under the settings' lights |
| `ev100` | 15 | The exposure for photometric values (the scene's lights, a material's emission) |
| `lightsFrom` | "auto" | "auto", "scene" or "settings" |
| `cameraFrom` | "auto" | "auto", "scene" or "settings"; the scene camera's EV100 replaces `ev100` |
| `toneMap` | "aces" | "aces" or "reinhard" |
| `samples` | 4 | 1 or 4 |
| `displayPath` | "" | The picture as an sRGB PNG |
| `depthPath` | "" | Linear view depth as a one-channel PFM, 0 for the background |
| `normalPath` | "" | World normals as a three-channel PFM |
| `idPath` | "" | Raw little-endian `uint32` ids, rows from the top |
| `idPngPath` | "" | The raw ids as a PNG, the low 24 bits as RGB. Kept for scripts that decode it; to look at, use `idColorsPath` |
| `idColorsPath` | "" | The ids as a PNG, each in a color of its own; the background is black |
| `depthPngPath` | "" | The depth as a grey PNG: near light, far dark, the background transparent |
| `depth`, `ids` | false | Keep the depth or the ids in the result without writing a file |
| `normals` | false | Keep the world normals, for `normalAt` |

- `lookFrom(ex, ey, ez, tx, ty, tz)` sets the eye and target, turns `frameAll` off and sets `cameraFrom` to "settings".
- `useCameraOf(result)` takes the camera a result was drawn with: see "The same view again" below.

## Result
| Field or function | Meaning |
|---|---|
| `status`, `adapter`, `width`, `height` | Whether it worked, on which adapter, at what size |
| counts: `objectsDrawn`, `bundlesEncoded`, `meshesBuilt`, … | What the frame did (`result.h` lists them all) |
| `startMs`, `extractMs`, `renderMs`, `writeMs`, `totalMs`, `compileMs` | Its times, in milliseconds |
| `lightsFrom`, `cameraFrom`, `lights`, `cameras` | Whose lights and camera were used; the scene's lights and cameras |
| `passes()` | The passes that ran, in order |
| `warningCount()`, `warning(i)` | The frame's problems and Dawn's log, one sentence each |
| `ids()`, `objectOf(id)` | The id table, and each id's object as pointer text |
| `idAt(x, y)`, `depthAt(x, y)`, `colorAt(x, y)` | A pixel's id, linear view depth, or picture color (0xAABBGGRR); −1 when not made |
| `idColor(id)` | That id's color in the id colors PNG, as `#rrggbb` |
| `legend()` | One line for each object in the picture: `#rrggbb id object`; empty without ids |
| `depthPngNear`, `depthPngFar` | The depths of white and black in the depth PNG, in scene units |
| `normalAt(x, y)` | The world normal, unit length; zero for the background or without `normals` |
| `positionAt(x, y)` | The world position; zero for the background or without `depth` |
| `hit(x, y)` | Whether something is drawn there, from the ids, else the depth, else the normals |
| `cameraEye`, `cameraTarget`, `cameraUp` | The camera that was used |
| `orthographic`, `fovY`, `orthoHeight`, `nearClip`, `farClip` | Its projection |
| `ev100` | The exposure that was used: the scene camera's, else the settings' |

- **Pixels** are counted from the top left. A double3 from the result holds its values in `vec`.
- **The background** has id 0 and depth 0. A position has no spare value for it, so `hit` says whether a pixel has
  something.

## Readable outputs
- **Id colors.** A color depends only on its id, so two renders of one scene agree. Ids 1 to 64 differ from each
  other by at least 27 of 255 in some channel, and ids 1 to 4,096 all differ. The formula is in
  `render/output/readable.h`. `legend()` names the objects in the picture with their colors and ids; it agrees with
  `objectOf`.
- **The depth PNG** is grey with alpha. The nearest depth in the image is white and the farthest black, with even steps
  between them, so the depth of a grey value g is `depthPngFar − g / 255 × (depthPngFar − depthPngNear)`. The
  background is transparent. The PNG has 8 bits; for exact depths, read `depthAt` or the PFM.
- **`positionAt`** works in doubles from the camera: it is the point on the pixel's ray (through its centre) whose
  distance along the view direction is the depth. In a 256-pixel square image (`scene_position`), it is on a box's
  face within 1e-5 of the distance: the largest seen was 6e-7 on a box 1 km away and 5.1e-6 on one 1 m away. A
  smaller image is less exact on a near box, because the GPU places vertices on a grid of 1/256 of a pixel.
- **`cameraTarget`** is the point on the view axis at the depth of the scene's centre (or at the near clip, when the
  centre is behind the camera). `cameraUp` is the camera's own up, at right angles to its view.

## The same view again
`settings.useCameraOf(result)` copies the camera and its EV100 from a result, sets `cameraFrom` to "settings" and
`frameAll` to false. A render with it draws byte for byte the same pixels as the render it came from, whether that
camera was framed, set by `lookFrom`, or the scene's.
- It also keeps the camera's exact frame, which scripts don't see. Working the frame out again from the eye, target
  and up can differ in its last bits, and then so can pixels. The exact frame is used while `eye`, `target` and `up`
  are still the values it set; change any of them and the camera is worked out from them again.
- The EV100 is copied because the scene camera's isn't read once `cameraFrom` is "settings".
- It fails, and changes nothing, for a result whose render failed.
