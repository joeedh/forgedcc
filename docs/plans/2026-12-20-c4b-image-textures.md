# C4b: image textures

Status: **approved by the owner** (2026-12-20, draft 2, with all four recommendations below). Draft 1 was pressure-tested by
reading; "Pressure test" says what broke. **Stage 1 is built** ("Results").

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
- **Textures:** `uploadTexture` and `MipGenerator` exist. `MipGenerator` gives correct results only for sizes that are powers of two. For
  other sizes, each level drops the last row and column of the level above. Its only use so far is the environment's cube, whose size is a power of two.
- **Readers:** forgedcc reads Radiance `.hdr` files. It has no PNG or JPEG reader.
- **Paths:** coredcc has the `FilePath` subtype. A document doesn't know where it was saved.

## The design

### 1. The image block (kit `render`)
- **`render.Image`**, a block with `name`, and:
  - `path`: a file, UTF-8, subtype `FilePath`. A relative path is taken from the render's `imageFolder`.
  - `colorSpace`: `SRGB`, `LINEAR` (linear Rec. 709) or `DATA` (not a color).
- **The document doesn't store pixels,** as strategy §6 wants. They stay in the file, so if the file is moved, the image is missing.
- **Command `render.image.open`:** takes `path`, an optional `colorSpace` and an optional `name`, and gives the block.
  - The block is kept (`FakeUser`) until it is deleted, as a new material is. Otherwise one not linked yet could be purged.
  - Without `colorSpace` it is `SRGB`, or `LINEAR` for a path that ends in `.hdr`. The kit reads no files, so it goes by the
    name. It can't tell data from color, and its description says to set `DATA` for roughness and the like.
  - A missing file is reported by the render, not by the command.
- **The document's `images`** lists them, as `materials` does.

### 2. The node
**`render.shader.imageTexture`** (Image Texture):

| | |
|---|---|
| Inputs | Vector (vec3), Normal (vec3) |
| Outputs | Color (color), Alpha (float) |
| Param `image` | pointer to a `render.Image` |
| Param `projection` (*code*) | `BOX` (default) or `FLAT` |
| Param `extension` (*code*) | `REPEAT` (default), `EXTEND` (the edge pixels go on), `CLIP` (black, alpha 0) |
| Param `interpolation` (*code*) | `LINEAR` (default), or `CLOSEST` (the nearest texel of the nearest mip level) |
| Param `blend` (value) | 0 to 1, how softly `BOX` goes from one side to the next; 0 is a hard edge |

- **`BOX`** projects the image along the x, y and z axes, and each surface takes the side it faces. One image covers 1 unit of
  Vector. Vector Math's Scale changes that.
  - Unlinked, Vector and Normal are the mesh's own position and normal. So a box needs one node and no UVs.
  - The mesh's own normal is the transpose of the object's matrix times the world normal.
  - **To line an image up across objects,** link Geometry's Position to Vector and its Normal to Normal. Position alone takes
    the sides from the mesh and the places from the world, which streaks on a turned object. The compiler gives a note when
    Vector comes from Position and Normal has no link.
- **Where each side reads,** with (x, y, z) the Vector:

  | Side | u | v |
  |---|---|---|
  | −y | x | z |
  | +y | 1 − x | z |
  | +x | y | z |
  | −x | 1 − y | z |
  | +z | x | y |
  | −z | 1 − x | y |

  - So +z is up on the four walls, no side is mirrored from outside, and a cube from 0 to 1 shows the whole image on every
    side, also with `CLIP`.
  - An object with a negative scale shows the image mirrored, as it shows its shape.
  - An object's scale stretches the image.
- **Equal sides:** a 45° face would change side from pixel to pixel. z wins over x, and x over y, unless the other is larger
  by more than 1/1000.
- **`FLAT`:** the node takes u and v from the x and y of Vector. If Vector is unlinked, it uses the mesh's active UV set (stage 4). Until then the compiler
  reports an unlinked `FLAT`, and the material draws its own values.
- **v goes up,** as in Blender: (0, 0) is the image's lower left corner.
- **The node outputs straight color,** which isn't multiplied by alpha. Filtering and mips work on color times alpha and divide after, so colors
  hidden under transparent pixels don't show at edges. Not for a `DATA` image, whose alpha is just a fourth number: there,
  multiplying would lose the other three (stage 1).
- **`CLIP`** has a margin of a thousandth, because at 4 samples a pixel's centre can lie just outside its face.
- **A `DATA` image in Color** gives its numbers as they are. Linked to a float, coredcc's cast takes the luminance, which is
  the value itself for a grey image.
- **If the node has no image to show** (none is set, it was deleted, or its file can't be read), the node gives magenta
  with alpha 1 everywhere, and a warning says which of the three happened.

### 3. Reading files
- **`stb_image.h`** is vendored next to `stb_image_write.h`, with its version recorded: PNG, JPEG and BMP. `.hdr` keeps
  forgedcc's reader. TGA is left out, since it can't be recognized by its contents.
- **The file is read once into memory,** at most 256 MiB, and both the header and the pixels come from those bytes. So it
  can't change between the check and the decoding.
- **The header is checked first:** each side at most the adapter's largest texture, and at most 400 MiB on the GPU with
  mips (an 8-bit image of 8192² takes 341). `readHdr` gets a header-only half, as it makes room for the whole image from
  the header today.
- **The decoder's memory is capped** through `STBI_MALLOC`, since a small PNG can unpack to gigabytes.
- **`.hdr` values are limited to 65,504,** the largest half float. Above it they would be infinite.
- **Kept by the process,** by full path and color space, with the file's size and time. A call to `forgedcc::render` or
  `renderSheet` looks at each file once, so a sheet's tiles agree. A changed file is read again.
- **Paths:** made absolute and normalized first, so two spellings share one entry. Network paths (`\\server\…`) are refused:
  opening a document shouldn't contact a server it names. A JPEG's orientation tag is ignored, and the guide says so.
- **Only renders that draw the picture read images;** ids and depth alone don't.

### 4. On the GPU
- **Formats:** 8-bit `SRGB` is `rgba8unorm-srgb`; 8-bit `LINEAR` and `DATA` are `rgba8unorm`; 16-bit and `.hdr` files are
  `rgba16float`, with 16-bit `SRGB` decoded on the CPU. So filtering and mips work on linear values.
  - 16-bit `DATA` keeps about 11 bits.
  - An 8-bit color image with transparency is `rgba16float` too, because 8 bits are too few once the color is multiplied by a
    small alpha. It takes twice the memory (stage 1).
- **Mips:** always the full chain. `MipGenerator` learns odd sizes first: up to 3 texels an axis, weighted by their area. Its
  result for powers of two stays the same.
- **No anisotropy,** so both adapters agree better. Surfaces seen at a flat angle are blurred.
- **Group 3:** 4 samplers (repeat or clamp, linear or closest), and 8 textures. With group 0's 8 and the 2 that the pipeline
  plan keeps free, that needs 18 a stage. Both adapters here give 48. On an adapter with fewer, the group has fewer textures.
- **Everything on the main layout binds group 3:** the lists in all their passes, and the sky, which binds its groups by hand
  (`passes/main.cc`). Where nothing reads images it is a stand-in. The casters have a layout of their own.
- **Lists are keyed by the program and its textures.** `syncLists` matches by program alone today, both to group objects and to
  take over old bundles, and `checkPrograms` reports once a list. Both change, so a failed program is still one warning.
- **Each texture has a generation that is never used again,** and the list's signature holds the generations. The renderer is
  shared by documents and their bundles aren't. Without it, a document could draw an old bundle whose texture another document
  had aged out or reloaded.
- **Keeping:** a texture that 8 calls didn't use is destroyed; a sheet is one call. Together, textures that the current call
  doesn't use may hold 512 MiB, and the oldest go first.

### 5. The compiler and the extractor
- `CompiledNetwork` gets `images`, one for each image node in the view's order. **Each node has its own binding,** also when
  two name one image; they then share the texture on the GPU.
  - Which image a node names isn't in the structure hash. With shared bindings, pointing one of two nodes at another image
    would keep the old text, and draw the wrong picture.
  - `images` is filled where the values are, so a kept text gets the new images (`updateNetwork`, "Refilled").
- A network may have as many image nodes as the group has textures, 8 here. With more, the material draws its own values, with
  a warning.
- **Derivatives are taken of each node's own Vector, right after it is worked out,** and the sampling is `SampleGrad`. `litAt` is
  straight-line code, so that is allowed there. Box mapping takes them before it picks a side, so a side's edge has no seam.
- `RenderShader` gets the images. The extractor looks at each image block every frame, since a changed path or color space
  doesn't change the network.
- `nodes.slang` gets the projections, and `node_reference.cc` the same in C++. `kCompilerVersion` goes up.

### 6. UVs (stage 4)
**Draft 3 of 2026-12-20,** after a pressure test (below). The owner approved the requests to UberTopo and then this design
that day. Stage 4a is built ("What stage 4a found", below). Checked at UberTopo `6598c83` and coredcc `d4f718a`.

#### What a user gets
- **A node `render.shader.uvMap`** (UV Map): param `set`, the name of one of the model's layouts; output `uv` (vec3, z is 0).
  Linked to an Image Texture's Vector with `FLAT`, it draws the image by the model's UVs.
- **A set has to be named until UberTopo's complex carries render geometry** (the first half of B3). coredcc refuses an active set
  on a complex until then. So a UV Map without a name, and `FLAT` with nothing linked, are refused with a message that says to
  name a set. The active set comes with B3, and is left out of this stage.
- **Only faces whose points are all corners have UVs at first.** Faces with sampled curved edges or inner points, terrain among
  them, get 0, 0.
- **What is missing shows as one color,** the image's lower left corner, with a warning. UVs can't be magenta, as they aren't a
  color.

#### Compiler
- **`set` is a plain `param`,** as coredcc asks for a name that picks an attribute. Changing it makes the network's text again.
- **Sets are numbered by distinct name** in the order the nodes ask, `uv0` to `uv3`, and the names stay out of the text. So
  networks that differ only in names have equal text and share a program, and a rename compiles nothing on the GPU.
- At most 4 sets; more is refused, as with images. A UV Map whose output reaches nothing asks for no set.
- `RenderShader::uvSets` holds the names.

#### Extractor
- **Materials are resolved in a first pass over the objects,** which gives the sets asked of each mesh. The second pass builds the
  meshes. Two objects that share a mesh can ask for different sets.
- **`GeometrySource::build` gets the names** and fills `RenderMesh::uvSets`: for each, its name and two floats a vertex. The coedge
  of each point is `FacePoints::owner`, and the UV is read through `uv::LayoutView`.
- **Every asked set gets an entry,** zeros if the model has no such layout, so a list never lacks a buffer.
- **A face with a corner that has no UV gets 0, 0 at all its corners.** coredcc marks a face without usable UVs the same way.
- **If a material asks for a UV set that a mesh was built without, the mesh is built again.** Sets that nobody asks for any
  more stay until the next build, so switching between two materials doesn't rebuild the mesh each time.
- **Warnings are kept with the mesh and repeated in every render:** a set that doesn't exist, with up to 8 names of those that do,
  and how many faces have no UVs.
- **Names:** `uvMap` takes the layout's own name. UberTopo's source will call it `uv:<name>`, as ubertopo-1 confirmed.

#### Renderer
- **One vertex buffer a set,** at slots 2 to 5, made when a picture first draws with it. One is freed when its mesh no longer has
  the set. No list can hold it then, since `validate()` has every mesh carry the sets its shaders read.
- **A program with sets has a vertex shader of its own,** appended with its other entry points for its count of sets, 1 to 4. A
  `Program` keeps its count, and the pipeline takes its buffers and vertex entry point from it. Programs without sets still use
  `meshVertex`.
- **`FragmentIn` and `litAt` stay as they are,** since every program shares them. A program with sets declares module-level
  variables `uv0` and on, and its entry points copy the interpolated values there first.
- **Lists are keyed by program, images and set names,** since the names pick the buffers.
- `RenderWorld::validate()` checks that each set has two finite floats a vertex, and that a mesh has every set its shaders ask for.
- The prepass, back faces and shadow maps don't read UVs.

#### The cut view
`clipMesh` interpolates each set at the vertices it makes, with the same `t` as the normal.

#### Tests
UberTopo's `uv::create_layout` and column writes make layouts in C++, so none of these waits for the command.
- **Without a GPU:** corners against a layout with a different value at every coedge, holes included; a seam (one vertex, two
  UVs); an unset and a faulty corner; a missing set; two sets on a mesh shared by two objects; a name with a dot; a face with a
  curved edge; another set asked with no edit; a UV edit, its undo and redo; the warnings in a second, unchanged render.
- **Against `node_reference.cc`, WARP and hardware:**
  - `FLAT` through UV Map, two sets in one network, and a mirrored object;
  - two nodes on one set, then one of them renamed;
  - two materials that differ only in the set's name: one program, and the right pixels in each;
  - an accumulated frame with soft shadows, which uses `separateFragment`;
  - five sets, no name, and an unlinked `FLAT` refused.
- **The cut:** a textured box cut across shows on its kept part what the uncut box shows, away from texel edges.
- **Unchanged:** the dump's files, and frame times without UVs.

#### Stages
| Stage | What | Waits for |
|---|---|---|
| 4a | The node, extractor, renderer and cut, tested with layouts made in C++ | built 2026-12-20 |
| 4b | The guide (with the margin between charts that 4 samples need), a script test and a picture, with a model unwrapped by script | built 2026-12-21 |

#### Pressure test
A fresh agent, reading only, 2026-12-20, on draft 2.
- **Survived:** the corner of each point, holes included; a UV edit moves the mesh's version, undo too, if versions are compared
  with `!=`; the cut and the cache notice it; WebGPU's limits; programs shared between documents.
- **Broke, and changed above:**

| Fault in draft 2 | Now |
|---|---|
| Two UV Maps on one set, one renamed: both still read the first, without a warning | `set` is a plain param |
| A new active set wouldn't show, as it moves no version | no active set in this stage |
| UV fields in `FragmentIn`, which all programs share | variables of the program's own |
| An unlinked `FLAT` became one color with no way to fix it in the node | refused, as today |
| Warnings only in the render that builds the mesh | kept with the mesh |
| A mesh without a set that its list needs would fail the frame | an entry for every asked set, and `validate()` |
| A second pass for UVs, with a corner kept for every vertex of every mesh | materials first, then one build |

- **Nobody had tried the entry points through Slang and Dawn.** Stage 4a started by trying them, and found two faults.

#### What stage 4a found
- **The vertex shader moved into the program.** Draft 3 had an entry point for each count of sets in `mesh.slang`. Appending it
  to the program leaves `mesh.slang` alone and keeps the two ends of the interface in one text.
- **Two of Slang's rules broke the first programs** (`docs/debugging.md`, "A material's own vertex shader"). The second drew the
  wrong set without any error, and only a test with two different sets shows it.
- **`placeVertex`** in `mesh_interface.slang` is the transform without semantics; `transformVertex` calls it. The dump's 62 files
  stayed the same, on WARP and hardware.
- **When a material asks for another set, the mesh keeps the sets it has,** up to a total of 8. A build for an edit drops the ones nobody asks for.
- **The tests write layouts through UberTopo's test access** (`dcc_test_access.h`), which has undo and redo too.
- **Tests:** `render_extract_uvs_*`, `network_nodes_uv*`, `render_cut_clip` and `cut_view_uvs`.
- **Draft 3 had no second pressure test.** What it changed (`set` as a plain parameter, the program's own `uv0` and on, warnings
  kept with the mesh) is covered only by the tests above.
- **Results:** S3 native-clang-release passed 887 of 887, the `long` tests included. After the rebase onto `a7bdf97`, without the
  `long` tests, 866 of 867 passed. coredcc's timing test `test_scene_growth` failed on the busy machine, then passed three times
  alone. The new tests also pass built with MSVC.
- **Frame times without UVs:** no large slowdown on WARP or hardware. The machine was busy (CPU 67 to 100%), so a difference
  of a few percent isn't ruled out.

#### What stage 4b found
- **Tests:** `tests/node/uv.test.ts`, in `forgedcc_smoke`. An image that holds its own coordinates shows each pixel's UV. On each
  face, UVs are as far apart as the points, by the command's `texelDensity`, to 0.0102 on WARP. No face is mirrored. Undo and redo
  take the UVs away and back.
- **The command's defaults stretch some shapes with flat sides.** The grid bent across the house's front wall in the first
  picture. ubertopo-1 reproduced it: charting makes 5 charts without stretch, and a later pass merges them into 2, one of them
  stretched up to 1.34:1. A plain box isn't affected. `maxAngle` 0.5 avoided it.
  - Fixed in UberTopo `c8030cb`, pinned with `0c1de7d` (2026-12-21): the house gets 4 charts by default, without stretch.
- **`forgedcc::addSolid` is bound for scripts,** for shapes other than cubes. A script can't taper a cube by moving its corners
  one at a time: UberTopo refuses the first move, which bends a flat face.
- We didn't measure the margin between charts, so treat the figure in the guide as an estimate.

#### For ubertopo-1
The owner agreed on 2026-12-20 to ask for these now, ahead of UberTopo's current order. The names are examples, and the design
is UberTopo's.
1. **A command that unwraps a complex into a named layout,** over `uv::unwrap` on an `Editor`. It is one undo step, with the
   main `UnwrapOptions` as inputs and the report as output. Stage 4 waits for this one only.
2. **Commands that list, delete and rename layouts.** Deleting or renaming the active one runs `core.attribute.setActive` as a
   sub-command, so that one undo covers both (coredcc `docs/render-geometry.md`, "Active attributes"). These come after the
   unwrap command, since UberTopo's editor can't undo removing a column yet.
3. **Confirm the name:** that UberTopo's own source will also call a layout `uv:<decoded name>`. Confirmed by ubertopo-1 the same
   day; names with a NUL are refused.
4. **Later, with a UV editor:** single corners' UVs, seams and pins.

The UV of points inside a curved face isn't asked for here. It belongs in UberTopo's patch-surface design.

**After the unwrap command: a plan for the first half of B3,** which the owner also agreed to on 2026-12-20.
- **What it is:** the complex as a source of coredcc's render geometry, over its face triangulation T(f), with layouts as
  `uv:<name>` and face numbers as `face`. B3's second half, tessellating curved faces, isn't asked for now.
- **What waits for it:** the active UV set on a complex, face numbers through coredcc, drawing a generated building, and removing
  forgedcc's temporary `render/extract/complex_source.cc`, which may be a useful start.

#### For forge-planner
Nothing is asked of coredcc.

## Known limits
- **Cut faces** aren't drawn with the network. A cut brick wall shows the cut's color there, or its material's base color with
  `cut.colorFrom` "object".
- **Far from a mesh's own origin** textures get blocky: at 10,000 units a float's step is about 0.001.
- **If Vector is linked to a group's unlinked input,** every pixel reads the same point, so the image shows as one color. Noise does the same.

## Stages
| Stage | What | Waits for |
|---|---|---|
| 1 | The block, the command, the node type (no drawing); reading files, without a GPU; mips for every size | nothing |
| 2 | Textures, group 3, lists by textures; `BOX`, and `FLAT` with a linked Vector; warnings | 1 |
| 3 | The guide, a script test, a picture of a brick building, times | 2 |
| 4 | UVs | UberTopo's unwrap command ("For ubertopo-1") |

Stages 1 to 3 are useful alone. Stage 4 is planned here so that the node doesn't change its meaning later.

## Tests
- **Kit:** open, undo, save and load; a network with an image keeps it alive; a purge keeps an opened image nothing uses; the
  source scan also refuses file access and `stb` in the kit.
- **Reading:** each file type and bit depth against known pixels; grey and palette PNGs; a path that isn't ASCII; two spellings
  of one path. Refused, with bounded memory: a cut-off file, an empty one, a PNG and a `.hdr` whose header says 65535², a small
  PNG that unpacks to gigabytes, a network path.
- **Mips:** build mips for images that are half black and half white, at sizes 1000×667 and 1023×1. Check that the last mip level is 0.5. A
  checker image wouldn't reveal a fault in the mips.
- **Shading, on WARP and hardware, against `node_reference.cc`,** at exact texel centres and whole levels, else with a stated
  tolerance, since WebGPU leaves the filter's exact weights open:
  - each projection, extension and interpolation, and blend 0, 0.5 and 1;
  - all six sides of a cube from 0 to 1 with an image whose corners differ, with `CLIP`;
  - turned, unevenly scaled, and mirrored (the image mirrored too); a 45° wedge, turned;
  - world Position and Normal across two objects; `CLIP` at 4 samples, where no dark line may show at the silhouette.
- **Color:** a sRGB image of one value gives the radiance of the same linear `baseColor`; a `DATA` image isn't converted; a `.hdr`
  above 65,504 gives no infinity; a hidden color under transparent pixels doesn't reach an edge.
- **Changing an image:** the test gives two nodes the same image, and then gives one of the nodes a different image. It checks that the pixels are right and that no shader compiles.
- **Two documents on one renderer:** a texture aged out, or a file changed, by the second; the first then draws correctly,
  without a GPU error.
- **Keeping:** an unchanged frame uploads and encodes nothing; a changed file is read again; each of the three kinds of missing
  image is magenta with its warning; a failed program with 10 image sets gives one warning.
- **Unchanged:** the dump's files are byte for byte what they were, written again just before the work starts. Frame times
  without images stay the same.

## Claims still open
Reading couldn't settle these. Stage 2 starts by trying 1 and 2.
1. `SampleGrad` and derivatives compile through Slang to WGSL that Dawn accepts in generated programs.
2. A fourth bind group changes no pixel and no time that can be measured in scenes without images.
3. The cap on `stb_image`'s memory makes it fail cleanly on every damaged file in the tests.

## Questions for the owner
Answered on 2026-12-20: yes to all four.

1. **Images stay files beside the document.** Recommended. Packing them needs the project file around the library, which
   doesn't exist yet.
2. **The node uses box mapping by default,** while Blender's node uses flat mapping with UVs. Recommended, because nothing here has UVs.
3. **The image block has a color space field with three values** (forge-planner's suggestion in `docs/color.md`).
   Recommended.
4. **`imageFolder` is a setting of the render,** since a document doesn't know its own folder. Without it, relative paths are
   refused with a warning.

## Results

### Stage 1 (2026-12-20, branch `image-textures-1`)
- **Kit:** `render.Image`, `render.image.open`, the document's `images`, and the node type. Nothing draws the node yet: a
  network with one draws the material's own values, with a warning.
  - The command's `colorSpace` has a fourth choice, `fromName`, which is its default. A block never holds it.
- **Reading:** `render/images/`. `decode.h` turns a file's bytes into a texture's pixels, `files.h` finds and keeps files, and
  `stb_decode.h` is `stb_image` with its memory counted.
  - A file of 2.5 MiB that unpacks to 256 MiB is refused, with at most 15 MiB held.
  - `stb_image` gives a partial picture for a cut-off JPEG, zeros for a cut-off BMP, and accepts a PNG without its last bytes.
    So each format's end is checked first.
  - 1,600 files with random damage gave a picture or an error, and no crash. That is a sample, not a proof.
- **Mips:** right for every size. With the old shader, the new test gives 0.02 in place of 0.5 at 1000×667. Both even, the code
  is as it was.
- **Pictures:** the dump's files are the same with the old mip shader and the new one on the hardware adapter, and match the
  saved hashes on WARP. (On hardware `scene_display.png` differs from its saved hash, as it did before this stage.)
- **Tests:** the full suite passed with clang (25 minutes, 2 jobs). With MSVC, the image, kit, mip and environment tests passed.
- **This stage doesn't limit the total size of all kept images, or release unused ones.** Both come with the
  textures in stage 2.

### Stage 2 (2026-12-20, branch `image-textures-2`)
- **The node is drawn.** Box with its six sides and its blend, and Flat with a linked Vector. Each node takes the
  derivatives of its own Vector and reads with `SampleGrad`.
- **The open claims:**
  - Claim 1 holds: Slang's `ddx`, `ddy` and `SampleGrad` in a generated program compile to WGSL that Dawn accepts.
  - Claim 2 holds for pixels: the dump's 62 files are the same as stage 1's on WARP and on the hardware adapter. Times are level too. The best of 4 runs
    of an unchanged frame, master against this branch, alternated with nothing else running: 400 boxes on hardware
    18.6 to 24.5 ms against 18.6 to 20.1 ms, and 100 boxes on WARP 37.96 to 38.54 ms against 37.89 to 38.40 ms. The
    cold frame's render is the same.
- **Where the files are read:** `images/world_images.h` fills each shader's images for a picture, once a call, through the
  process's `ImageFiles`. The host calls it, and so do the tests. The renderer's `ImageTextures` (`image_textures.h`) makes
  the textures, keeps them, and makes each list's group 3.
- **Two flags a node, in the values:** whether the pixels are there (else magenta) and whether the color is multiplied by
  alpha. The compiler leaves room for them and the loader sets them, so a file that can't be read, or one that gains
  transparency, changes no program.
- **Changed from the plan:**
  - Group 3 always has 8 textures. WebGPU's least `maxSampledTexturesPerShaderStage` is 16, and group 0 takes 8, so no
    adapter has fewer.
  - A node without an image is magenta in its program's text, with a note, and reads no texture. Whether a node has an
    image is in the structure key, so this costs nothing. A deleted image is magenta with a warning.
  - The blend's weights are this plan's own: a side counts once its part of the normal passes (1 − blend) of the largest,
    and the weights are then made to sum to 1. At 0 it is the rule of equal sides.
  - `renderer.h` was at the size limit, so the frame's settings and outputs moved to `frame_settings.h`.
- **A known cost:** a render without the picture reads no image, so its lists have magenta, which only the main pass would
  show. Going between renders with and without the picture therefore makes the lists and their bundles again.
- **Tests:** `nodes_image*` on WARP and hardware, against `node_reference.cc`:
  - each extension and interpolation on Box, then Flat, Data and Alpha;
  - the six sides of a cube from 0 to 1 with Clip, turned up in turn, turned 30° about z, and mirrored;
  - blend 0, 0.5 and 1 with a slanted Normal;
  - no image, and a missing file that is read once it is there;
  - colors hidden under transparent pixels, judged where alpha is at least 0.25 (below that, dividing by alpha magnifies the
    filter's rounding);
  - two nodes on one image, one pointed at another (refilled, nothing compiled), an unchanged frame (nothing uploaded or
    encoded), a changed file, and a document drawing after other calls let go of its textures;
  - `network_kept`: nine nodes with an image are refused and eight are drawn.
- **Checks:** the full suite passed with clang (862 of 862); with MSVC the build has no warnings and the network and
  extractor tests pass; the dump's 62 files are the same as stage 1's on WARP and hardware.
- **Not tested yet,** for stage 3: Clip at 4 samples along a silhouette, a failed program with several image sets giving
  one warning (written, not tested), and 16-bit and `.hdr` images through the shader.

### Stage 3 (2026-12-20, branch `image-textures-3`)
- **A fault found:** `CLIP` at 4 samples drew a dark line along silhouettes (`nodes_image_clip_edge`, Clip up to 0.144
  darker than Extend). A pixel on a silhouette is shaded at its centre, which can lie up to about 0.7 of a pixel outside
  its face, far past the margin of a thousandth this plan gave. The margin now adds one pixel's change in (u, v), from the
  derivatives the node already takes. The cost: a Clip edge inside a face shows up to a pixel more of the image.
- **The script test** (`tests/node/image.test.ts`): a house of 24 cubes with a brick PNG the test writes, read by a path
  relative to `imageFolder`. Without the folder, the house is magenta and there is one warning. With the folder, the
  image is uploaded only once, and a second image compiles no shader. A second test has two documents on one renderer: the first's texture is let go of while
  the second renders, then their file changes through the second, and the first draws the new file.
- **The picture:** `brick-house_forgedcc_forgedcc-1_2026-12-20.png` in the artifacts folder. The bricks run on across the
  cubes, since the network reads Geometry's world Position and Normal.
- **More shading against the reference:** a 16-bit PNG and a `.hdr` past 65,504 through the shader (`nodes_image_range`),
  and the exact ties of a 45° slope at blend 0 (in `nodes_image_blend`).
- **Times,** on WARP at 768×512 with the house: an unchanged render 131 ms, one after pointing at another image 138 ms.
- **The guide:** "Image textures" in `docs/rendering.md`.
- **Still not tested:** a real wedge mesh, turned (the ties stand in for it); world Position across two objects against
  the reference (the picture shows it); a failed program with several image sets giving one warning, since nothing can
  make a program fail on purpose yet.

## Pressure test
A fresh agent read draft 1 (`ae67651`) against the code, 2026-12-20. It built nothing; one small script checked the mips.

| Claim of draft 1 | Result |
|---|---|
| A pointer param keeps its block alive and can be set | Survived; an opened image that isn't linked isn't kept |
| `updateNetwork` sees another image without a compile | **Broke:** it does, but with shared bindings the kept text is wrong |
| A change inside the image doesn't reach the network | Survived |
| Group 3 is free and 16 textures are enough | **Half broke:** the group is free; 16 leaves none of the 2 to keep free |
| An unread group changes nothing | Open; the sky would have failed without it |
| `SampleGrad` works through Slang and Dawn | Open |
| The mesh's own normal from `ObjectData` | Survived, also turned, mirrored and unevenly scaled |
| `local` is the mesh's own position, cut meshes too | Survived |
| `MipGenerator` for sRGB and any size | **Broke** for sizes that aren't powers of two: the last level of a half black, half white image of 1000 is 0.02 |
| `stb_image` is safe after a size check | **Doubtful:** the header doesn't limit what it unpacks |

**What changed:**
- A binding for each node; generations for textures; lists matched by their textures; group 3 bound for the sky too.
- Mips for every size; derivatives of each node's own Vector, where draft 1 took them before Vector existed.
- The table of sides, the rule for equal sides, the Normal input, the margin of `CLIP`.
- Reading from one buffer with capped memory, the `.hdr` limit, network paths, one look at each file a call, a memory limit for
  everything kept.
- What is drawn with no image, the default color space, the block kept after it is opened, and the known limits.
- Tests that would have missed their fault: the mips, the swap, and a single document.
