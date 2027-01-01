# Bounced light

With `settings.bouncedLight.on = true`, light goes from surface to surface: a sunlit floor lights the ceiling, and a red
wall makes the wall beside it a little red. The sky lights only what it can reach, so a room without a window stays dark.
This guide says how to ask for it, what it costs, and what it doesn't do. How it works is in
[renderer/bounced-light.md](../renderer/bounced-light.md). Everything else about a render is in
[Rendering from a script](../rendering.md).

## Asking for it
| Setting | Default | Meaning |
|---|---|---|
| `bouncedLight.on` | false | Whether light bounces |
| `bouncedLight.rays` | 32 | Rays from each point where light is gathered, from 4 to 256. More are smoother, and take longer |

- **`usePreset("studio")` turns it on.** For a picture without it, set `bouncedLight.on = false` after the preset. The preset
  "inspect" and the plain default settings leave it off.
- **`rays` is checked with bounced light off too.** Other values are refused, with a message that names the setting.
- **In the headless mode** and the MCP server, `render` takes `bouncedLight`, which is true by default with `studio`, and
  `rays`.

## What changes in a picture
- **The light from the environment** is replaced by the light that really arrives, from the sky and from other surfaces.
- **`environmentShadows` is ignored,** as this light has the sky's shadows already, with any number of samples.
- **Ambient occlusion** darkens only the reflections of the environment.
- **The direct light from the sun, lamps and glowing surfaces** doesn't change. The surfaces that they light now pass that light on to other surfaces.

## What the result says
| Field | Meaning |
|---|---|
| `gatherMs` | How long gathering the light took, in milliseconds. It is a part of `renderMs` |
| `gatherRays` | How many rays that took |

- Both are 0 with bounced light off, for a scene that is too large, and when the last picture's light could be used again.
- A sheet has the sums over its views.

## What it costs
- **Each new picture gathers its light,** on the processor, also with a graphics card. A furnished house takes about 1 second at 512 × 512, and
  2.0 to 2.7 seconds at 1024 × 768. From outside it is much less.
- **Each view of a sheet gathers its own,** each time.
- **An unchanged picture gathers nothing.** The light is kept until the scene, the camera, the size or the exposure changes.
- **The gathering doesn't grow with `accumulate`:** 64 samples use the same light as one.
- **On WARP each sample takes longer,** as WARP reads the light on the processor for each pixel. On a graphics card that hardly shows.
- **The first picture with it in a process** takes up to 2 seconds more, for compiling.

Measured on 2026-12-25 with 186 objects in a house of two rooms, on a Core Ultra 9 386H and an RTX 5050. Times are of the whole
render, in ms, without compiling.

| Picture | RTX 5050 | Of that, gathering | WARP |
|---|---|---|---|
| Inside, 768², without bounced light | 24 | | 387 |
| Inside, 768², new | 853 | 812 | 1,427 |
| Inside, 768², drawn again | 27 | 0 | 583 |
| Inside, 512², new | 477 | 456 | |
| Outside, 512², new | 125 | 112 | |
| Inside, 1024 × 768, new | 1,220 | 1,158 | |
| Outside, 1024 × 768, new | 263 | 229 | |
| Sheet of 4 views from outside, each 512² | 309 to 324 | 147 to 153 | 844 to 1,004 |

One more sample of an accumulated picture, in ms:

| Picture | RTX 5050, without | With | WARP, without | With |
|---|---|---|---|---|
| Inside, 768² | 2.3 | 2.4 | 200 | 406 |
| Inside, 2048² | 8.9 | 15 | 853 | 2,352 |
| Outside, 768² | 2.4 | 2.0 | 221 | 295 |
| Outside, 2048² | 10 | 14 | 611 | 1,203 |

- **So on WARP,** 64 samples of this room at 768² take 27 seconds, against 10 without bounced light. At 2048² they would take about
  two and a half minutes. Use fewer samples there: bounced light doesn't need them. They are for soft shadows and smooth edges.

## Many copies
[Copies in one object](surfaces.md#many-copies-in-one-object) block light, get it and give it, like objects of their own.
- **Copies that stand apart cost nothing extra.** In a dense forest, where the boxes around 4 trees overlap at each place, gathering takes about 1.6 times as long as with an
  object for each tree. Where 16 overlap it takes about 2.5 times, and about 3.3 times when seen from among the trees.
- **Time grows with the picture:** 478 trees seen from within took 4 seconds to gather at 1600 × 900.
- **Large forests work:** a mesh that is copied counts once among the 8 million triangles, however many copies there are.

| Warning | What it means |
|---|---|
| "Bounced light leaves out 3 copies that are scaled to nothing along an axis: ..." | Such copies block no light and give none. An ordinary object that is flat does block light. Give the copies some thickness |
| "The copies have 1080000 glowing triangles, and bounced light aims rays at no more than 1000000. ..." | The light is right on average, but noisier. Let fewer copies glow, or raise `bouncedLight.rays` |
| "The picture has no bounced light because of the cut: ..." | Each copy that the cut goes through gets a mesh of its own, and together they have too many triangles. Move the cut, or hide some objects |
| "The picture has no bounced light: its objects draw 2000000 copies, and the most is 1048576. ..." | More than 1,048,576 copies, counted again for each object that draws them. Hide some objects |

## More rays
More rays make the blotches in dim rooms fainter. For the room above, by day, at 768² on the RTX 5050:

| `rays` | The whole render | How it looks |
|---|---|---|
| 32 | 0.9 s | Soft blotches on the ceiling and the walls |
| 128 | 2.4 s | Clearly fainter |
| 256 | 4.3 s | Nearly smooth |

- More samples don't help, since all of them use the same light.
- A room with a lamp in it is already even with 32.

## Exposure
- **A room that no light reaches renders black.** Give it a lamp, or let light in.
- **A room by day needs a lower exposure than the outside.** With a sky of 12,000 nits, about 10 suits a room with a window, and 14 the outside. No
  single exposure shows both well.
- **A room with a lamp:** about 6 suits a point light of 1,000 candela below the ceiling. An extra dim environment light, which used to
  stand for the light from the walls, is no longer needed.

## Comparing two renders
`forgedcc::compareRenders` tells pixels whose shape changed from those that are only shaded differently.
- **`same` and `changedPixels` don't depend on bounced light.** An unchanged document drawn again gives the same bytes.
- **`shadedPixels` becomes large.** Moving one object changes the light in the whole room a little: partly for real, and partly
  because other rays are followed. A vase moved by 18 cm on a table, at 512²:

  | | Changed in shape | Only shaded, without bounced light | With it |
  |---|---|---|---|
  | By day | 1,191 | 2,415 (0.9%) | 175,082 (67%) |
  | By lamplight | 1,191 | 471 (0.2%) | 110,068 (42%) |

- **Most of those differences can't be seen.** By day 12% of the picture differs by more than 2 levels of 255, and 1.4% by more than 8. By lamplight it is 0.6%
  and at most 0.1%.
- **The marked picture is then mostly blue,** so it no longer shows where a shadow or a color changed. Orange is still right.
- **So compare with the preset "inspect",** or with `bouncedLight.on = false` in both renders.

## What it doesn't do
- **Blotches:** soft patches and streaks on walls and ceilings of dim rooms that are lit only through a window. See "More rays".
- **Thin things:** the renderer gathers light only at every fourth pixel. On things thinner than 4 pixels, such as the slats of a blind, it is
  smeared, and their edges can have broken light and dark lines.
- **Mirrors:** bounced light gives no reflections of the room, so a mirror or polished metal shows one even color.
- **Darker strips** can appear where a wall meets the floor.
- **Large scenes:** with more than 8 million triangles the picture is drawn without bounced light. The warning says: "The picture has no bounced light: its objects
  have 9000000 triangles, and the most is 8000000. Hide or isolate objects to draw fewer, or set bouncedLight.on to false."
  - Then `environmentShadows`, if it is on, works as it does without bounced light: with `accumulate` above 1. The preset "studio" turns it on.
- **Objects left out of shadows** (`render.object.setCastShadows`) receive light, but reflect none onto others.
