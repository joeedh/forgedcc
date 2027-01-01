# Materials, images and objects of scripts

Light under the surface, image files on materials, and how objects are drawn whose type a script defines.
It also covers objects that show many copies of a few meshes.
What a render can be asked for in general, its settings and its result are in [Rendering from a script](../rendering.md).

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
  - Light between objects: two touching objects with one material don't share it. Neither do two copies of a mesh in one object.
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

  The blur's cost grows with the pixels that scatter. On WARP, which runs the GPU's work on the CPU, scattering triples the
  time of a frame that is all skin, so turn scattering off on WARP for quick previews.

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
- **The shading network doesn't draw cut faces.** Cut faces have the cut's color, or with `cut.colorFrom` "object" the material's own base
  color.

### The PBR texture maps
The submodule `extern/pbr-materials` has 13 tileable sets of 2048² maps, free to use (CC0). Its `catalog.json` lists each set's
`id`, `title` and `maps`, and each map's `file` (relative to the catalog), size and `color_space`. The images are only in the main
checkout ([building](../building.md)).

- **Folder:** set `imageFolder` to the submodule's folder, and open the catalog's `file` as the path.
- **`albedo`:** `colorSpace='srgb'`, linked to the material's base color.
- **`roughness` and `metallic`:** `colorSpace='data'`, linked to the inputs of the same name. Use these two files rather than `orm`,
  which packs three values into one image: there is no node that splits a color into its channels.
- **`normal`** and **`height`:** `colorSpace='data'`. Link one of them, through a Normal Map or a Bump node. The next section has an example
  of each.
- **Scale:** an image covers 1 unit with `BOX`. The catalog doesn't say how large a set is in reality, so scale Vector until it
  looks right.
- **If a map file is only about 130 bytes,** it contains a Git LFS pointer instead of an image, which means the images weren't downloaded: run `git lfs pull` in the main
  checkout's submodule.

### Relief from normal and height maps
Relief changes the light on a surface, not its shape. There are two nodes for it. Each gives a Normal, which goes to Principled's Normal.

| Node | Reads | Use it for |
|---|---|---|
| Normal Map (`render.shader.normalMap`) | an image of directions | a set that has a normal map. It is the first choice: it costs less than a Bump, and stays right at a distance |
| Bump (`render.shader.bump`) | heights: an image, a noise, or math on them | a height map without a normal map, a noise, or relief that you want to set in scene units |

A set's `normal` and `height` show the same relief, so link one of them. With both, it is about twice as steep.

**What both examples start with.** It makes a material from a set's colors and roughness. Scripts are given `ctx` and `cdcc`.

```ts
const sets = 'C:/dev/forgedcc/extern/pbr-materials/out'   // a full path needs no imageFolder

function materialOf(name: string, set: string) {
  const {material} = cdcc.invoke(ctx, `render.material.new(name='${name}')`)
  cdcc.invoke(ctx, `render.material.newNetwork(material='${material.text}')`)
  const net = `materials["${name}"].network`
  const ids = Array.from({length: cdcc.get(ctx, `${net}.nodes.length`)}, (_, i) => i)
  const at = ids.find((i) => cdcc.get(ctx, `${net}.nodes[${i}].type`) === 'render.shader.principled')
  const principled = Number(cdcc.get(ctx, `${net}.nodes[${at}].id`))
  const node = (type: string) => cdcc.addGraphNode(ctx, net, `render.shader.${type}`)
  const link = (from: number, output: string, to: number, input: string) => cdcc.addGraphLink(ctx, net, from, output, to, input)
  const setInput = (id: number, input: string, value: number) => cdcc.set(ctx, `${net}.nodes[#${id}].inputs.${input}`, value)
  const image = (map: string, colorSpace: string) => {
    const opened = cdcc.invoke(ctx, `render.image.open(path='${sets}/${set}/${map}.png' name='${name} ${map}' colorSpace='${colorSpace}')`)
    const id = node('imageTexture')
    cdcc.set(ctx, `${net}.nodes[#${id}].params.image`, opened.image)
    return id
  }
  link(image('albedo', 'srgb'), 'color', principled, 'baseColor')
  link(image('roughness', 'data'), 'color', principled, 'roughness')
  return {material, net, principled, node, link, setInput, image}
}
```

**With the normal map:**

```ts
function withNormalMap(name: string, set: string) {
  const m = materialOf(name, set)
  const map = m.node('normalMap')
  m.link(m.image('normal', 'data'), 'color', map, 'color')
  m.link(map, 'normal', m.principled, 'normal')
  return {...m, map}
}
withNormalMap('Brick', 'brick')
```

**With the height map:**

```ts
function withHeights(name: string, set: string, distance: number) {
  const m = materialOf(name, set)
  const bump = m.node('bump')
  m.link(m.image('height', 'data'), 'color', bump, 'height')
  m.setInput(bump, 'distance', distance)
  m.link(bump, 'normal', m.principled, 'normal')
  return {...m, bump}
}
withHeights('Bark', 'heavy_tree_bark', 0.006)
```

**Stacked,** a fine noise on a normal map. Link the first node's Normal to the Bump's Normal, and the Bump's to Principled:

```ts
function withGrain(name: string, set: string) {
  const m = withNormalMap(name, set)
  const noise = m.node('noise'), bump = m.node('bump')
  m.setInput(noise, 'scale', 150)
  m.link(noise, 'factor', bump, 'height')
  m.setInput(bump, 'distance', 0.002)
  m.link(m.map, 'normal', bump, 'normal')
  m.link(bump, 'normal', m.principled, 'normal')   // replaces the map's link
  return {...m, noise, bump}
}
withGrain('Rough pebbles', 'pebbles')
```

Bumps stack on each other in the same way. A Normal Map has no Normal input, so it comes first.

- **Open both kinds of map with `colorSpace='data'`,** although the catalog says `linear`: these are numbers, not colors. Opened as
  `srgb`, the relief is wrong, and a warning says so.
- **Strength:** on a Normal Map it multiplies the slopes, from 0 (flat) to 10. On a Bump it is the share of Distance that counts, from 0 to
  1. To make a Bump steeper, raise Distance.
- **Distance** sets the height difference, in scene units, between black and white in the height input. A negative Distance turns the relief inside out. These give about the relief of
  the set's normal map when an image covers 1 unit:

  | Set | Distance |
  |---|---|
  | `brick` | 0.007 |
  | `heavy_tree_bark` | 0.006 |
  | `pebbles` | 0.008 |
  | `concrete` | 0.0015 |
  | `rust` | 0.0015 |
  | `fish_scales` | 0.0045 |

- **Distance grows with the image.** If an image covers 2 units, double Distance to keep the same slopes. That also goes for an object
  scaled by 2 whose Vector isn't linked: its images grow with it, and Distance doesn't. A Normal Map needs no change.
- **OpenGL and DirectX:** in an OpenGL map green points up in the image, in a DirectX map down. The sets are OpenGL, the node's default. For
  a DirectX map, set the Normal Map's `params.convention` to `DIRECTX`. With the wrong one, dents and bulges are swapped along the
  image's height only.
- **Use 16-bit files for heights.** The sets' are. An 8-bit file has 256 levels, which show as steps close up: at brick's Distance, one level
  from a texel to the next is a slope of 3°. For a normal map 8 bits are enough.
- **A noise finer than an image's texel needs a Bump of its own,** as in the third example. A Bump compares heights at least one texel
  of its finest image apart. A noise added to that image's height, in the same Bump, loses everything smaller.
- **At a distance,** relief smaller than a pixel makes a shiny surface look rougher, and a Normal Map does this by itself. Two things are
  needed: its Color comes straight from an Image Texture, and its Normal goes to Principled directly or through the Normal of Bumps. With
  another node between, such as a Mix Color, distant surfaces shine too sharply. Close up, the roughness is exactly the material's.
- **What isn't done:**
  - Displacement. The outline stays smooth, and the relief hides nothing behind it.
  - Shadows cast by the relief.
  - Lights with a size (panels, spheres) ignore that part of them is below the real surface, so relief there can be too bright.
  - A Bump doesn't make a distant surface rougher. For a shiny floor seen from near to far, use a Normal Map.
  - More than 8 Image Texture nodes with an image in one network.
  - Cut faces, and the normals in data outputs, show no relief.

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
  - A model shows one color, with a warning, if it has no active set (or if its active set names a set that the model doesn't have).
  - A network reads at most 4 sets. The active set counts as one of them even when it is also named.
- **`BOX` or UVs?** Use `BOX` for a material that repeats, such as bricks or wood: it needs no UVs. Use UVs for an image made
  for one model, such as a painted or baked one.
- Running `ubertopo.complex.unwrap` cuts the model into charts, lays the charts flat and packs the charts. The command's `block` argument is the object's data
  (`scene.objects[0].data`). It is one undo step. Running it again replaces the set's UVs, and with the default charting its
  seams too.
- **`maxAngle`** is how far a face may turn from its chart's direction, in radians: 1.31 (75°) by default. Flat
  sides that can unfold together without stretching, such as a roof and the walls beside it, then share a chart. A smaller
  angle, such as 0.5, keeps more sides apart, at the cost of more seams. Shapes that can't unfold flat may stretch slightly.
- Set **`resolution`** to the actual size in pixels of the image that you will use, since `padding` is counted in the same pixels.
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
- **Every point of a face without UVs** reads UV (0, 0), so the face shows a single color. A warning reports how many faces have no UVs. So do faces with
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
  name means: one assigned with that `name`, or the document's material called so. [Several materials in one object](../materials.md) is the guide.
- **UVs:** write the set `uv`. With no active set, an empty UV Map reads `uv`.
- **`faceAt` gives `""`** on its pixels, since face paths come only from UberTopo's complexes and generated objects.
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

## Many copies in one object
A data block can give a list of copies: a few meshes, each at many places, such as the posts of a fence. Its object is drawn with all of
them, and with the block's own mesh if it has one.
- **Only blocks written in C++ can give such lists,** through coredcc's
  [`RenderInstances`](https://github.com/joeedh/coredcc/blob/master/docs/render-instances.md). A script can't make one itself, but a
  [procedural graph](../scripting/procedural-graphs.md#generated-objects) does it by itself: UberTopo lists its wires as copies of
  thin tubes, and detailed bodies that it places 8 times or more, such as the insulators of a power line.
- **All the copies belong to one object,** which has a single id. Moving, hiding, isolating or framing that object affects all its copies together.
- **Comparing two renders** goes by the copies' keys: another copy at a pixel is a change, and another order of the list isn't. The
  bodies of a generated object are the exception: their faces are compared, and not their keys.
- **Materials** go by name, as for the parts of a mesh ([Several materials in one object](../materials.md)). All copies of a mesh have its
  materials, but a copy can have one of its own.
- **`forgedcc.objectMaterials`** and `document.summary` say how many copies an object has, as `instances`, and what its names mean.
- **`result.instanceAt(x, y)`** says which copy is at a pixel, with `faces` on: the copy's key, as 32 hexadecimal digits. It is `""` on the
  background, on ordinary objects and on the block's own mesh.
  - The key is the `instanceKey` that `pick` gives. A result keeps its keys when the list changes later.
  - Copies of two objects that share a list have the same keys. `idAt` tells the objects apart.
- **`faceAt` gives `""`** on copies, except on the bodies of a generated object. Those have the faces that they would have in its mesh, and
  patterns run through them as through the mesh.
- **Copies are drawn like separate objects:** outlines show the joints between touching copies, such as the boards of a fence, and light doesn't
  scatter from one copy into the next.
- **The cut view** cuts each copy as it cuts an object of its own, with a filled face. `instanceAt` gives the copy's key on the cut too.
  [Cutting](views.md#cutting) says more.
- **Bounced light** treats copies like separate objects, but they cost less memory. [Bounced light](bounced-light.md#many-copies) has the limits.
- **A scene can have 1,048,576 copies.** A list that several objects share counts once.
- **On WARP** many copies are slow: 100,000 take over a second. Use a graphics card for a forest.

| Warning | What it means |
|---|---|
| `'Forest' isn't drawn: with it the scene would have 1200000 copies, and the most is 1048576. ...` | Use fewer copies, share a list, or hide objects in the document |
| `The copies of 'Fence' weren't drawn, because their list can't be used: ...` | The block gave a wrong list. If the object has a mesh of its own, that is drawn |
| `3 copies of 'Fence' weren't drawn, because a mesh can't be read: ...` | The block couldn't make that mesh. The other copies are drawn |
| `'Fence' has copies of a mesh without the UV set 'planks', so images placed by it show one color.` | Name another set in the UV Map node |
