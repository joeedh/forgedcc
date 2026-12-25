# Rendering from a script

What a script can ask of `forgedcc::render` and read from its result. How the renderer does it is in
[renderer/](renderer/README.md).
The code is in `source/forgedcc/host/render/`: `settings.h`, `result.h`, `document.cc` (one render), `views.cc` (the
camera, framing and hiding), `sheet.cc` (several views in one picture) and `compare.h` (comparing two renders).
A program outside forgedcc renders through the [headless mode](headless.md), which offers a part of this.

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
| `view` | "" | A named view: `front`, `back`, `left`, `right`, `top`, `bottom` or `iso`. See "Views" below |
| `frameOn` | "" | An object to frame instead of the whole scene, as pointer text |
| `backFaces` | "hidden" | "marked" draws back faces pure magenta where they are seen. See "Back faces" below |
| `cut.on`, `.point`, `.normal` | false, origin, (0, −1, 0) | Cuts the scene by a plane: what `cut.normal` points to is left out. See "Cutting" below |
| `cut.colorFrom`, `.color`, `.overlapColor` | "settings", (0.8, 0.25, 0.1), (1, 0.8, 0) | The cut faces' colors: one for all, or with "object" each object's own; and the color of overlaps |
| `ao.on`, `ao.radius`, `ao.strength` | false, 0, 1 | Ambient occlusion. See "Ambient occlusion" below |
| `outline.on`, `.strength`, `.width`, `.smoothAngle` | false, 0.85, 1, 0.35 | Outlines. See "Outlines, cavity and sharpening" below |
| `cavity.on`, `.ridge`, `.valley`, `.width` | false, 0.5, 0.7, 1 | Convex edges lighter, concave ones darker |
| `sharpen.on`, `.strength` | false, 0.5 | Sharpens the picture |
| `scatter.on`, `.colorAfter` | false, true | Subsurface scattering, for materials whose Subsurface is above 0. See "Scattering" below |
| `faces` | false | Keep each pixel's face, for `faceAt`. Turns the ids on. See "Faces" below |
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
| `toneMap` | "aces" | "aces", "reinhard" or "plain": the exposed color clipped to 1 (`docs/color.md`) |
| `samples` | 4 | Samples a pixel, 1 or 4. With `accumulate` above 1 the main pass takes one |
| `accumulate` | 1 | Samples averaged into the picture: 1 to 4096. See "Accumulated frames" below |
| `environmentShadows` | false | With `accumulate` above 1: objects keep each other's light from the environment. See "Shadows from the environment" below |
| `bouncedLight.on`, `.rays` | false, 32 | Light goes from surface to surface. See [Bounced light](rendering/bounced-light.md) |
| `pointShadowSize` | 512 | A point light's shadow cube's faces, in texels square: 128 to 2048. See "Shadows" below |
| `transparent` | false | Leave the background out: the picture gets an alpha channel. See "A transparent background" below |
| `displayPath` | "" | The picture as an sRGB PNG |
| `hdrPath` | "" | The picture's linear radiance before the tone map, as a Radiance `.hdr`. See "The `.hdr` file" below |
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
- `hide(object)`, `isolate(object)` and `showAll()` choose the objects drawn: see "Hiding" below.
- `cutAt(side, at)` turns the cut on and places it by a view's name: see "Cutting" below.
- `usePreset(name)` sets several fields at once: "inspect" or "studio". See "Presets" below.

## Result
| Field or function | Meaning |
|---|---|
| `status`, `adapter`, `width`, `height` | Whether it worked, on which adapter, at what size |
| counts: `objectsDrawn`, `bundlesEncoded`, `meshesBuilt`, `castGroups`, `castersDrawn`, `shadowMaps`, `shadowedLights`, … | What the frame did (`result.h` lists them all); the last four are the groups of objects the shadow maps draw, the objects drawn times the maps and cube faces that drew them, the maps (the sun's and each point light's cube), and the point lights that cast shadows |
| `startMs`, `generateMs`, `extractMs`, `renderMs`, `writeMs`, `totalMs`, `compileMs`, `cutMs` | Its times, in milliseconds. `generateMs` is for [procedural graphs](scripting-geometry.md#generated-objects) that had changed |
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
| `cutAreas()`, `overlaps()` | With `cut.on`: the area of each object's cut face, and the overlaps between them. See "Cutting" below |
| `faceAt(x, y)` | With `faces`: the face there as pointer text; "" for the background or an object without faces |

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

## The `.hdr` file
`settings.hdrPath` writes the light of the picture itself, before it is turned into a picture: linear Rec. 709, without
the clipping and rounding of the PNG. Writing it changes no byte of the PNG written in the same call.
- **Under the scene's lights the values are exposed.** The lights are multiplied by the exposure before anything is
  drawn, so a value is nits / (1.2 · 2^EV100). `result.ev100` is that EV100, and `result.hdrToNits` is 1.2 · 2^EV100:
  multiply a value by it to get nits. A sky of 250 nits at EV100 7 is 1.63 in the file, and 1.63 × 153.6 is 250.
- **Under the settings' or the inspection lights** the values are in those lights' relative units, `exposure` isn't in
  them, and `hdrToNits` is 0.
- **What isn't in it:** `exposure`, the tone map, outlines, cavity, sharpening and the magenta of marked back faces, all
  of which come later. AO, shadows, `samples` and `accumulate` are in it.
- **Precision:** each channel is within 1% of the pixel's largest channel (the format keeps 8 bits a channel and one
  exponent a pixel, and rounds down).
- **The top of the range:** the renderer cuts radiance at 65,000. A warning counts the pixels that reach it: "12 pixels
  in the .hdr file are cut at about 65000, the most the renderer holds: their radiance is higher. Raise the EV100, or
  lower the lights, to keep it." In an accumulated frame a pixel counts when its average reaches the limit.
- The file has no alpha: see the next section. A path that can't be written is an error, and so is `hdrPath` with
  `picture` false. A sheet's file covers the whole sheet.

## A transparent background
`settings.transparent = true` draws the objects alone, to lay over something else. The environment isn't shown, also
when it is a picture, but it still lights the objects and is reflected in them.
- **The alpha** of a pixel is the share of it that objects cover: in steps of 1/4 with `samples` 4, 0 or 1 with
  `samples` 1, and in steps of 1/N with `accumulate` N. Use `accumulate` for smooth
  edges: at 64 samples the alpha along an edge is within 0.015 of the true coverage on average and 0.05 at worst, and
  with `samples` 4 within 0.09 and 0.22.
- **The color isn't multiplied by the alpha** (straight alpha, as PNG wants it), so the edge of a red object is red and
  not a dark red. Where the alpha is 0 the color is 0. Pixels that objects cover fully have the same bytes as without
  `transparent`.
- **Outlines** along the object's edge have the edge's alpha. In a single frame an outline is found at pixels' centres,
  so a pixel that objects cover only outside its centre shows their color without the line, as it does in the opaque
  picture. With `accumulate` the line keeps its color to the edge.
- **Back faces marked** are opaque magenta.
- **With `hdrPath`** the `.hdr` has a black background, and its edge pixels are darker by what isn't covered. A warning
  says so.
- **Exposure:** the warning for an almost black or white picture (mean brightness under 2% or over 98%) looks at the
  objects alone.
- **Sheets** have alpha too, and their unused places are empty. **`compareRenders`** works as usual between two
  transparent renders. Between a transparent and an opaque one, the background counts as only shaded.

## The same view again
`settings.useCameraOf(result)` copies the camera and its EV100 from a result, sets `cameraFrom` to "settings" and
`frameAll` to false. A render with it draws byte for byte the same pixels as the render it came from, whether that
camera was framed, set by `lookFrom`, or the scene's.
- It also keeps the camera's exact frame, which scripts don't see. Working the frame out again from the eye, target
  and up can differ in its last bits, and then so can pixels. The exact frame is used while `eye`, `target` and `up`
  are still the values it set; change any of them and the camera is worked out from them again.
- The EV100 is copied because the scene camera's isn't read once `cameraFrom` is "settings".
- It fails, and changes nothing, for a result whose render failed.

## Views
`settings.view` names an orthographic view that frames the scene. z is up and the front of the scene faces −y.
- `front` looks along +y, `back` along −y, `left` along +x and `right` along −x, all with +z up.
- `top` looks down with +y up in the picture, and `bottom` looks up with −y up, so +x is to the right in both.
- `iso` looks from (1, −1, 1), the front, right and above, with +z up.
- The framing fits the corners of the scene's bounds to the picture, so the larger side of the scene fills it but for a
  5% margin. In the six straight views (`scene_views`), the outline of a box-shaped scene lies within 2 pixels of that
  margin.
- A view uses the settings' camera, even with `cameraFrom` "auto" and a camera in the scene. With `cameraFrom` "scene",
  or with `frameAll` false (which `lookFrom` and `useCameraOf` set), it is an error.
- `frameOn` frames one object, with a named view or with `frameAll`. Its bounds take the place of the scene's.
- Hidden objects (below) aren't framed.

## Hiding
- `settings.hide(object)` leaves an object out of this render: the picture, the ids, the framing and the shadows.
  `isolate(object)` draws only the objects isolated, and `showAll()` clears both lists. Name an object as
  `coredcc::sceneObjects` and `objectOf` write it.
- **An object whose geometry can't be read** is left out of every render, with a warning that names it and says why, until it
  is changed. It may be hidden or isolated like any other; `frameOn` refuses it, as there is nothing to frame.
- A hidden object stays in the document and in the renderer's memory, so drawing it again uploads nothing.
- Naming something that isn't an object in the scene is an error that names it.
- `fd.drawnObjects(host)` lists the objects a render of the whole scene would draw, without drawing: read `ids()` and
  `objectOf(id)` of its result. Lights, empty groups and hidden objects aren't in it.

## Cutting
A plane cuts the scene for one render, to look inside it. What is on one side is left out, and closed solids show a filled
face where they are cut. The document doesn't change.
- **`settings.cutAt("front", 0.5)`** leaves out what is in front of y = 0.5 and turns the cut on. The view `front` then
  looks straight at the cut. `side` is `front`, `back`, `left`, `right`, `top` or `bottom`.
- **Any other plane:** set `cut.on`, `cut.point` and `cut.normal`. The side the normal points to is left out. It needn't be
  unit length.
- **Colors** are linear, from 0 to 1, and matte. With `cut.colorFrom` "object" each cut face has its object's base color. A
  material made by a shading network gives its own base color field, not the network's color.
- **What the result says:**
  - `isCut(x, y)`: whether the pixel shows a cut face. The cut turns the ids on for this.
  - `cutAreas()`: one line for each object the plane cuts, its whole area in scene units squared and the object, as
    `0.36 @block(…) : coredcc.Object`. The area is 0 for one that isn't filled.
  - `overlaps()`: one line for each two objects whose cut faces overlap, as `0.105 <object> and <object>`.
  - `cutAreaCount` and `overlapCount`: how many there are. With `cut.most` above 0 each list has at most that many lines, for
    the largest areas, the largest first. In a scene of thousands of objects that saves making the texts.
  - `idAt` and `objectOf` give a cut face its object. Where two overlap they give the one first in the id table. `faceAt`
    gives "" on a cut face, which is no face of the model.
  - `compareRenders` counts a pixel as changed when only one of the two renders shows a cut face there.
- **The camera stays.** Framing, `cameraTarget` and AO's automatic radius are those of the whole scene, so pictures at
  several places of the plane match.
- **Shadows:** the part left out casts none. Light falls into the opened solid, and cut faces block it.
- **Lines:** outlines go round a cut face. Cavity doesn't reach its edges, since it stays within one id.
- **Touching parts** have one color with `colorFrom` "settings", so without outlines you can't tell them apart on the cut.
  Use outlines, or `colorFrom` "object".
- **Sheets** cut every tile by the same plane. Hidden objects aren't cut.
- **The values are checked with the cut off too.** A bad one is refused with its name, as "cut.normal is (0, 0, 0): give the
  direction to the side to leave out, as (0, -1, 0). It needn't be unit length."

**Rooms that stay open.** A space marked `EMPTY` stays open and one marked `SOLID` is filled. A space without a mark is judged
by its faces.
- **Where a solid and an empty space cross,** the solid is filled. Join or subtract such solids first: where a room only
  crosses a solid, the room can be filled although it is marked.
- **A missing wall** gives a warning, as "A wall of 'House' is missing where it is cut", since a room can then be filled.
- **Mark a space by a point in it,** in world coordinates:
  `ubertopo.complex.setOccupancyAt(object='scene.objects["House"]' point=(2.0, 2.0, 2.0) value='EMPTY')`.
  - It answers with `face` and `side`, a face on the space's border and the side of it that the space is on, so a script
    can read the mark back with that face's `occupancyFront` or `occupancyBack`.
  - It refuses a point outside, one on a face or too near one to tell, and one that more than one space claims, each with
    its own message and with nothing changed.
  - It is one undo step, and `UNKNOWN` takes a mark back. The marks are saved with the document, and stay when the model
    is edited. The outside can't be marked.
- **Or by a face on its border:** `ubertopo.complex.setOccupancy(face='<face>' side='BACK' value='EMPTY')`, with the face as
  `faceAt` gives it. `FRONT` is the side the face's normal points to. This takes care with a room that is filled: its faces
  point away from it, so from inside the room you look through them and `faceAt` gives another room's face. Look from inside
  the wall in front of the room, with `lookFrom`; the room is then at the face's `BACK`.
- **Check with another cut** through the room: its area in `cutAreas()` is smaller.

**What to keep in mind**
- **No overlap in the picture doesn't mean there is none.** A cut shows one only where the plane passes through it.
- **A mesh must be closed to be filled.** One missing triangle leaves the solid unfilled. The warning comes only when nothing
  else of the object is filled, or when its spaces are marked.
- **A room inside thick walls can be filled** as if it were solid, until you mark it as empty: "Rooms that stay open", below.
- **Parts that only touch** aren't reported. An overlap must be wider than the error of 32-bit positions.
- **Along an overlap's corners** a pixel can show a quarter of what is behind it: 3 pixels in about 158,000 in the tests.

**The warnings** name up to 3 objects each and count the rest:
- "'Lid' isn't a closed solid, so its cut face isn't filled. Set backFaces to "marked" to see its inside."
- "The cut leaves nothing out: the plane doesn't reach the scene." or "The cut leaves nothing to draw: the whole scene is on
  the side that cut.normal points to." Both say how far to move the plane.
- "The cut's outline of 'Lid' crosses itself, so its cut face isn't filled. Move the cut a little."
- "The cut faces of 'Lid' and 'Pin' couldn't be compared with those they meet, so overlaps may be missing and their colors
  mixed. Move the cut a little."

## The scene's lights
- **Each kind has its own member, in its own unit:**

  | Kind | Member | Unit | Default |
  |---|---|---|---|
  | sun | `illuminance` | lux | 100,000 (direct sunlight) |
  | point, spot | `luminousIntensity` | candela | 1,000 (a 100 W bulb is about 140) |
  | area | `luminousIntensity`, or `luminance` with `brightnessIn` nits | candela, or nits | 1,000 cd |
  | environment | `luminance` | nits (cd/m²) | 5,000 (a clear sky) |

  Changing a light's `kind` keeps all three, so a sun turned into a point light and back keeps its lux.
- **At most 16** point, area and spot lights together are drawn; a warning names each light left out.
- **`intensity` still works** for reading and writing: `lights["Sun"].intensity` is the member for the light's kind.
  Undo puts back all three members. The catalog and the property window don't show it; use the members.
- **Files saved before** (light payload version 1) had one `intensity`; it is read into the member for the light's
  kind, and the picture is the same. Version 2 files, from before lights had sizes, draw the same picture too.
  Saved again, a file is version 3, which an older forgedcc keeps as a placeholder and doesn't draw.

## Area lights and spots
- **An area light** (`kind` area) is a panel: `shape` rectangle, of `width` by `height`, or disc, with `width` as its
  diameter. It shines from one side, along its object's −z, as a sun and a spot do. A new one is 1 m square and shines
  down.
- **Candela or nits:** `brightnessIn` says which member counts.
  - In candela (the default), `luminousIntensity` is the light straight ahead of the panel, seen from far away. A larger
    panel gives the same light, softer.
  - In nits, `luminance` is how bright the panel's surface is. A larger panel gives more light.
  - Changing `brightnessIn` converts by the panel's area, so the picture stays the same. Undo puts back the exact values.
- **`radius`** makes a point light a sphere. Its candela stay, so only the highlights and the light nearby change.
- **A spot** shines in a cone: `spotAngle` is the whole angle from edge to edge (0.8 radians, 46°), and `spotBlend` the
  share of it, from the edge inwards, where the light fades (0.15; 0 is a sharp edge). `radius` works for it too.
- **Lengths are in metres** for a script, whatever unit the scene shows.
- **The object's scale changes neither size nor direction,** except that mirroring it along z turns the light round.
- **What the picture shows:** the light on surfaces and the light's reflection in them. The panel or sphere itself isn't
  drawn: put an object with an emissive material there to see one, and leave it out of the shadows.
- **Highlights are approximate.** Diffuse light is within 0.3% of the exact value seen from above and within 7% at
  grazing angles. A highlight keeps its shape best on smooth surfaces. On rough ones, single points at grazing angles are
  off by up to about a third of a full highlight.
- **No size:** a panel without a width or height is left out with the warning "An area light needs a width above 0. Use
  a point light for a light without a size."
- **`angle`** is a sun's whole width in the sky, in radians, from 0 to 0.17 (10°). The real sun's is about 0.0093. It
  softens the sun's shadow in accumulated frames ("Soft shadows"); the sun's light and highlights stay those of a point.

## Shadows
- **Which lights cast:** the scene's sun and each of its point, area and spot lights (up to 16), while the light's `castShadows` is
  on, which is the default. The settings' sun casts while `sunShadowed` is on; the settings have no point lights.
- **Older scenes with point lights look different** from stage 4b of the renderer's pipeline on: their point lights
  cast shadows now. A saved light keeps its `castShadows`, so one switched off stays off.
- **Leaving an object out:** `render.object.setCastShadows(object, castShadows)` (undoable) leaves an object out of
  every light's shadows, the sun's too, or lets it cast again. It still receives shadows. It is kept with the object
  as the attachment `render.ObjectShadows`, copied with it and saved.
- **A point light's cube** is fitted to the objects that cast: when the light stands well outside them, its faces'
  texels are spent on them, so a small part far away still gets sharp shadows. A light among them (a room's lamp)
  gets a plain cube. A spot's cube follows its cone when that is narrower. `pointShadowSize` sets its faces' size. At 2048 a light's cube takes 16 times the memory of one
  at 512: 100 MB against 6 MB.
- **Where a light with a size can leak:** a surface that faces away from the light's centre but still sees part of the
  light gets that part without a shadow in a single frame, even when something blocks it. The shadows come from the
  centre, so they can't say which part is blocked. Accumulating samples mends it: on a blocked surface of that kind, where
  one frame shows all of the panel's light, 4 samples left 22% of it on average and 16 left none (`soft_leak`).
- **The warning** "The shadows of 'Lamp' are too coarse for small parts. Raise pointShadowSize to 2048, or move the
  light closer." comes when a texel is over a fiftieth of the smallest object in view, for at most 3 lights. The limit
  is provisional.

## Accumulated frames
- **What it does:** `settings.accumulate = 64` draws 64 samples in one call and returns their average. Each sample
  moves the picture by less than a pixel and turns AO's directions; the average is taken of the light before the tone
  map, and of the lines' factor. Edges, outlines, cavity and AO come out smooth. `result.samples` says how many were
  drawn.
- **It replaces `samples`:** above 1, the main pass takes one sample a pixel. At 64 samples, the pixels along an edge
  are within about 0.015 of their true coverage on average and 0.05 at worst; a single sample is off by 0.2 on average.
- **Data are sample 0's:** ids, depth, normals, faces, the back faces marked and AO's output are the same bytes for any
  `accumulate`, and `positionAt` and `faceAt` agree with a single frame.
- **Shadows of lights with a size are soft,** and so is that of a sun with an angle: see "Soft shadows". Every other
  light's shadow map is drawn once, in sample 0, and every sample uses it.
- **The same bytes:** the samples follow fixed sequences, with no clock, so a document and its settings give the same
  picture in another process on the same adapter.
- **How long:** a sample costs about half a single frame, since it has no multisampling. Measured at 512² with 100
  boxes, 64 samples take 0.6 s on WARP (0.87 s with a shadowed point light) and 7.5 ms on an RTX 5050. At 4096² with
  1,000 boxes and AO, 64 samples take 16.6 s on WARP and 1.3 s on the RTX 5050.
- **The warning** "Accumulating 64 samples at 4096x4096 takes about 16.6 s, 260 ms a sample. Lower accumulate, or the
  picture's size, to make it quicker." comes when the samples take over 10 s. The limit is provisional. The first call of
  a kind can take longer than it says: the graphics driver compiles shaders at their first draw, which isn't counted, as
  fewer samples wouldn't shorten it.
  With 2 or 3 samples it never comes, as with a single frame: too few to tell drawing from that compiling.
- **Memory:** the sums take 32 bytes a pixel, 40 with outlines or cavity, and the multisampled targets (48 bytes a
  pixel) are not made. The default frame's targets take 48 bytes a pixel accumulated, against 68 for a single frame.

## Soft shadows
Accumulate samples to get them: `settings.accumulate = 64`. In a single frame every shadow is sharp, cast from the light's
centre.
- **Which lights:** area lights, point lights and spots with a `radius`, and a sun with an `angle`, while they cast shadows.
  Each sample casts the shadow from another point of the light.
- **How many samples:** 16 show where a shadow is soft, with visible steps; 64 are good for most pictures; 256 for wide
  shadows and for sharp reflections of a blocked light. Those reflections converge slowest: with roughness 0.05 and 64
  samples, single pixels at the shadow's edge are off by up to about 0.6 of the light, and the error over a floor is 0.11
  (rms). From roughness 0.2 up it is 0.04 or less.
- **No noise without a shadow:** a lit surface gets the light's formula, as in a single frame. Only blocked light comes from
  the samples.
- **A sun's shadow** fades over 2 · h · tan(angle / 2), h being the distance from the edge that casts it. At 0.0093 that
  is 9 mm for each metre.
- **Close to a light,** nearer than √(area / samples), a blocked surface can be slightly too light. More samples shrink
  that.
- **A spot with a radius** keeps its cone, which is the centre's, as sharp as `spotBlend` makes it.
- **Cost for each light and sample,** at 512² with 100 boxes, on top of a sample without lights (10 ms on WARP): about 9 ms
  for a rectangle, 12 for a disc and 13 for a sphere, or about 0.1 ms each on an RTX 5050. So 64 samples take:

  | | No light | 1 rectangle | 16 rectangles | 16 discs | 16 spheres |
  |---|---|---|---|---|---|
  | WARP | 0.65 s | 1.4 s | 9.9 s | 13.1 s | 14.1 s |
  | RTX 5050 | 8.6 ms | 17 ms | 115 ms | 112 ms | 114 ms |

  These are from a day when this machine's WARP was fast; on a slow day it takes about 2.3 times as long.
- **Memory:** 168 bytes a pixel with a soft light that has a size, against 48 for other accumulated frames: 2.6 GB at
  4096². A sun's angle adds nothing.
- **The warning** "16 lights with a size and 64 samples: every sample works each of them out, which can be slow. Lower
  accumulate, or give fewer lights a size, to make it quicker." comes when lights times samples is over 256.

## Shadows from the environment
`settings.environmentShadows = true`, with `accumulate` above 1: objects darken each other's diffuse light from the
environment, at any distance.
- **How:** each sample picks one direction into the environment, a bright part more often than a dark one, and draws a
  shadow map along it. The diffuse light is the environment's, less what the samples found blocked.
- **AO and this:** AO guesses from what is near a point how much of the sky it sees. These shadows measure it, so AO no
  longer darkens the diffuse light. It still darkens the environment's highlights, which have no shadows of their own.
- **How many samples:** 64 show the shadows with faint steps in them, and 256 are smooth. The error next to a block on a
  floor under an even sky, as a share of the open floor's light:

  | Samples | A typical point (rms) | The worst point |
  |---|---|---|
  | 16 | 0.04 | 0.23 |
  | 64 | 0.018 | 0.10 |
  | 256 | 0.006 | 0.03 |

- **No noise without a shadow:** a surface that nothing stands over is as it was without the setting.
- **A sun in the environment's picture** casts a shadow, as sharp as the sun is small there. Pictures wider than 1,024
  columns are halved for this until they fit, so a smaller sun counts as 0.35° to 0.7° wide. The diffuse light itself comes
  from nine harmonics, as without the setting. So where all of a small sun is blocked, a few percent of its light can be
  left, or be missing from other lights there.
- **A thin sheet,** one without thickness, lets light through to a shading normal that leans away from it, as it does the
  sun's.
- **Objects left out of shadows** (`render.object.setCastShadows`) are left out of these too.
- **In a single frame** it does nothing. The warning "environmentShadows does nothing in a single frame. Set accumulate to
  64 or more to see shadows from the environment." comes when the script set it, not when the preset "studio" did.
- **With bounced light** it is ignored, and there is no such warning: [that light](rendering/bounced-light.md) has the sky's shadows in it, also in a single frame.
- **Cost:** for each sample, at 512², about 3 ms with 100 boxes and 10 ms with 1,000 on WARP, and 0.04 and 0.5 ms on an
  RTX 5050. So the whole frame takes, without and with the setting:

  | Boxes | Samples | WARP | RTX 5050 |
  |---|---|---|---|
  | 100 | 64 | 0.60 s, 0.79 s | 7 ms, 10 ms |
  | 100 | 256 | 2.4 s, 3.0 s | 26 ms, 37 ms |
  | 1,000 | 64 | 1.3 s, 1.9 s | 28 ms, 61 ms |
  | 1,000 | 256 | 4.9 s, 7.5 s | 100 ms, 234 ms |

## Sheets
`forgedcc::renderSheet(host, settings, views)` draws several named views into one picture: `views` is a list such as
`"front, top, right, iso"`. From TypeScript it is `fd.renderSheet(host, s, views)`.
- Each view is a tile of `width` × `height`. Up to 3 views make one row; more make a grid of ⌈√n⌉ columns, filled by
  rows. A place that is left over has the color of the background, and no ids or depth.
- The result's pixels and files cover the whole sheet. `idAt`, `depthAt`, `positionAt` and the others take sheet
  pixels; `positionAt` uses the camera of the tile the pixel is in, and `tileAt(x, y)` names that view.
- A sheet has several cameras, so the result's camera fields stay at their defaults, and `useCameraOf` refuses it:
  "This result is a sheet of 4 views. Render one view to use its camera."
- Each tile is a render of its own. Its counts and times are summed in the result. With bounced light, each tile gathers its
  own light.

## Back faces
With `backFaces` "marked", a back face that is nearer than every front face is drawn pure magenta (#ff00ff). On a
closed solid with its faces turned out, that happens only where faces are missing or turned over, so magenta points
at a mesh that is open or has faces facing in.
- The marks come from a pass of their own: the picture's colors, ids, depth and normals elsewhere stay as they are.
- A mark is drawn only where it covers a whole square of 2 × 2 pixels. Where faces meet at T-junctions, the GPU can
  leave cracks of single pixels between front faces, through which a back face shows. The 2 × 2 rule keeps those
  out. A mark is one sample a pixel, so its edges are jagged.
- `backFacePixels` counts the magenta pixels.
- The pass costs time only when asked for: about 14% of a 512² frame of 100 boxes on WARP (2.7 ms).

## Ambient occlusion
With `ao.on`, the environment's light is darkened where the surroundings hide the sky: in corners, in creases, under
and beside objects. Light from the sun, from point lights and from emission is never darkened.
- **`ao.radius`** is how far a point looks for what hides it, in scene units. 0, the default, takes 5% of the diagonal
  of the drawn objects' bounds; `result.aoRadius` says what that came to. Moving an object can change that radius, so
  set it when two renders will be compared.
- **`ao.strength`** goes from 0 (no darkening) to 1. Other values are refused.
- **Both are checked with AO off too.** A radius that is negative or not a number, or a strength outside 0 to 1, is
  refused whether or not `ao.on` is set. Valid values with AO off change nothing in the picture.
- **The warning** "Ambient occlusion is on, but the environment light is too weak to show it. Raise the environment's
  brightness." comes when the environment's mean light is under a tenth of the brightest direct light's. The
  default settings' environment (0.05) is that weak against their sun (3): raise `environmentIntensity` or
  `environmentColor`. It doesn't come with bounced light, where AO darkens only the environment's reflections.
- **How it works.** GTAO (ground-truth ambient occlusion) on the screen, at half size, from the depth and normals,
  then a blur that keeps edges; the picture reads it bilaterally. It sees only what is on the screen: an occluder
  hidden behind another object or outside the picture doesn't count, and the picture's outermost pixels are less
  exact. Objects thinner than about 3 pixels occlude less than they should.
- **Cost.** The first picture with AO on makes one more version of each material's program, and later switches make
  none. It also runs the prepass. On WARP it adds about a fifth to a frame of 100 boxes: 9.6 ms at 512², 34 ms at 1024² (2026-12-18).

## Scattering
With `scatter.on`, materials whose `subsurface` is above 0 spread their diffuse light under the surface, as skin, wax,
marble and milk do. The light reaches past shadows' edges, the side away from a light is softer, and red travels
farthest in skin.
- **The material:** `subsurface` (0 to 1) is the share of the diffuse light that scatters. `subsurfaceRadius` (per
  color, Blender's default 1, 0.2, 0.1) times `subsurfaceScale` (0.05) is how far each color travels, in scene units.
  The Principled node has the same three inputs. Blender's values give the same look here.
- **What to set for a size:** the light falls off over about `radius × scale / 4π`. For skin in meters, Blender's
  defaults suit. A model in millimeters needs `subsurfaceScale` a thousand times larger.
- **`scatter.colorAfter`** (true by default) multiplies by the base color after the light is spread, so a texture stays
  sharp. False spreads the color with the light: colors bleed across a texture's edges, and its noise shows.
- **Off, or on with nothing that scatters,** the picture is byte for byte what it was, and nothing costs more.
  `result.scatterObjects` says how many objects scattered.
- **The warning** "N objects scatter light over less than half a pixel at this distance, so scattering shows nothing
  there. Raise Subsurface Scale, or move the camera closer." comes when a material's widest distance, at its object's
  centre, is under half a pixel. A network's material isn't checked.
- **What it doesn't do:**
  - Light through thin parts or from behind (an ear lit from behind stays dark).
  - Light from parts of the object that are hidden or off the picture.
  - Light between objects: two touching objects with one material don't share it.
  - Light across a cut: a cut face is filled with its own color.
- **Data outputs** (ids, depth, normals, faces) don't change. The radiance in `hdrPath` includes the scattered light.
- **Accumulated frames** spread each sample's light with 12 taps instead of 24, and average out the noise. A single
  frame shows a little grain where the light changes sharply.
- **How it works.** The objects that scatter are drawn a second time, writing their light and distances. A blur then
  spreads that light along each surface by Burley's profile, 24 taps a pixel, and adds it to the picture. Taps on
  another object, on another part of the same object, or across a step in depth are left out.
- **Cost,** 100 boxes all scattering, unchanged frames (2026-12-22):

  | | Off | On |
  |---|---|---|
  | RTX 5050, 1024² | 18–23 ms | 21–22 ms |
  | WARP, 512² | 46 ms | 154 ms |

  The blur's cost grows with the pixels that scatter. On WARP, which runs the GPU's work on the CPU, it triples a frame
  that is all skin: turn it off there for quick looks.

## Faces
With `faces` on, `result.faceAt(x, y)` names the face under a pixel, as pointer text a script can resolve, for example
`@block(ubertopo, 67bd…).faces["0003bd3d858f6119f55f43be163ccb7d"] : ubertopo.Face`.
- **Only complexes have faces.** An object whose geometry has no faces gives "" everywhere, as does the background.
- **The path is the face's persistent id.** An edit that removes or adds faces leaves the other faces' paths as they
  were (`scene_faces`).
- **The paths are looked up when the result is made**, for every face in the picture: a face's number on the GPU is
  its row, which is good only for that version of the geometry. That takes about 0.6 µs a face (10,000 faces in 6 ms,
  experiment B4), so `faceAt` itself is a table lookup.
- **`faceColorsPath`** writes each face of each object in a color of its own, black for the background: a picture of
  where the faces are.
- Faces turn the ids on, and run the prepass with face numbers in the plain prepass's place. Its depths, normals and
  ids are the same bytes (experiment B3).

## Outlines, cavity and sharpening
- **Outlines** (`outline.on`) draw a dark line where the object or the face changes, or where a surface passes in
  front of another. The nearer of two surfaces takes the line, so lines don't double. They need face numbers, which
  outlines turn on for themselves.
  - `outline.strength`, from 0 to 1: 1 is black.
  - `outline.width`, in pixels at a picture height of 512, scaled with the height: from 0.25 to 8. So 8 is 32 pixels at
    a height of 2048 (`lines_width`). Wide lines cost: at 2048² with both widths at 8, outlines and cavity take about
    7.5 ms on the RTX 5050 and 2.7 s on WARP.
  - `outline.smoothAngle`, in radians from 0 to π/2: between faces that meet at less, the line fades, and is gone at
    half of it. The default (0.35, 20°) leaves the facets of a cylinder of 64 sides without lines, and keeps them at
    its rims and its silhouette (`lines_smooth`).
  - A step between two parallel faces is found however small: a step of 0.1 mm on a part of 200 mm is outlined all
    along (`lines_outline`), because the two faces are different faces and don't meet.
- **Cavity** (`cavity.on`) lightens convex edges and darkens concave ones, from how the normal changes across
  `cavity.width` pixels. `cavity.ridge` and `cavity.valley`, from 0 to 1, say how much. Across a jump in depth it does
  nothing, and flat areas are unchanged.
- **Sharpening** (`sharpen.on`) pushes each pixel of the picture away from the mean of its 4 neighbours by
  `sharpen.strength` (0 to 1), and keeps it within the range of those 5 pixels: no halos, and a flat picture is
  unchanged.
- **All values are checked with the effects off too**, as AO's are. An out-of-range value is refused with its name and
  range, as "outline.width is 20: give pixels at a picture height of 512, from 0.25 to 8".
- **What they change.** Outlines and cavity multiply the tone-mapped picture; ids, depth and normals stay as they are.
  The background is never touched. Sharpening changes only the picture file and `colorAt`.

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

## Image textures
A material's shading network can draw an image file with the Image Texture node. `tests/node/image.test.ts` builds a brick
house this way.

```ts
const image = cdcc.invoke(ctx, "render.image.open(path='bricks.png' name='Bricks' colorSpace='srgb')").image
cdcc.set(ctx, `${node}.params.image`, image)   // node: the Image Texture node's path in the network
settings.imageFolder = 'C:/textures'           // where relative paths start
```

- **The file stays beside the document.** A document keeps only the path. A relative path starts at the settings'
  `imageFolder`; without one, it is refused with a warning. Network paths (`\\server\...`) are refused.
- **Color space:** `srgb` for pictures, `linear` for colors already linear, `data` for values that aren't colors (normals,
  roughness). PNG, JPEG, BMP and Radiance `.hdr` files are read. A JPEG's orientation tag is ignored.
- **When it's read:** once a call, only by renders that draw the picture, and again only if the file's size or time
  changed. A sheet's tiles share one reading. `imagesUploaded` in the result counts the images sent to the GPU.
- **Projection:**
  - `BOX`, the default, projects from the six sides of a box, so nothing has to be unwrapped. One image covers 1 unit.
    Each surface takes the side its normal points along most; `blend` (0 to 1) mixes neighbouring sides near the edges.
    At exactly 45°, z wins over x and x over y.
  - `FLAT` reads at Vector's x and y, with (0, 0) the image's lower left corner. Link a UV Map node
    (`render.shader.uvMap`) to Vector, whose `set` names one of the model's UV sets ("UVs" below). With nothing
    linked, it reads the model's active UV set.
- **Vector:** unlinked with `BOX`, the surface's position in its object's own space, so the image moves with the object. Link
  Geometry's Position for world space, so neighbouring objects line up, and link its Normal to Normal too. Otherwise the
  sides would be picked by the object's own normal.
- **Outside the image:** `REPEAT`, `EXTEND` (the edge's pixels go on) or `CLIP` (black and transparent). Clip leaves a
  margin of about a pixel, so a silhouette drawn with several samples a pixel shows no dark line.
- **Interpolation:** `LINEAR`, or `CLOSEST` for sharp pixels. Mipmaps are always used.
- **What goes wrong shows magenta:** a node without an image (with a note), a deleted image block, or a file that can't be
  read (with a warning naming the path). A network may have at most 8 Image Texture nodes with an image; past that it is
  refused, and the material draws its own fields.
- **Not drawn by the network:** cut faces. They have the cut's color, or with `cut.colorFrom` "object" the material's own base
  color.

### UVs
A UV set says where on an image each corner of a face lies. A script makes one by unwrapping the model, and a UV Map node
reads it by name. `tests/node/uv.test.ts` does both.

```ts
const report = cdcc.invoke(ctx, `ubertopo.complex.unwrap(block='${block.text}' layout='UVMap' resolution=1024)`)
const uvMap = cdcc.addGraphNode(ctx, network, 'render.shader.uvMap', -600, 0)
cdcc.set(ctx, `${network}.nodes[#${uvMap}].params.set`, 'UVMap')
cdcc.addGraphLink(ctx, network, uvMap, 'uv', image, 'vector')      // image: the Image Texture node's id
cdcc.set(ctx, `${network}.nodes[#${image}].params.projection`, 'FLAT')
```

- **The active UV set:** a UV Map whose `set` is empty reads each model's active set, as in Blender. So one
  material serves models whose sets have other names.
  - **The first unwrap makes its set active,** when the model has no active set, in the same undo step. The
    command's `madeActive` says whether it did. A name already set stays, even one that names no set.
  - **A script picks another:**
    ```ts
    cdcc.set(ctx, 'scene.objects[0].data.activeAttributes.uvSet', 'Other')     // one undo step
    ```
  - Changing it redraws without compiling anything, and reads only that model again.
  - A model with no active set, or whose active set it doesn't have, shows one color with a warning.
  - A network reads at most 4 sets. The active set counts as one of them even when it is also named.
- **`BOX` or UVs?** Use `BOX` for a material that repeats, such as bricks or wood: it needs no UVs. Use UVs for an image made
  for one model, such as a painted or baked one.
- **The command** cuts the model into charts, lays them flat and packs them. `block` is the object's data
  (`scene.objects[0].data`). It is one undo step. Running it again replaces the set's UVs, and with the default charting its
  seams too.
- **`maxAngle`** is how far a face may turn from its chart's direction, in radians: 1.31 (75°) by default. Flat
  sides that can unfold together without stretching, such as a roof and the walls beside it, then share a chart. A smaller
  angle, such as 0.5, keeps more sides apart, at the cost of more seams. Shapes that can't unfold flat may stretch slightly.
- **`resolution`** is the image's size in pixels. Give the real one, since `padding` is counted in the same pixels.
- **`padding`** is the least gap between charts, 4 by default. Color from one chart can reach another across it, because a
  filtered pixel reads a little past its face's edge.
  - 4 is meant for a model seen at about one image pixel for each picture pixel.
  - A model seen smaller reads smaller mipmaps, which reach further. As a rule, allow 5 for each image pixel that a picture
    pixel covers: 20 for a 1024 image on a model that shows it at 256. This is an estimate, not a measurement.
  - When painting an image, continue each chart's color into the gap around it.
- **What it reports:** `charts`, `faces` (those in a chart), `excluded` (faces in none), `unplaced` (charts that didn't fit) and
  `texelDensity`, the image pixels for each unit of the model's own space.
- **Keep to one page,** the default. With more pages, `REPEAT` draws the same image on all of them, and `PLAIN` or `LIGHTMAP`
  pages lie over each other. The node can't tell pages apart.
- **Time:** the command can't be stopped. A model with many long, thin strips can take minutes.
- **Editing the model keeps its UVs.** Moving a corner stretches the image. Unwrap again to undo the stretch.
- **Faces without UVs** read (0, 0) all over, so they show one color, and a warning says how many there are. So do faces with
  curved edges, whose inner points have no UVs. A set the model doesn't have is named in a warning, with those it has.
- **Limits:** a material can read four UV sets. An empty `set` is refused.
- **The cut view** keeps the image in place on the faces it cuts.

## Objects of a script's type
An object type that a script defines with `defineObjectType` and a `renderGeometry` is drawn like any other object.
`tests/node/script_geometry.test.ts` draws one.
- **Define it in a kit:** `cdcc.defineKit(ctx, {id: 'mykit'}, () => cdcc.defineObjectType(ctx, ...))`. forgedcc refuses
  types registered outside a kit.
- **Its geometry is its own.** Such an object has no data block, so the renderer asks the object. No other object shares
  its mesh.
- **`version` says when to read again.** Return a whole number from 1 to 2^53, and change it whenever the triangles
  change. While it stays the same, `fill` isn't called. A rebuild calls `version` twice and `fill` once. A version that
  isn't a whole number, NaN included, isn't read, and a warning names the object every frame.
- **Materials, shadows and turning** work as for any object: `render.material.assign`, `render.object.setCastShadows` and
  `render.lookAt`, which turns it through the type's `writeChannels`. It can't be the scene's camera, as a camera's
  settings live in its data block.
- **Several materials:** with `materialNames`, a type names its triangles, such as `brick` and `glass`, and each part is drawn with the material that its
  name means: one assigned with that `name`, or the document's material called so. [Several materials in one object](materials.md) is the guide.
- **UVs:** write the set `uv`. With no active set, an empty UV Map reads `uv`.
- **`faceAt` gives `""`** on its pixels, since face paths come only from UberTopo's models.
- **A throw in `fill`** leaves that object out, with a warning naming it and the message, and the rest of the frame is drawn.
  `fill` isn't called again until `version` changes.
- **A throw in `version`** leaves the object out too, with "Object 'name' wasn't drawn: its renderGeometry.version
  failed: ...". It is asked again next frame. `hide` and `frameOn` still accept its name.
- **Only read inside these slots.**
  - coredcc's `hostGate` refuses forgedcc's functions there, renders and edits alike, with a status such as
    "forgedcc::render: not from inside a script's coredcc::ObjectModel.geometryFill". coredcc refuses its own calls
    there as Busy, commands included.
  - Two checks of forgedcc's stand behind the gate, for slots it doesn't see. A render started while another runs
    returns "A render can't start while a script gives an object's geometry for another render." A frame during which
    the document changed fails with "The script of object 'name' changed the document while giving its geometry.
    renderGeometry must only read."

## Comparing two renders
`forgedcc::compareRenders(before, after)` (`fd.compareRenders` from TypeScript) says what an edit changed. It returns
a `forgedcc::RenderDifference`, worked out on the CPU from what the two results hold.

| Field or method | Meaning |
|---|---|
| `status` | Whether it could compare; its message says what to fix |
| `same` | No pixel's object, face, depth or normal changed. Pixels that only changed color don't count |
| `changedPixels` | How many pixels changed that way |
| `left`, `top`, `right`, `bottom` | Their bounds, in pixels from the top left, inclusive; all −1 when none changed |
| `shadedPixels` | Pixels where only the color changed |
| `objects()` | The objects at the changed pixels, in either render, as pointer text, sorted |
| `faces()` | The faces there, as `faceAt` names them, sorted; empty without `faces` |
| `writePicture(path)` | A PNG of the later picture in grey, with changed pixels in orange and color-only changes in blue |

- **One document, before and after an edit.** Objects are compared by name (their pointer text), and so are faces,
  not by number. A block's name is its id, which another document doesn't share. Two documents built the same way
  therefore differ at every pixel.
- **The same camera.** Render the second with `settings.useCameraOf(first)`. Otherwise an edit that moves the scene's
  bounds would reframe it. Two cameras that differ in any bit are refused: "The two renders have different cameras.
  Set the second with useCameraOf(first)." Different sizes and sheets are refused too.
- **What both results need:** `ids`, `depth` and `normals`. A missing one is named, as "The first render has no
  depth. Set `depth = true`." Faces and the picture are compared when both results have them. If only one has them,
  that is an error too.
- **A pixel changed** when:
  - its object or face is another one;
  - its normal moved by more than 0.001 in some component;
  - or its point moved along the surface's normal by more than 1/32 of the pixel's footprint (its width in the world
    at that depth).
- **What stays the same.**
  - A face triangulated another way moves the depth by up to 1/76 of a footprint along the view, but under 1/346
    along the normal. So it is the same.
  - A pixel that only shows the neighbouring face across an edge that moved by a hair isn't a change either. "By a
    hair" means the depth agrees to 1/32 of a footprint and each surface is next to the pixel in the other render.
    Another triangulation flips such pixels.
- **What it can't see.**
  - A surface that moves by less than 1/32 of a pixel. At 512 × 384 a pixel of the design's 200 mm part is about
    0.5 mm, so a 0.1 mm step is found.
  - Where a surface is seen almost edge-on, the angle is counted as at least 1/64, so its depth must move by about 2
    footprints there.
  - Where two faces meet at a shallow angle, the edge between them can move by up to a pixel unseen, as long as their
    depths there stay within 1/32 of a footprint.
- **Shaded pixels** can be anywhere: moving an object refits the sun's shadow map, and a material edit changes color
  only. A material edit is `same`, with `shadedPixels` above 0.
- **Bounced light** changes the color of a large part of the picture when one object moves. Compare with it off: see
  [the numbers](rendering/bounced-light.md#comparing-two-renders).
- **AO's automatic radius** follows the scene's bounds, so set `ao.radius` when comparing with AO on.
