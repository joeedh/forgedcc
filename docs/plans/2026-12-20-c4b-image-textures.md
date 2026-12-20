# C4b: image textures

Status: **draft 1** (2026-12-20), not pressure-tested yet. Nothing is built.

- **Read at:** forgedcc `f91c05b`, coredcc `994f78e`, UberTopo `665da5a`.
- **Extends** [C4, shading networks](2026-12-13-c4-shading-networks.md), which left out images and UVs.

## Goal and non-goals
**Goal:** a script opens an image file, uses it in a material's network, and the render shows it: as a color, or as data
such as roughness. It works on a plain box or building without any UV unwrapping.

**Not in C4b:**
- Normal maps, bump, alpha in the surface, and displacement.
- Images packed in the document, image sequences, UDIM tiles, and images made by a render or a bake.
- Making UVs. UberTopo has unwrapping code, but no document command for it.
- Compressed GPU formats and streaming.

## What exists
- **Networks:** a node type can have a pointer param to a block (`NodeTypeDef`, coredcc). The flattened view has its target.
  Which block it is isn't in the structure hash, but whether there is one is (`graph/flat.h`).
- **No UVs in documents.** UberTopo stores UV layouts on a complex (`uv/layout.h`), but nothing in its `dcc/` reads or writes
  them, and forgedcc's `addBox` states none. Textures that need UVs would draw on nothing today.
- **The vertex shader already passes the mesh's own position** (`FragmentIn::local`).
- **Bind groups:** 0 to 2 are used, and WebGPU promises 4. Group 0 has 8 textures, and 16 a stage are promised.
- **Lists:** one per program. A list's bundle binds groups 0 to 2 once.
- **Textures:** `uploadTexture` and `MipGenerator` exist.
- **Readers:** forgedcc reads Radiance `.hdr` files. It has no PNG or JPEG reader.
- **Paths:** coredcc has the `FilePath` subtype. A document doesn't know where it was saved.

## The design

### 1. The image block (kit `render`)
- **`render.Image`**, a block with `name`, and:
  - `path`: a file, UTF-8, subtype `FilePath`. A relative path is taken from the render's `imageFolder`.
  - `colorSpace`: `SRGB`, `LINEAR` (linear Rec. 709) or `DATA` (not a color).
- **The file is the image.** Pixels aren't in the document, as strategy §6 wants. A moved file is a missing image.
- **Command `render.image.open`:** takes `path`, `colorSpace` and an optional `name`, and gives the block. It only makes the
  block. The kit reads no files, so a missing file is reported by the render.
- **`AUTO` isn't offered:** whether a picture is a color or data can't be seen in the file. The default is `SRGB` for 8-bit
  and 16-bit files. A `.hdr` file holds linear values, so `SRGB` on one is drawn as linear, with a note.

### 2. The node
**`render.shader.imageTexture`** (Image Texture):

| | |
|---|---|
| Input | Vector (vec3) |
| Outputs | Color (color), Alpha (float) |
| Param `image` | pointer to a `render.Image` |
| Param `projection` (*code*) | `BOX` (default) or `FLAT` |
| Param `extension` (*code*) | `REPEAT` (default), `EXTEND` (the edge pixels go on), `CLIP` (black, alpha 0) |
| Param `interpolation` (*code*) | `LINEAR` (default) or `CLOSEST` |
| Param `blend` (value) | 0 to 1, how softly `BOX` goes from one side to the next; 0 is a hard edge |

- **`BOX`:** the image is projected along the mesh's x, y and z axes, and each surface takes the side it faces. One image
  covers 1 unit of Vector. Vector Math's Scale changes that.
  - Unlinked, Vector is the mesh's own position. So a box needs one node and no UVs.
  - The side is chosen by the normal in the mesh's own frame: the transpose of the object's matrix times the world normal.
  - On the four walls +z is up in the image. No side is mirrored when seen from outside.
  - An object's scale stretches the image with it.
- **`FLAT`:** x and y of Vector are the place in the image. Unlinked, it is the mesh's active UV set (stage 4). Until then
  an unlinked `FLAT` is reported and the material draws its own values.
- **v goes up,** as in Blender: (0, 0) is the image's lower left corner.
- **Color is straight,** not multiplied by alpha.
- **A `DATA` image in Color** gives its numbers as they are. Linked to a float, coredcc's cast takes the luminance, which is
  the value itself for a grey image.

### 3. Reading files
- **`stb_image.h`** is vendored next to `stb_image_write.h`: PNG, JPEG, TGA and BMP. `.hdr` keeps forgedcc's reader.
- The header is read first. An image above the adapter's largest texture, or above 256 MiB on the GPU with mips, is refused
  before any pixel is decoded.
- **Kept by the process,** by full path and color space, with the file's size and time. Each render asks the file system for
  those two, and reads the file again when one changed.
- A file that can't be read leaves the last good picture out: the material draws magenta where the image would be, and the
  render's `warnings` name the image, the path and the reason.

### 4. On the GPU
- **Formats:** 8-bit `SRGB` is `rgba8unorm-srgb`; 8-bit `LINEAR` and `DATA` are `rgba8unorm`; 16-bit and `.hdr` files are
  `rgba16float`, with 16-bit `SRGB` decoded on the CPU. So filtering and mips work on linear values.
- **Mips:** always the full chain, by `MipGenerator`. Filtering between levels, no anisotropy, so both adapters agree.
- **Group 3:** 4 samplers (repeat or clamp, linear or closest) and 8 textures. With group 0's, that is 16 textures.
  - The main layout gets the group for every program. A list without images binds a stand-in group.
  - A network may use at most 8 different images. With more, the material draws its own values, with a warning.
- **Lists** are keyed by the program and its images, so two materials with the same network text and other images share a
  program and not a list. Swapping an image compiles nothing.
- **A texture no render used for 8 renders** is destroyed, as programs are.

### 5. The compiler and the extractor
- `CompiledNetwork` gets `images`: the blocks the text reads, in binding order. Two nodes with one image share a binding.
- The text says `imageBox(imageTexture2, imageSampler0, ...)`; which image it is isn't in the text.
- **Derivatives are taken once, at the top of `litAt`,** and the sampling is `SampleGrad`. So no sampling needs uniform
  control flow, and box mapping has no seams from derivatives at a side's edge.
- `RenderShader` gets the images. The extractor looks at each image block every frame, since a changed path or color space
  doesn't change the network.
- `nodes.slang` gets the projections. `node_reference.cc` gets the same in C++.

### 6. UVs (stage 4)
- **`render.shader.uvMap`** (UV Map): param `set` (a name, *code*; "" is the active one), output UV (vec3, z is 0).
- `RenderMesh` gets `uvs`, empty or two floats a vertex, for each set a network asks for. A vertex without a UV gets 0, 0 and
  the render says how many there were.
- The vertex buffer is made in the first frame that needs it, as `faces` is. Programs that read UVs have a vertex shader of
  their own, so the others stay as they are.
- A complex's UVs are on its coedges. `T(f)` knows each corner's coedge. A curved edge's inner points need the UV between
  its ends.
- The cut view must carry UVs to the vertices it makes.

## Stages
| Stage | What | Waits for |
|---|---|---|
| 1 | The block, the command, the node type (no drawing); reading files, without a GPU | nothing |
| 2 | Textures, group 3, lists by images; `BOX` and `FLAT` with a linked Vector; warnings | 1 |
| 3 | The guide, a script test, a picture of a brick building, times | 2 |
| 4 | UVs | a way to make UVs in a document: UberTopo's, or a glTF import |

Stages 1 to 3 are useful alone. Stage 4 is planned here so that the node doesn't change its meaning later.

## Tests
- **Kit:** open, undo, save and load; a network with an image keeps the image alive; the kit's source scan still passes.
- **Reading:** each file type and bit depth against known pixels; grey and palette PNGs; a cut-off file, a file that says it is
  65535², an empty file, a path that isn't ASCII.
- **Shading, on WARP and hardware, against `node_reference.cc`:** each projection, extension and interpolation; all six
  sides with an image whose corners differ; a turned, scaled and mirrored object; blend 0, 0.5 and 1.
- **Color:** a sRGB image of one value gives the radiance of the same linear `baseColor`; a `DATA` image isn't converted.
- **Mips:** a fine checker seen from far away is its linear mean.
- **Keeping:** swapping images compiles nothing; an unchanged frame uploads nothing and encodes nothing; a changed file is read
  again; a missing one is magenta with a warning.
- **Unchanged:** the 62 dump files are byte for byte the same. Frame times with no image in the scene stay the same.

## Claims this plan depends on
1. A pointer param on a node type of kind `render.shader` keeps its block alive, saves and loads, and can be set by a script.
2. A change of which image a param names is seen by `updateNetwork`, without a compile.
3. A change inside an image block doesn't reach the network, so the extractor must look itself.
4. Group 3 is free in the main pass, and 16 textures a stage are enough on every adapter, with none missing from the count.
5. A bind group that some programs don't read costs nothing that can be measured, and changes no pixel.
6. `SampleGrad` compiles through Slang to WGSL that Dawn accepts in generated programs.
7. The normal in the mesh's own frame can be had in the fragment shader from `ObjectData`.
8. `FragmentIn::local` is the mesh's own position in every case, cut meshes too.
9. `MipGenerator` works for `rgba8unorm-srgb` and for sizes that aren't powers of two.
10. `stb_image.h` builds without exceptions, and is safe enough on damaged files after the size check.

## Questions for the owner
1. **Images stay files beside the document.** Recommended. Packing them needs the project file around the library, which
   doesn't exist yet.
2. **Box mapping is the node's default,** where Blender's is flat with UVs. Recommended, because nothing here has UVs.
3. **The image block has a color space field with three values** (forge-planner's suggestion in `docs/color.md`).
   Recommended.
4. **`imageFolder` is a setting of the render,** since a document doesn't know its own folder. Without it, relative paths are
   refused with a warning.
