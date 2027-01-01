# Rendering from a script

What a script can ask of `forgedcc::render` and read from its result. How the renderer does it is in
[renderer/](renderer/README.md).
The code is in `source/forgedcc/host/render/`: `settings.h`, `result.h`, `document.cc` (one render), `views.cc` (the
camera, framing and hiding), `sheet.cc` (several views in one picture) and `compare.h` (comparing two renders).
A program outside forgedcc renders through the [headless mode](headless.md), which offers a part of this.

- **This page** has the call, every setting, the result and the presets.
- **More about them:**
  - [Views, sheets, hiding and cutting](rendering/views.md): views; the same view again; sheets; hiding; cutting.
  - [Lights and shadows](rendering/lights.md): the scene's lights; area lights and spots; shadows; accumulated frames; soft shadows; shadows from the environment.
  - [Showing shapes](rendering/shapes.md): back faces; ambient occlusion; faces; outlines, cavity and sharpening.
  - [Averaged normals for bent shapes](rendering/smooth-shading.md): shading an object's small faces as one smooth surface; which angle; objects that share their data.
  - [Materials, images and objects of scripts](rendering/surfaces.md): scattering; image textures; objects of a script's type; many copies in one object.
  - [Files and pixel data](rendering/outputs.md): readable outputs; the `.hdr` file; a transparent background.
  - [Comparing renders](rendering/comparing.md): what changed between two renders of one camera.
  - [Bounced light](rendering/bounced-light.md): light that goes from surface to surface.

## Calling it
- `forgedcc::render(host, settings)` draws the document's scene offscreen, writes the files asked for, and returns a
  `forgedcc::RenderResult`. Make the settings with `construct('forgedcc::RenderSettings')`; every field has a default.
- From TypeScript, through coredcc's layer: `fd.render(host, s)`, as in `tests/node/smoke.test.ts`. Dispose of the
  settings and the result (`using`).
- A render that fails has only its `status` (and `adapter`). Its message says what is wrong and what to do.
- The renderer is one per process, on the adapter `FORGEDCC_ADAPTER` names: `warp` (the default) or `hardware`.
- **What it compiles is kept on disk,** in `%LOCALAPPDATA%\forgedcc\render-cache`: shader programs, the driver's pipelines, and on WARP the
  environment's reflections. The first render ever takes 6 to 8 seconds, and the first of a later process about 1.
  - `FORGEDCC_RENDER_CACHE` names another folder, or turns it off with `off`.
  - Pictures are the same with and without it. The folder stays under about 256 MB, and it can be deleted at any time.

## Settings
| Field | Default | Meaning |
|---|---|---|
| `width`, `height` | 512 | The image's size, 1 to 16384 |
| `picture` | true | Draw the picture. False runs only what ids, depth or normals need; a picture file is then refused |
| `frameAll` | true | Place the camera so the whole scene fills the image, from the front, right and above |
| `view` | "" | A named view: `front`, `back`, `left`, `right`, `top`, `bottom` or `iso`. See [Views](rendering/views.md#views) |
| `frameOn` | "" | An object to frame instead of the whole scene, as pointer text |
| `backFaces` | "hidden" | "marked" draws back faces pure magenta where they are seen. See [Back faces](rendering/shapes.md#back-faces) |
| `cut.on`, `.point`, `.normal` | false, origin, (0, −1, 0) | Cuts the scene by a plane: what `cut.normal` points to is left out. See [Cutting](rendering/views.md#cutting) |
| `cut.colorFrom`, `.color`, `.overlapColor` | "settings", (0.8, 0.25, 0.1), (1, 0.8, 0) | The cut faces' colors: one for all, or with "object" each object's own; and the color of overlaps |
| `ao.on`, `ao.radius`, `ao.strength` | false, 0, 1 | Ambient occlusion. See [Ambient occlusion](rendering/shapes.md#ambient-occlusion) |
| `outline.on`, `.strength`, `.width`, `.smoothAngle` | false, 0.85, 1, 0.35 | Outlines. See [Outlines, cavity and sharpening](rendering/shapes.md#outlines-cavity-and-sharpening) |
| `cavity.on`, `.ridge`, `.valley`, `.width` | false, 0.5, 0.7, 1 | Convex edges lighter, concave ones darker |
| `sharpen.on`, `.strength` | false, 0.5 | Sharpens the picture |
| `scatter.on`, `.colorAfter` | false, true | Subsurface scattering, for materials whose Subsurface is above 0. See [Scattering](rendering/surfaces.md#scattering) |
| `faces` | false | Keep each pixel's face and copy, for `faceAt` and `instanceAt`. Turns the ids on. See [Faces](rendering/shapes.md#faces) |
| `faceColorsPath` | "" | The faces as a PNG, each face of each object in a color of its own; the background is black |
| `eye`, `target`, `up` | (6, −8, 5), origin, +z | The camera, when `frameAll` is false |
| `orthographic`, `fovY`, `orthoHeight` | false, 0.8, 10 | The projection; `fovY` is vertical, in radians |
| `nearClip`, `farClip` | 0.1, 1000 | `frameAll` sets both |
| `sunDirection`, `sunColor`, `sunIntensity`, `sunShadowed` | | The settings' sun, in relative units |
| `environmentColor`, `environmentPath`, `environmentIntensity` | | The settings' environment; a path names a Radiance `.hdr` |
| `imageFolder` | "" | Where Image Texture nodes' relative paths start. Empty refuses relative paths, with a warning, since a document doesn't know its own folder |
| `exposure` | 1 | Multiplies the picture under the settings' lights |
| `ev100` | 15 | The exposure for photometric values (the scene's lights, a material's emission) |
| `lightsFrom` | "auto" | "auto", "scene", "settings" or "inspection" (see "Presets" below) |
| `cameraFrom` | "auto" | "auto", "scene" or "settings"; the scene camera's EV100 replaces `ev100` |
| `sceneExposure` | false | Take the scene camera's EV100 also when the camera isn't the scene's |
| `forceEv100` | false | `ev100` counts also when the camera is the scene's |
| `toneMap` | "aces" | "aces", "reinhard" or "plain": the exposed color clipped to 1 (`docs/color.md`) |
| `samples` | 4 | Samples a pixel, 1 or 4. With `accumulate` above 1 the main pass takes one |
| `accumulate` | 1 | Samples averaged into the picture: 1 to 4096. See [Accumulated frames](rendering/lights.md#accumulated-frames) |
| `environmentShadows` | false | With `accumulate` above 1: objects keep each other's light from the environment. See [Shadows from the environment](rendering/lights.md#shadows-from-the-environment) |
| `sunShadowSplit` | "auto" | "auto", "always" or "never": whether the sun's shadow map is split in four, for fine shadows on wide ground. See [The sun on wide ground](rendering/lights.md#the-sun-on-wide-ground) |
| `bouncedLight.on`, `.rays` | false, 32 | Light goes from surface to surface. See [Bounced light](rendering/bounced-light.md) |
| `pointShadowSize` | 512 | A point light's shadow cube's faces, in texels square: 128 to 2048. See [Shadows](rendering/lights.md#shadows) |
| `transparent` | false | Leave the background out: the picture gets an alpha channel. See [A transparent background](rendering/outputs.md#a-transparent-background) |
| `displayPath` | "" | The picture as an sRGB PNG |
| `hdrPath` | "" | The picture's linear radiance before the tone map, as a Radiance `.hdr`. See [The `.hdr` file](rendering/outputs.md#the-hdr-file) |
| `depthPath` | "" | Linear view depth as a one-channel PFM, 0 for the background |
| `normalPath` | "" | World normals as a three-channel PFM |
| `idPath` | "" | Raw little-endian `uint32` ids, rows from the top |
| `idPngPath` | "" | The raw ids as a PNG, the low 24 bits as RGB. Kept for scripts that decode it; to look at, use `idColorsPath` |
| `idColorsPath` | "" | The ids as a PNG, each in a color of its own; the background is black |
| `depthPngPath` | "" | The depth as a grey PNG: near light, far dark, the background transparent |
| `depth`, `ids` | false | Keep the depth or the ids in the result without writing a file |
| `normals` | false | Keep the world normals, for `normalAt` |

- `lookFrom(ex, ey, ez, tx, ty, tz)` sets the eye and target, turns `frameAll` off and sets `cameraFrom` to "settings".
- `useCameraOf(result)` takes the camera a result was drawn with: see [The same view again](rendering/views.md#the-same-view-again).
- `hide(object)`, `isolate(object)` and `showAll()` choose the objects drawn: see [Hiding](rendering/views.md#hiding).
- `cutAt(side, at)` turns the cut on and places it by a view's name: see [Cutting](rendering/views.md#cutting).
- `usePreset(name)` sets several fields at once: "inspect" or "studio". See "Presets" below.

## Result
| Field or function | Meaning |
|---|---|
| `status`, `adapter`, `width`, `height` | Whether it worked, on which adapter, at what size |
| counts: `objectsDrawn`, `bundlesEncoded`, `meshesBuilt`, `castGroups`, `castersDrawn`, `shadowMaps`, `shadowedLights`, … | What the frame did (`result.h` lists them all); the last four are the groups of objects the shadow maps draw, the objects drawn times the maps and cube faces that drew them, the maps (the sun's and each point light's cube), and the point lights that cast shadows |
| `sunShadowMaps` | The sun's shadow maps: 0 without a shadow from it, 1, or 4 with `sunShadowSplit`. In a sheet, the most that a tile has |
| `startMs`, `generateMs`, `extractMs`, `renderMs`, `writeMs`, `totalMs`, `compileMs`, `cutMs` | Its times, in milliseconds. `generateMs` is for [procedural graphs](scripting/procedural-graphs.md#generated-objects) that had changed |
| `lightsFrom`, `cameraFrom`, `lights`, `cameras` | Whose lights and camera were used; the scene's lights and cameras |
| `passes()` | The passes that ran, in order |
| `warningCount()`, `warning(i)` | The frame's problems and Dawn's log, one sentence each |
| `ids()`, `objectOf(id)` | The id table, and each id's object as pointer text |
| `idAt(x, y)`, `depthAt(x, y)`, `colorAt(x, y)` | A pixel's id, linear view depth, or picture color (0xAABBGGRR, where AA is ff unless the background is transparent); −1 when not made |
| `idColor(id)` | That id's color in the id colors PNG, as `#rrggbb` |
| `legend()` | One line for each object in the picture: `#rrggbb id object`; empty without ids |
| `depthPngNear`, `depthPngFar` | The depths of white and black in the depth PNG, in scene units |
| `normalAt(x, y)` | The world normal, unit length; zero for the background or without `normals` |
| `positionAt(x, y)` | The world position; zero for the background or without `depth` |
| `hit(x, y)` | Whether something is drawn there, from the ids, else the depth, else the normals |
| `cameraEye`, `cameraTarget`, `cameraUp` | The camera that was used |
| `orthographic`, `fovY`, `orthoHeight`, `nearClip`, `farClip` | Its projection |
| `ev100` | The exposure that was used: the scene camera's, else the settings' |
| `hdrToNits` | With `hdrPath` under the scene's lights: a value in the file times this is nits. 0 otherwise |
| `backFacePixels` | With `backFaces` "marked": how many pixels were drawn magenta |
| `aoRadius` | With `ao.on`: the radius used, in scene units; 0 otherwise |
| `samples` | The samples averaged into the picture: `accumulate` |
| `scatterObjects` | With `scatter.on`: the objects drawn again because they scatter; 0 means no material drawn scatters |
| `gatherMs`, `gatherRays` | With `bouncedLight.on`: how long gathering the light took, and its rays. 0 when the last picture's light was used again |
| `tileAt(x, y)` | In a sheet, the view of the tile there; "" elsewhere and in a render that isn't a sheet |
| `isCut(x, y)` | With `cut.on`: whether the pixel shows a cut face |
| `cutAreas()`, `overlaps()` | With `cut.on`: the area of each object's cut face, and the overlaps between them. See [Cutting](rendering/views.md#cutting) |
| `faceAt(x, y)` | With `faces`: the face there as pointer text; "" for the background or an object without faces. See [Faces](rendering/shapes.md#faces) |
| `instanceAt(x, y)` | With `faces`: the key of the copy there, as 32 hexadecimal digits; "" where no copy is. See [Many copies in one object](rendering/surfaces.md#many-copies-in-one-object) |

- **Pixels** are counted from the top left. A double3 from the result holds its values in `vec`.
- The id and the depth of a background pixel are both 0. A position has no spare value for it, so `hit` says whether a pixel has
  something.

## Presets
`settings.usePreset(name)` sets these fields and nothing else; other fields keep what the script gave them.

| Preset | Sets | For |
|---|---|---|
| "inspect" | `ao.on`, `outline.on`, `cavity.on`, `faces`, `ids`; `toneMap` "plain"; `lightsFrom` "inspection" | Looking at a part's shape: every face and edge readable, flat even light, true colors |
| "studio" | `ao.on`; `sharpen.on` with `strength` 0.3; `scatter.on`; `bouncedLight.on`; `environmentShadows`; `environmentColor` 0.3; `sunDirection` (0.45, 0.7, −0.9) | A picture to show people, under the scene's lights, or the preset's if it has none |

- **"studio" and bounced light:** a new picture of a furnished house takes about a second longer at 512². For a quick look, set
  `bouncedLight.on = false` after the preset.
- **"studio" and `accumulate`:** the preset leaves `accumulate` alone. More samples give soft shadows and smooth edges. Its
  `environmentShadows` counts only without bounced light, and then only with `accumulate` above 1.
- **"studio" without lights in the scene:** the settings' lights are used, and the preset changes two of them.
  - Their usual environment (0.05) leaves every face in the shade almost black, and too dark for ambient occlusion.
  - Their usual sun stands high, so the front and the side of a building look alike. The preset's comes from the front
    left and lower. From `iso` the roof, the front and the side each get a tone of their own.
  - For another light, set `sunDirection` or `environmentColor` after the preset. A scene with a visible light of its own
    isn't changed.
- Another name is an error: `There is no preset "bright": use "inspect" or "studio".`
- A preset can't guess a path: give `idColorsPath` or `faceColorsPath` for those pictures.
- **The inspection lights** (`lightsFrom` "inspection") are an even white environment of 0.7 and a light of 0.6
  travelling along the view, without shadows, in relative units: `exposure` applies, and the camera's EV100 doesn't.
  The plan started from 0.5 and 1.5. More of the light from the environment lets AO show more in pockets, and the
  faces that face the camera stay under white with the plain tone map.
- **Which to use.**
  - To check a part's geometry (a missing face, a small step, a fillet): "inspect", with `faceAt` to name what is
    seen.
  - For a picture of a scene with its own lights and materials: "studio", or nothing.
  - For a diagram: outlines alone, on the default lights.
