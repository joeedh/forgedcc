# C3: neutral material, light and camera blocks (2026-12-03)

Status: v2, after one pressure test (§10); the owner answered §8 (2026-12-03). Ready to build. Strategy §4, §6, §14 Track C
step 3.

## 1. Problem
- Today a scene's look lives outside the document. The renderer draws every object with one fixed material,
  and the sun, the environment and the camera come from the `RenderSettings` a script passes to each
  `forgedcc::render` call (C2, step 9). Nothing of it is saved, undone or edited through the datapath.
- The strategy (§4, "Checking the rule against Unreal") makes materials, lights and cameras **neutral blocks in
  a portable kit**: block types that need only coredcc, so the Unreal host can load the same kit and map a
  material block to a `UMaterial`. forgedcc reads them into its render world; the Unreal host would read them
  into its own.
- Milestone 1 (strategy §14) needs C3 "with one fixed material": a script builds a model with commands, gives it
  materials, lights and a camera, renders it and saves it.
- A3 (coredcc `docs/plans/2026-12-03-a3-render-geometry.md` §7) leaves to C3 the decision of where a material
  is assigned: object, face or block.

## 2. What exists
From coredcc at the pin `82c9899` (references are to coredcc's `source/coredcc/`) and forgedcc master:
- **Block types** are registered by a kit with a `BlockProvider` and `BlockTypeInfo` (`lib/registry.h:95-135`).
  There is no generic property-bag block type; `testapp/items.cc` is the model, and `tests/lib/doc_fixture.h`
  keeps its payload in a `PropertyBag` written with `BlockWriter::bag` (`lib/block_io.h:78-85`), which keeps
  unknown entries. A struct over a bag needs a `ValueAccessor` per member (`api/struct.h:25`).
- **Object data** is any block type whose struct has the parent `coredcc.ObjectData` (`scene/object.h:59-61`);
  `core.object.new` checks only that (`scene/membership_commands.cc:673-686`). Data with no `Spatial` gets empty
  bounds (`scene/evaluator.cc:656-671`). `objects["Sun"].data.intensity` resolves, since `data` returns the
  block's own struct (`scene/object_struct.cc:11-22`).
- **Attachments** can be put on any block (`lib/library.h:271-306`; undoably through `core.block.attach` and
  `attachUndo`). The library lists their refs, GC marks through them (`lib/gc.cc:205`), duplicates remap them
  (`lib/duplicate.h:17-20`), files save them. The default duplicate policy is Drop (`lib/attachment.h:112`).
  **`coredcc.Object`, `coredcc.Scene` and `coredcc.ObjectData` don't expose `attachments`** on the datapath
  (`api/attachments.h:7-12` is called only by a test struct), so `setPointer`'s type check (`api/resolve.cc:705-745`)
  never runs for them: a command writing an attachment's ref checks and undoes it itself.
- **Ref kinds:** `OptStrong` reads empty while its target isn't Live, comes back on undo, keeps the target from
  GC, and is skipped by delete cascades (`lib/block.h:73-83`, `:174`; `command/block_commands.h:17-22`).
- **Saving** writes what is reachable from Root, FakeUser and Host-pinned blocks (`lib/io/library_io.h:76-80`). A
  block that nothing references is not saved; the History pin `CreatedBlocks` gives doesn't make it a root.
- **Commands that make blocks:** a sub-command with a redo slot that isn't `RerunSafe` is refused under a parent
  without a redo slot (`command/executor/executor.cc:112-135`). `core.object.new` and `core.block.attachData`
  are such sub-commands. A command without a redo slot is redone by running its exec again, which would make a
  block under a new id (`command/command.h:34-35`). `core.object.applyDelta` is `RerunSafe`
  (`scene/apply_delta.cc:255`).
- **Optional:** at the pin it exists for command inputs only (`props/kind.h:99-100`), and required inputs aren't
  enforced until coredcc's optional-properties stage O3.
- **No camera, light or material** exists in coredcc. `coredcc.Scene` has no active camera and no environment.
- **Units** are only `None, Length, Angle, Time, Mass, Factor` (`props/units.h:20`): nothing photometric.
- **Root collections** (`materials[...]`) are added by the host to its root struct; a kit exports a helper the
  host calls before registering the root (`drive/driver_list.h:92`). `ApiRegistry::add` doesn't need a
  collection's item struct registered first (`api/struct.cc:105-165`).
- **Rotations:** `TransformState::rotation` is the world rotation without scale or shear
  (`scene/transform.h:24-26`); aiming an object is a Rotate delta through `core.object.applyDelta`.
- **forgedcc's renderer** has `RenderMaterial`, one `SunLight` (always present), up to 16 `PointLight`s, one
  `Environment` and a `RenderCamera` (`render/world.h`). Material values go into each object's `GpuObject`, and
  the cache writes only objects whose bytes changed (`render/cache.cc:247-251`).
  - **The HDR target is `RGBA16Float`** (`render/formats.h:12`, largest value 65504), and exposure is applied
    after it, in post (`render/shaders/post.slang`). A smooth metal's specular peak under C2's own sun of 3.0
    already exceeds 65504 at the shader's smallest roughness; it becomes infinity, then NaN in the tone map.
  - `RenderWorld::validate` fails the frame on a negative or non-finite material value (`render/world.cc:93-106`).
- **The host doesn't load kits yet** ("For the next coredcc pin" in `docs/tasklist/pins/coredcc-changes.md`). Boxes are made by
  `addBoxAt` outside any command (`host/box.cc:72-75`); UberTopo has no command that makes a primitive.

## 3. Design

### 3.1 The kit
- **Its own code and include root, needing only coredcc:** `kits/renderkit/` at the repository's top, with
  headers under `kits/renderkit/include/renderkit/` (namespace `renderkit`), built as the static library
  `forgedcc_renderkit` that links coredcc and nothing of forgedcc or UberTopo.
  - Its own include root means `#include "forgedcc/…"` doesn't resolve from it; forgedcc's targets expose
    `source/`, which renderkit doesn't see.
  - A test scans renderkit's sources for `forgedcc/` and `ubertopo/` includes, and a test executable loads the
    kit into a bare coredcc `Runtime` with no forgedcc host (step 2).
- **Kit id `render`** (an owner question, §8): `KitDef("render").version(1)`, with a UI name and description
  following the strategy's §12 "Visual design" writing rules. It needs no host feature.
- **It registers:** the client `render`; the block types `render.Material`, `render.Light`, `render.Camera`;
  the attachment types `render.MaterialSlot` and `render.SceneView`; their structs; the commands of §3.6.
- **It exports for a host:** `renderkit::kit()`, `renderkit::addRootMembers(ApiStruct &root)` (the collections
  `materials`, `lights`, `cameras`), and C++ readers (§3.7).

### 3.2 Units (an owner question, §8)
Recommended: photometric, as glTF's `KHR_lights_punctual` and Unreal use for lights, so a file means the same in
both.
- A sun's intensity is illuminance in lux; a point light's is luminous intensity in candela.
- An environment's and an emissive surface's are luminance in nits (cd/m²): the luminance of a value of 1 in
  the color (and in the image, for an image environment). glTF's emissive strength and Unreal's sky-light and
  emissive values are unitless scales, so the Unreal host converts those two with its own exposure convention.
- A camera's exposure is EV100. The scale is `k = 1 / (1.2 · 2^EV100)` (Lagarde and de Rousiers, "Moving
  Frostbite to PBR", 2014): at EV100 15, 100 000 lux becomes `100000 / 39321.6 ≈ 2.54`, near C2's sun of 3.0.
- **Pre-exposed:** the extractor multiplies every light's, the environment's and every emission's values by `k`
  before they reach the GPU, and the post pass's exposure is 1. Unexposed photometric values (10⁵ lux, times a
  specular peak) would overflow the half-float target. Changing a camera's EV100 rewrites every emissive
  object's `GpuObject`.
- **The main pass clamps its output to 65 000** before writing the HDR target. A specular peak can still
  overflow after pre-exposure, and does today with C2's settings sun.
- coredcc has no unit family for these, so the properties are plain floats whose UI name and description say
  the unit, with typical values ("Intensity (lux). Direct sun is about 100 000; an overcast day about 1 000.").
  Unit families are requested in §9.
- **Defaults by kind:** `render.light.newObject` sets the intensity for the kind it makes (§3.5). Changing a
  light's `kind` later keeps its number, which then means another unit; the member's description says so.
- **A dark or blown-out picture is reported**, since EV100 is easy to get wrong: when the scene's lights are
  used and the display picture's mean is below 2% or above 98%, a warning names the EV100 that would bring the
  mean to 18%.
- `RenderSettings`' own lights keep C2's relative units with `exposure` as a plain multiplier (§3.8).

### 3.3 Material
`render.Material`, a block. The metallic-roughness core that glTF, Unreal and C2's renderer share:

| Member | Kind | Default | Range |
|---|---|---|---|
| `baseColor` | vec3, `Color`, linear | 0.8, 0.8, 0.8 | 0 to 1 |
| `metallic` | float, `Factor` | 0 | 0 to 1 |
| `roughness` | float, `Factor`, perceptual | 0.5 | 0 to 1 |
| `emission` | vec3, `Color`, linear | 1, 1, 1 | 0 to 1 |
| `emissionStrength` | float, nits | 0 | 0 and up |

- Emission is off by default through its strength, not its color, so setting a strength alone makes a white
  emitter. A strength in daylight-scale nits is dim at EV100 15, as a screen is in sunlight; the description
  says so.
- No alpha, no textures, no double-sidedness: C2's renderer draws none of them, and a value nobody draws is a
  trap for an agent. They come as new members later; a file keeps entries it doesn't know.
- The payload is a `PropertyBag` written with `BlockWriter::bag`, `payloadVersion` 1, every entry written
  (set or default), so a later change of a default doesn't change what an old file means. Members are exposed
  by a `ValueAccessor` each; writes go through `core.property.set`, undoable with no kit code.
- **New materials are FakeUser,** so a material is saved, and kept from GC, until it is deleted, whether or not
  anything uses it yet.
- `duplicate` copies the bag.

### 3.4 Where a material is assigned
`render.MaterialSlot`, an attachment with one member, `material`: an `OptStrong` reference to a
`render.Material`, which may be empty.
- **It may be on an object or on object data** (any block whose struct is a `coredcc.ObjectData`). The
  renderer takes the object's slot if it holds a material, else the data block's, else the default material
  (§3.3's defaults, which equal C2's fixed one).
  - The data block's slot is what glTF and Unreal's static meshes do: every object that uses the mesh shares
    it. The object's slot is Unreal's per-component override, and Blender's "link to object".
  - Putting it on the data block needs nothing from the data's kit, since attachments go on any block.
- **One material per slot in C3.** Per-face materials become a list in the same attachment, with index ranges
  per slot from the render-geometry capability (A3 §7), once list values (strategy §6) exist. The attachment's
  payload version moves then; a C3 file reads as a list of one.
- `onDuplicate = Copy`, so a duplicated object or mesh keeps its material.
- A slot whose material was deleted reads empty and the renderer goes on to the next place; undo brings it
  back.
- At the pin the member can't be declared Optional (struct members gain it with O1/O2); the getter returns a
  null `PointerRef` when empty, and the member is marked Optional when the pin allows.

### 3.5 Light and camera
Both are object data (struct parent `coredcc.ObjectData`), so an object's transform places them, as Blender,
glTF and Unreal do. Neither has geometry or `Spatial` in C3; picking them in a viewport is milestone 4's.

**`render.Light`:**

| Member | Kind | Default | Notes |
|---|---|---|---|
| `kind` | enum `sun`, `point`, `environment` | `point` | |
| `color` | vec3, `Color`, linear | 1, 1, 1 | 0 to 1 |
| `intensity` | float, 0 and up | by kind, from `newObject`: sun 100 000 lux, point 1 000 cd, environment 5 000 nits | the block's own default is 1 000. **Split by the renderer pipeline's stage 6a** ([lights](../renderer/lights.md)) into `illuminance`, `luminousIntensity` and `luminance`; `intensity` stays for scripts, without storage |
| `castShadows` | bool | true | the sun only, in C2's renderer |
| `image` | string, a file path | "" | an environment only: an equirectangular `.hdr`; empty means a constant color |

- A `sun` shines along its object's −z; a `point` sits at its object's origin; an `environment` ignores its
  object's transform (rotating the environment is later). Unreal's directional light shines along its +x; its
  host converts.
- An `image` path is relative to the process's working directory until forgedcc has a project file. A missing
  or unreadable image is reported and drawn as the color: content of a document doesn't fail a render. (A path
  given in `RenderSettings` still fails it, as in C2, since it is the caller's argument.)
- The environment is a light, as USD's dome light and Unreal's sky light are, so a scene needs no world block.
- Spot and area lights come when the renderer draws them.

**`render.Camera`:**

| Member | Kind | Default | Range |
|---|---|---|---|
| `projection` | enum `perspective`, `orthographic` | `perspective` | |
| `fieldOfView` | float, `Angle`, vertical | 0.8 rad (about 46°) | 1° to 179° |
| `orthographicHeight` | float, `Distance` | 10 | above 0 |
| `nearClip` | float, `Distance` | 0.1 | above 0 |
| `farClip` | float, `Distance` | 1000 | above 0 |
| `exposure` | float, EV100 | 15 | −10 to 30 |

- It looks down its object's −z with +y up, as glTF's camera does. Its frame is the object's world translation
  and `TransformState::rotation`, which has no scale or shear.
- The picture's aspect comes from the render's width and height. The field of view is vertical, as glTF's
  `yfov`; Unreal's is horizontal and its host converts.

**The scene's camera:** `render.SceneView`, an attachment on the scene block with one member, `camera`: an
`OptStrong` reference to an object, which may be empty. `onDuplicate = Copy`. A camera object made when the
scene has no camera becomes it.

### 3.6 Commands
- **Every command has its own undo and redo slots.** A command that makes blocks records them with
  `CreatedBlocks` and its redo brings back the same ids. A command with sub-commands has a redo slot, as
  coredcc's executor requires; sub-commands are redone first (`command/executor/record.cc:266-276`).
- **Ref writes are checked and undone by the command:** the type (`render.Material`, an object whose data is a
  `render.Camera`), and the old and new ids, written with `Library::writeRef`.
- **Required inputs are checked by the command** until coredcc's O3 enforces them. Names, UI names,
  descriptions and errors follow §12's writing rules; outputs are written last.

| Command | Inputs | Output | What it does |
|---|---|---|---|
| `render.material.new` | `name` (default "Material"), then any of §3.3's members (each defaulted) | `material` | Makes a material block (FakeUser) |
| `render.material.assign` | `target` (required: an object or object data), `material` (may be empty) | — | Puts `material` in `target`'s slot, attaching one if needed (a `core.block.attachData` sub-command); an empty `material` empties the slot |
| `render.light.newObject` | `name` (default "Light"), `kind` (default `point`), `location` (default 0, 0, 0) | `object` | Makes a light block with the kind's intensity, and an object for it through `core.object.new` |
| `render.camera.newObject` | `name` (default "Camera"), `location` (default 0, 0, 0) | `object` | Makes a camera block and an object for it; it becomes the scene's camera if the scene has none |
| `render.scene.setCamera` | `camera` (may be empty: an object in the scene whose data is a camera) | — | Sets or empties the scene's camera, attaching a `render.SceneView` if needed |
| `render.lookAt` | `object` (required), `target` (required, a point) | — | Turns `object` so its −z points at `target`, with +z up where it can be: a `core.object.applyDelta` sub-command |

- `render.material.assign` refuses a target that is neither an object nor object data: "'Scene' can't hold a
  material. Choose an object, or the mesh it uses."
- `render.scene.setCamera` refuses an object outside the scene: "'Cam' isn't in this scene. Add it to the scene
  first, or choose a camera that is."

### 3.7 What the renderer reads
forgedcc's extractor (C2's `render/extract/`) gains a pass over the evaluated scene, each frame:
- **Materials:** for each drawn object, §3.4's rule, through `renderkit::materialOf(lib, object, data)`. Values
  are clamped to their ranges, and a non-finite one is replaced by the default and reported, so a bad value
  never fails the frame. The cache's byte comparison of `GpuObject` already decides what to write.
- **Lights:** every visible scene member whose data is a `render.Light`. Hidden lights don't shine and don't
  count as "the scene has lights".
  - One sun: the brightest visible `sun`; others are reported ("Only one sun is drawn; 'Sun.001' was left
    out."). With no sun, the render world's sun has intensity 0 and the shadow pass is skipped.
  - The first 16 `point` lights in scene order; the rest are reported.
  - One `environment`, the first; others reported. With none, the environment is black, unlike the settings'
    dim grey of C2.
- **Camera:** the scene's `render.SceneView` camera, if set, Live, a member of the scene, and holding a
  `render.Camera`. Hidden doesn't matter (hiding a camera tidies a viewport; it doesn't change the render).
  Otherwise the settings' camera is used and the reason reported. A near clip at or beyond the far clip is
  reported, and C2's defaults are used for both.
- **Counts:** lights and cameras get their own counts in `ExtractCounts` (`lights`, `cameras`) and aren't counted
  in `objectsSkipped`.
- No versions are kept: reading these values costs less than comparing versions would save, and the renderer
  already writes only bytes that changed. The environment image is read again only when its path changes, as
  in C2.

### 3.8 `forgedcc::render` and its settings
- **`RenderSettings.cameraFrom`:** `"auto"` (the default) uses the scene's camera when there is one, else the
  settings' camera, framed or given as in C2. `"scene"` and `"settings"` force one. `lookFrom(...)` sets it to
  `"settings"`, so a script that aims the camera itself keeps doing so after it makes a camera object.
- **`RenderSettings.lightsFrom`:** `"auto"` uses the scene's lights when it has any visible light, else the
  settings' sun and environment in C2's relative units. `"scene"` and `"settings"` force one.
- **Exposure:** with the scene's lights, pre-exposed (§3.2) with EV100 from the scene's camera, or from
  `RenderSettings.ev100` (default 15) when the camera is the settings'. With the settings' lights, `exposure`
  as in C2.
- The result says which were used (`cameraFrom`, `lightsFrom`: `"scene"` or `"settings"`).
- C2's tests and smoke test have no light or camera blocks, so they draw as before.

## 4. Edge cases
- **A material deleted while assigned:** the slot reads empty, and the next place in §3.4's order is used; undo
  brings it back.
- **A material on a data block shared by objects with different object slots:** each object resolves alone.
- A light with **intensity 0** is valid and gives no light.
- **The scene camera's object no longer holds a camera** (its data was changed), **or left the scene:** reported,
  and the settings' camera is used.
- **Undo past `render.camera.newObject`** removes the camera and empties the scene's camera; redo brings back the
  same ids, so the `SceneView` ref resolves again.
- **Two scenes:** each has its own `SceneView`; a camera object in one scene isn't usable as the other's.
- **Loading a file whose kit isn't loaded:** coredcc keeps the blocks as placeholders (strategy §6); that is
  coredcc's, not C3's.
- **The Unreal host** converts this kit's light and material members as §3.2 and §3.5 describe. Nothing in the kit refers to
  forgedcc's renderer.

## 5. Steps
Each ends with its tests passing on WARP and the RTX 5050 locally and on CI, committed and pushed.

| Step | Work | Proof |
|---|---|---|
| 1 | The host loads kits: forgedcc's own registrations become kit `forgedcc`; UberTopo loads through `ubertopo_kit()`; `forEachUnowned` is empty; `setStrict()` | `apiCatalog` lists kits `forgedcc` and `ubertopo`; a registration outside a kit is refused; the S3 run unchanged |
| 2 | `kits/renderkit/`: the kit, `render.Material`, its struct, the `materials` root member, `render.material.new` | In a bare coredcc Runtime (no forgedcc): make, edit, undo, redo (same id), save, load, an unknown entry kept, an unassigned material saved; the include scan passes and fails on a planted `forgedcc/` include |
| 3 | `render.MaterialSlot`, `render.material.assign`; the extractor's slot rule and value clamping | Two boxes, one red and one metal; object slot beats data slot beats default; editing a color writes only that object's bytes (C2's counted rules); delete, undo and redo of an assigned material; a refused target |
| 4 | `render.Light`, `render.light.newObject`, `render.lookAt`; the extractor's lights; `lightsFrom`, `ev100`; pre-exposure; the main pass's clamp; the dark-picture warning | The same picture from a scene sun and environment and from equal settings lights, converted, within C2's reference tolerances; point lights checked in the extracted `RenderLights` against hand-computed values, then drawn against `reference.cc`; a metal of roughness 0 under 100 000 lux gives finite pixels; one sun of two reported; 17 points, one reported |
| 5 | `render.Camera`, `render.SceneView`, `render.camera.newObject`, `render.scene.setCamera`; `cameraFrom` | The same picture from a scene camera and from `lookFrom` with the same eye and target; `lookFrom` wins under `"auto"`; a camera deleted, or outside the scene, falls back with a warning; undo and redo of `newObject` keep the scene's camera |
| 6 | Scripts: the smoke test builds boxes with `addBoxAt` (UberTopo has no primitive command), then materials, a sun, an environment and a camera with commands, renders, saves and loads | Under Node, the picture after load equals the one before; the catalog's names and descriptions reviewed against §12's writing rules |
| 7 | Outcome: times, what was learned; strategy notes for forge-planner | — |

## Progress

### Step 1, done (2026-12-03)
- `host.cc`'s `makeContext` loads `ubertopo_kit()`, then the kit `forgedcc` (the root struct and owner; coredcc's
  `register*` calls inside it keep their `core` scopes), checks that nothing is unowned, and calls `setStrict()`.
- `tests/host/test_host.cc` (`host_kits`): the three kits are Loaded; owners are `forgedcc` for the root struct,
  `ubertopo` for `ubertopo.complex.newObject`, `core` for `core.object.new`, `render` for `render.material.new`;
  the catalog lists the kits; a struct registered outside a kit is refused with FailedPrecondition.
- S3 native-clang-debug: 326 of 326, unchanged otherwise.

### Step 2, done (2026-12-03)
- `kits/renderkit/`: the kit (`kit.cc`), `render.Material` with its struct, the `materials` root collection and
  `render.material.new` (`material.cc`). The host loads it before `forgedcc`, which depends on it.
- **Differs from §3.3:** the material is a plain struct in memory (members through `addField`), written as a bag
  only in `serialize`, every entry set. The same `PropertyDef`s make the struct's members, the command's inputs
  and the payload's entries.
- `NewMaterial` keeps a `LibraryRef`, as coredcc's `NewScene` does, so a material that is undone and then pushed
  out of the history is destroyed (`renderkit_discard`).
- Tests in a bare coredcc Runtime, with a two-kit host and strict kits (`tests/renderkit/test_renderkit.cc`):
  `kit`, `material` (made with values, read and written by path, an edit undone and redone, the making undone and
  redone under the same id), `discard`, `save` (an unassigned material saved and loaded with its values; a planted
  unknown entry `sheen` kept). `renderkit_scan` passes on the kit, and `renderkit_scan_planted` fails, as it must,
  on a planted `forgedcc/` include.
- S3 native-clang-debug: 332 of 332, the kit's six among them.
- Mutants caught: no FakeUser (the save test finds no material after the load); a redo that does nothing (the
  material doesn't come back).

### Step 3, done (2026-12-03)
- `kits/renderkit/src/slot.cc`: `render.MaterialSlot` (payload version 1, one reference; `onDuplicate = Copy`) and
  `render.material.assign`. With no slot on the target it attaches one through `attachUndo` (the sub-command's undo
  and redo are the whole of it); with one, it writes the reference and keeps the old and new ids.
  `renderkit::assignedMaterial(lib, object, data)` gives the material block.
- **The extractor** (`render/extract/extract.cc`) gives each drawn object its assigned material, each material
  converted once a frame. A value out of range is drawn clamped, one that isn't a number as the default, and
  either is a warning in `ExtractCounts::warnings`, which `forgedcc::render` adds to the result's warnings.
  Emission is `emission × emissionStrength × exposure`, with `ExtractOptions::exposure` from the new
  `RenderSettings.ev100` (default 15).
- **Found while testing:** coredcc remembers a command's inputs, so a second `render.material.new` without a color
  took the first one's (`docs/debugging.md`). The command's value inputs are `NotRemembered`.
- Tests: `renderkit_assign` (bare Runtime: an object's slot set, changed, undone, redone; a material refused as a
  target; a deleted material reads empty until undone; an empty material empties the slot; inputs not remembered);
  `render_extract_materials` (UberTopo boxes: default, mesh slot, object slot winning, emptied; NaN and 2 drawn as
  0.5 and 1 with two warnings; 1.2 · 2¹⁵ nits at EV100 15 gives an emission of 1); the smoke test's materials case
  (two boxes, materials made and assigned from script; an unchanged frame writes nothing; a color edit writes one
  object). The picture: `c:/dev/artifacts/render-materials_forgedcc_forgedcc-1_2026-12-03.png`.
- S3 native-clang-debug: 334 of 334.

### Step 4, done (2026-12-03)
- `kits/renderkit/src/light.cc`: `render.Light` (object data; payload version 1) and `render.light.newObject`, which
  makes the light with its kind's intensity and runs `core.object.new` as a sub-command for its object. Its inputs
  are not remembered. `lights` is a root collection by name.
- `kits/renderkit/src/look_at.cc`: `render.lookAt` turns an object's −z toward a point, up as near the world's +z as
  it can be. It is one Rotate delta through `core.object.applyDelta` (a sub-command, so undo and redo are that
  command's), about the object's world position. With no `target` it is refused, not aimed at the origin. A locked
  or driven rotation is refused too.
- `kits/renderkit/src/fields.h`: a block's plain values described once (def, type, offset). The struct, the
  command's inputs and the payload come from that one list. `blocks.cc` holds what the kit's object-data types
  share (the root collection, `name`, the object made for new data). Material still has its own code from step 2.
- **The extractor's lights** (`render/extract/lights.cc`, `extractLights`): the brightest visible sun, the first 16
  points in scene order and the first environment, each pre-exposed. Those left out are named in a warning. No sun
  gives intensity 0 and no shadow pass (`shadow.cc` already skipped it); no environment gives black. Light objects
  are counted in `ExtractCounts::lights`, not `objectsSkipped`.
- **`forgedcc::render`**: `RenderSettings.lightsFrom` ("auto", "scene", "settings"), and `RenderResult.lightsFrom`
  says which was used. Under the scene's lights, `exposure` is 1 (the lights are already exposed). A scene
  environment's image that can't be read is drawn as its color, with a warning. A picture with a mean under 2% or
  over 98% gets a warning that suggests an EV100. `RenderResult.colorAt(x, y)` reads the picture.
- **The main pass clamps radiance to 65000.** Found while testing: on D3D12 (WARP and the RTX 5050), removing the
  clamp doesn't change the mirror case. A roughness-0 metal's peak there is about 10⁶ times its irradiance, far
  over 65504, and it is still drawn white. The clamp stays for backends not checked (Vulkan, Metal); the
  `scene_mirror` test checks the result, not the clamp.
- Tests:
  - `renderkit_light` (bare Runtime): a sun by path, undone and redone with the same ids; turned toward the origin
    and back; refused without a target.
  - `render_extract_lights`: 17 points, 16 drawn, the 17th named; no sun and no environment; a hidden point
    doesn't count; two suns, the brighter drawn; two environments, the first drawn.
  - `scene_match`, `scene_mirror`, `scene_dark` (WARP and hardware). A kit sun and environment draw the same
    picture as the settings' with the same values exposed by hand (0 of 255 apart). A mirror under 100 000 lux is
    white. A lone point light at the daylight exposure warns that the picture is almost black.
  - Not done from the step's list: the point lights against `reference.cc`. The renderer's point lights are C2's
    and tested there; this step only feeds them.
- S3 native-clang-debug: 342 of 342.
- CI: steps 2 to 4 failed on `native-msvc-release` (C4458, a local hiding a member; `docs/debugging.md`). Fixed
  in `5e37057`.

### Step 5, done (2026-12-03)
- `kits/renderkit/src/camera.cc`:
  - `render.Camera` (object data; payload version 1; §3.5's members on `fields.h`).
  - `render.SceneView`, an attachment on the scene with an `OptStrong` reference to the camera object.
  - `render.scene.setCamera`, and `render.camera.newObject`. When the scene has no usable camera, the new one
    becomes the scene's, through `setCamera` as a sub-command.
  - `renderkit::cameraOf` and `renderkit::sceneCamera`. `cameras` is a root collection.
- `setCamera` refuses three things, each with the plan's kind of message: a block that isn't an object, an
  object whose data isn't a camera, and an object outside the scene. An empty camera empties the scene's.
- **The extractor's camera** (`render/extract/camera.cc`, `extractCamera`):
  - Its frame is the object's world position and `TransformState::rotation`.
  - Its values are clamped to their ranges and reported. A near clip at or beyond the far clip draws with 0.1
    and 1000.
  - A camera that is named but deleted, outside the scene, or no longer a camera gives `SceneCamera::unusable`,
    a reason. The caller says what it did instead.
  - Camera objects are counted in `ExtractCounts::cameras`.
- **`forgedcc::render`**:
  - The scene is evaluated and the camera read first, so its EV100 exposes the materials' emission and the
    lights.
  - `RenderSettings.cameraFrom` ("auto", "scene", "settings"). "scene" without a usable camera fails the render
    and says why. `lookFrom` sets "settings".
  - `RenderResult.cameraFrom` and `cameras`.
- Tests:
  - `renderkit_camera` (bare Runtime):
    - The first camera becomes the scene's; a second doesn't take over.
    - `setCamera` changes the camera, empties it, and is undone and redone.
    - The three refusals.
    - Undoing the first camera empties the scene's camera; redoing it brings the same id back as the scene's.
  - `scene_camera_match` (WARP and hardware): under a sun and a sky, a scene camera at EV100 16 draws the same
    picture as `lookFrom` with the same eye and target at `ev100` 16 (0 of 255 apart). At 15 the picture differs
    by 51, so the camera's exposure is the one used. `lookFrom` wins under "auto".
  - `scene_camera_fallback` (WARP and hardware): a deleted camera, then one taken out of the scene, falls back
    with a warning. Undone, the scene's camera is used again. "scene" forced without a camera fails with the
    reason.
- S3 native-clang-debug: 347 of 347. The C3 targets also build without warnings under MSVC RelWithDebInfo.

### Step 6, done (2026-12-03), with one check split
- **The plan's check can't be done as written yet.** A file can't hold the boxes:
  - UberTopo's `ubertopo.Complex` block has no `serialize` at the pin (8338fb6), nor on UberTopo's master.
  - coredcc's save refuses a type that neither serializes nor is Transient.
  - The strategy already lists `serialize` for the complex as Track B's.
- So the smoke test has two cases:
  - **The whole scene from commands:** two boxes, two materials assigned, a sun aimed with `render.lookAt`, a
    sky and a camera, all from script. It renders from the scene's camera and lights, with no warnings. The
    picture: `c:/dev/artifacts/render-scene_forgedcc_forgedcc-1_2026-12-03.png`.
  - **The kit's blocks saved and loaded:** a material, a sun, a blue sky and a camera with EV100 13. The file
    is loaded into an empty document. The four values read back the same, and the picture is the same, pixel
    for pixel (a blue sky, so not two black pictures).
- When UberTopo's complex serializes: put the boxes into the save-and-load case.
- New for loading from script: `forgedcc::newEmptyDocument()`, a document with no blocks (coredcc's
  `loadLibrary` needs that). `forgedcc::useFirstScene(host)` makes the loaded scene the Context's.
- **The catalog's text, reviewed** against §12's writing rules. Four strings changed:
  - `render.lookAt` with no scene: "There is no scene to turn an object in."
  - Without a target: "Choose a point for 'Sun' to look at (target)."
  - The light's intensity description says "For a sun, in lux: …" instead of "A sun's in lux".
  - Cast Shadows: "forgedcc draws shadows only from the sun it draws, the brightest."
  - The other descriptions already say what a thing is, give its unit and a sense of scale, and say what to do
    after an error.
- S3 native-clang-debug: 347 of 347 (the smoke test is one of them, now with 9 cases).

## Outcome (2026-12-03)
C3 is done: forgedcc renders a scene's own materials, lights and camera. They are made, aimed, assigned, saved
and loaded with the kit `render`'s commands, and that kit needs only coredcc.

### The claims of §6
All ten held:
1. **Held.** The kit is its own library and include root. `renderkit_kit` loads it into a bare Runtime, and
   `renderkit_scan` finds no forgedcc or UberTopo include.
2. **Held.** `renderkit_save` keeps an unknown entry.
3. **Held.** Slots work on objects and on UberTopo's complex block (`render_extract_materials`). The reference
   empties on delete and comes back on undo (`renderkit_assign`). A slot is copied with its object, with the same
   material, and the copy's slot is its own (`renderkit_duplicate`, added at step 7).
4. **Held.** `core.property.set` undoes a write to a material, with no kit code (`renderkit_material`).
5. **Held.** Lights and cameras are object data with no `Spatial`, and `scene.objects[0].data.intensity` resolves.
6. **Held.** `render.lookAt` is one `core.object.applyDelta` sub-command.
7. **Held.** `render.light.newObject` and `render.camera.newObject` run `core.object.new` (and `setCamera`) as
   sub-commands, and redo brings back the same ids.
8. **Held.** The renderer changed in two places only: the main pass's clamp, and an exposure of 1 when
   pre-exposed. The clamp isn't needed on D3D12 (step 4), and stays for other backends.
9. **Held.** Reading every object's material, the lights and the camera takes 0.22 to 0.24 ms a frame for
   1,001 objects in RelWithDebInfo, and 1.2 ms in Debug (`render_extract_reading`, added at step 7).
10. **Held.** `host_kits`.

### Times and counts
- S3 native-clang-debug went from 325 tests (C2) to 349. 24 are new:
  - The kit: 10 (`renderkit_*`, the two include scans among them).
  - The extractor: 3 (`render_extract_materials`, `_lights`, `_reading`).
  - The scene through `forgedcc::render`: 5 cases on WARP, plus the same 5 on hardware (`scene_*`).
  - `host_kits`.
  - The smoke test, one ctest, has 3 new cases.
- The scene tests take 1 to 2 s each.

### What was learned
- **Commands that make a block shouldn't remember their inputs.** coredcc's `invoke` fills what a call leaves out
  from the last call (`docs/debugging.md`).
- MSVC reports **warnings that clang-cl does not**. C4458 (a local hiding a member) broke CI's MSVC job for three steps.
  Building the changed targets with the `native-msvc` preset before a push catches it (`docs/debugging.md`).
- **Pre-exposure keeps the numbers small.** At EV100 15, 100 000 lux is 2.5 in the shader, so photometric units
  cost nothing in precision. A dark or blown-out picture gets a warning with an EV100 to try, which caught the
  dark defaults the pressure test predicted.
- **A file can't hold a box yet.** UberTopo's complex block doesn't serialize, and coredcc refuses to save a
  document that holds one. Step 6's save test leaves the boxes out.

### Different from the plan
- Material and the other blocks are plain structs in memory, with a bag only in the file (step 2). `fields.h`
  describes each value once, for the struct, the command's inputs and the payload (step 4).
- `cameraFrom: "scene"` with no usable camera fails the render and says why: there is nothing to draw from.
  `lightsFrom: "scene"` with no lights draws a black scene, as the plan says.
- The point lights weren't checked against `reference.cc` again; they are C2's and tested there.
- `forgedcc::newEmptyDocument` and `useFirstScene` are new, for loading from script.

### For forge-planner, from building it
In addition to §9:
- **Saving a forgedcc document needs `serialize` on UberTopo's complex block.** The strategy lists it for Track B,
  without a date. Until then, no document with geometry can be saved. That now matters more than any other gap
  on C3's side.
- **`render.lookAt` may belong in coredcc** as `core.object.lookAt`. It needs only an object's evaluated world
  frame and `applyDelta`. Every host's cameras and lights want it, and so do spot lights later.
- **coredcc's remembered inputs:** a command that makes a block wants its value inputs not remembered. coredcc
  could make that the default for a command with a block output (or say so in its command docs). Either change
  would save the next kit the bug (`docs/debugging.md`).
- When O3 makes inputs required, `render.lookAt`'s `target` and `render.material.assign`'s `target` can drop their
  own checks.

## 6. Claims this design depends on
1. A kit in its own static library and include root can register block types, attachment types, structs and
   commands with only coredcc's headers, and load into a Runtime with no forgedcc code.
2. `BlockWriter::bag` and `BlockReader::bag` round-trip a bag payload with an unknown entry kept.
3. An attachment can be put on an object block and on UberTopo's complex block, and its `OptStrong` ref keeps the
   material alive, empties on delete, comes back on undo, and is remapped on duplicate.
4. `core.property.set` undoes a write to a member of a kit's block with no kit code.
5. A block type whose struct has parent `coredcc.ObjectData` and no `Spatial` is accepted by `core.object.new`,
   and `evaluateScene` lists its object with `data` set and empty bounds.
6. `core.object.applyDelta` can aim an object as a sub-command of a kit command.
7. Commands with `CreatedBlocks` and redo slots can run `core.object.new` and `core.block.attachData` as
   sub-commands at the pin, and redo brings back the same ids.
8. The renderer's passes need two changes only: the main pass's clamp, and the post exposure of 1 when
   pre-exposed. Lights and the camera already arrive through the render world.
9. Reading materials, lights and the camera each frame costs well under a millisecond for 1,000 objects.
10. The host can make its root struct, its own registrations and the kits' root members inside kit scopes in an
    order that `ApiRegistry` accepts.

## 7. Not in this step
- Textures and images on materials, alpha, double-sidedness: with shading networks (C4) or later.
- Per-face materials: a list in the slot, after list values (strategy §6) and A3's slot ranges.
- Spot and area lights, light linking, rotating the environment.
- Depth of field, physical camera sensors, auto exposure (the warning of §3.2 only suggests a value).
- Viewport drawing and picking of lights and cameras: milestone 4.
- A command that makes a primitive: UberTopo's operators (Track B step 4).
- Animated values: strategy §6, milestone 6.

## 8. Questions for the owner
**Answered (owner, 2026-12-03): all four as recommended.** Neutral blocks below the host (strategy §16, open
decision 1, is decided; forge-planner told); the kit's id is `render`; photometric units; a material on the
object's slot, else the data block's.

1. **Strategy §16, open decision 1:** do materials, lights and cameras become neutral blocks below the host?
   The strategy recommends yes and C3 assumes it.
2. **The kit's id:** `render` (recommended; its structs read `render.Material`, `render.Light`) or another.
3. **Units:** photometric (recommended, §3.2): lux, candela, nits and EV100, as glTF and Unreal's lights use, at
   the price that a scene lit only by point lights or emission is dark at the default EV100 of 15 until the
   camera's exposure is lowered (the render warns and suggests a value). Or C2's relative units, where defaults
   always show something and each host converts with one scale.
4. **Where a material is assigned:** the object's slot, else the data block's (recommended, §3.4), or only one
   of the two.

## 9. For forge-planner
Nothing here blocks C3; each makes the kit better to use.
- **`attachments` on the datapath of `coredcc.Object`, `coredcc.Scene` and `coredcc.ObjectData`** (through
  `addAttachments`). Without it, `objects["Cube"].attachments["render.MaterialSlot"].material` isn't a path, so
  scripts and agents assign materials only through `render.material.assign`, an editor can't show the slot, and
  `setPointer`'s type check doesn't apply. With it on `coredcc.ObjectData`, every data type has it, UberTopo's
  included.
- **Unit families for light:** illuminance (lux), luminous intensity (candela), luminance (nits) and exposure
  (EV), so a property sheet shows and converts them as it does lengths.

## 10. Pressure test record
One test, 2026-12-03, by a fresh agent with the plan and the code at the pins, not the author's reasoning. It
read code and did the arithmetic; it built nothing.

### Survived
- Kits: `KitDef("render")` is valid; strict mode refuses only registrations outside a kit scope; `ubertopo_kit()`
  exists at the UberTopo pin.
- Bag payloads keep unknown entries. Caveat taken: unset entries aren't written, so C3 writes every entry.
- `OptStrong` refs: empty while the target isn't Live, skipped by delete cascades, marked by GC through
  attachments, remapped by duplicates.
- `core.property.set` undoes kit members with no kit code (a `ValueAccessor` per member is still needed).
- Light and camera blocks as object data without `Spatial`; `objects["Sun"].data.intensity` resolves.
- `core.object.applyDelta` is `RerunSafe`, so it runs as a sub-command of anything.
- Registration order: a collection's item struct needn't be registered first.
- Defaults: C3's material and camera defaults equal C2's; the cache compares `GpuObject` bytes. The exposure
  arithmetic (100 000 lux at EV100 15 ≈ 2.54) is right.

### Broke, and what changed
- **Commands that make blocks need redo slots** (`executor.cc:112-135`; `command.h:34-35`): v1's commands would
  have been refused, or redone under new ids. → §3.6: every command has undo and redo slots, `CreatedBlocks`,
  same ids on redo; claim 7 added.
- **`setPointer`'s type check never runs** for attachments that aren't on the datapath. → Commands check types
  and undo their ref writes themselves (§3.6).
- **Photometric values overflow the half-float target** (`formats.h:12`; exposure applied in post): a metal at
  roughness 0.5 under 100 000 lux reaches about 10⁵. → Pre-exposure on the CPU, post exposure 1, and a clamp in
  the main pass, which C2's own sun needs too (§3.2); step 4 tests a mirror-like metal.
- **The defaults rendered black:** a 1 000 lux sun at EV100 15 is 0.025; emission was off by a zero strength
  and a black color. → Intensities by kind from `newObject`, white emission off by strength, a warning for dark
  or blown-out pictures, and the trade-off put to the owner (§8, question 3).
- **The scale-zero camera case was wrong:** `TransformState::rotation` has no scale. → The camera's frame uses it
  (§3.5); the case is gone.
- **A configure check couldn't prove independence:** renderkit under `source/` would share forgedcc's include
  root. → Its own root, `kits/renderkit/include/`, and an include scan (§3.1).
- **Step 6's "boxes from commands alone"** isn't possible: UberTopo has no primitive command. → Boxes through
  `addBoxAt`; a primitive command is Track B's (§7).

### Added from what it found undefined
- Unassigned materials would be lost on save. → New materials are FakeUser (§3.3).
- A scene camera outside the scene has no evaluated matrix. → Required to be a member; `setCamera` refuses
  others; the extractor falls back (§3.6, §3.7).
- `SceneView`'s duplicate policy. → Copy (§3.5).
- `useSceneCamera` would have overridden an explicit `lookFrom`. → `cameraFrom` with `"auto"`, and `lookFrom`
  sets `"settings"` (§3.8).
- No sun, or no environment, among the scene's lights. → Sun intensity 0 and no shadow pass; a black
  environment; hidden lights don't count (§3.7).
- A hidden camera changing the render. → Hidden doesn't matter for the camera (§3.7).
- The environment image's path base, and a missing image. → Relative to the working directory; reported and
  drawn as the color (§3.5).
- "Nits" for an image environment and for emission, and the Unreal mapping. → Defined as the luminance of a
  value of 1; the Unreal host converts those two and the sun's axis (§3.2, §3.5).
- A bad value failing the whole frame. → The extractor clamps and reports (§3.7).
- Optional members don't exist at the pin; required inputs aren't enforced. → Getters return null; commands
  check their own inputs until O3 (§3.4, §3.6).
- `assign` on blocks that aren't objects or object data. → Refused (§3.6).
- Step 4 couldn't compare point lights with settings, which have none. → Checked in the extracted world and
  against `reference.cc` (§5).
- Light and camera objects counted as skipped. → Their own counts (§3.7).

### Still unverified
- The per-frame cost (claim 9), estimated from the code.
- Whether `Library::attach` with a filled `OptStrong` cell updates the relations cache without
  `noteRefsChanged`; the debug relations audit would show it in step 3.
- How NaN behaves on WARP and the RTX 5050; the clamp and step 4's test make it moot for overflow.
- Unreal's sky-light units in UE5, from memory.
