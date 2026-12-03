# C3: neutral material, light and camera blocks (2026-12-03)

Status: draft, not pressure-tested. Strategy §4, §6, §14 Track C step 3.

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
From a survey of coredcc at the pin `82c9899` (file references are coredcc's `source/coredcc/`):
- **Block types** are registered by a kit with a `BlockProvider` and `BlockTypeInfo` (`lib/registry.h:95-135`).
  There is no generic property-bag block type; `testapp/items.cc` is the model, and `tests/lib/doc_fixture.h`
  keeps its payload in a `PropertyBag` written with `BlockWriter::bag` (`lib/block_io.h:83-85`), which keeps
  unknown entries.
- **Object data** is any block type whose struct has the parent `coredcc.ObjectData` (`scene/object.h:59-61`);
  `core.object.new` checks only that. An object places its data with `ObjectEval::dataWorld()`.
- **Attachments** can be put on any block (`lib/library.h:271-306`; undoable through `core.block.attach` and
  `attachUndo`). Their refs are first-class: the library lists them, GC marks through them, files save them.
  But **`coredcc.Object`, `coredcc.Scene` and `coredcc.ObjectData` don't expose `attachments`** on the datapath;
  only a test struct calls `addAttachments` (`api/attachments.h:7-12`).
- **Ref kinds:** `OptStrong` reads empty while its target is deleted, comes back on undo, and keeps the target
  from GC (`lib/block.h:73-83`).
- **No camera, light or material** exists in coredcc. `coredcc.Scene` has no active camera and no environment.
- **Units** are only `None, Length, Angle, Time, Mass, Factor` (`props/units.h:20`): nothing photometric.
- **Change notification:** no per-block version; every `setValue` posts to the ChangeBus.
- **Root collections** (`materials[...]`) are added by the host to its root struct; a kit exports a helper the
  host calls before registering the root (`drive/driver_list.h:92`, `addDriverGraphsMember`).
- **Rotations** change through coredcc's transform deltas (`scene/apply_delta.cc`), so aiming an object is a
  Rotate delta, run as a sub-command.
- **forgedcc's renderer** has `RenderMaterial` (base color, metallic, roughness, emission), one `SunLight`, up to
  16 `PointLight`s, one `Environment` (constant or an equirectangular image) and a `RenderCamera`
  (`render/world.h`). Material values go into each object's 176-byte `GpuObject`, and the cache writes only the
  objects whose bytes changed, so a material edit costs those objects' bytes.
- **The host doesn't load kits yet** ("For the next coredcc pin" in `docs/tasklist.md`): it registers
  UberTopo through `register_complex`, not `ubertopo_kit()`, and isn't strict.

## 3. Design

### 3.1 The kit
- **Its own code, which needs only coredcc:** `source/renderkit/` (namespace `renderkit`), a static library
  `forgedcc_renderkit` that links coredcc and nothing of forgedcc. A configure-time check fails if it names a
  forgedcc target, and a test loads it into a bare coredcc `Runtime` with no forgedcc host (§5, step 2).
- **Kit id `render`** (an owner question, §8): `KitDef("render").version(1)`, with a UI name and description
  that follow the strategy's §12 "Visual design" writing rules. It needs no host feature.
- **What it registers:** the client `render`; the block types `render.Material`, `render.Light`,
  `render.Camera`; the attachment types `render.MaterialSlot` and `render.SceneView`; their structs; the
  commands of §3.6.
- **What it exports for a host:** `renderkit::kit()`, `renderkit::addRootMembers(ApiStruct &root)` (the
  collections `materials`, `lights`, `cameras`), and C++ readers for a renderer (§3.7).

### 3.2 Units (an owner question, §8)
Recommended: photometric, as glTF's `KHR_lights_punctual` and Unreal use, so a file means the same in both.
- A sun's intensity is illuminance in lux; a point light's is luminous intensity in candela; an environment's
  and an emissive surface's are luminance in nits (cd/m²).
- A camera's exposure is EV100. The renderer multiplies radiance by `1 / (1.2 · 2^EV100)` (the saturation-based
  exposure of Lagarde and de Rousiers, "Moving Frostbite to PBR", 2014) before tone mapping. A sun of
  100 000 lux at EV100 15 gives `100000 / (1.2 · 32768) ≈ 2.54`, close to C2's default sun of 3.0.
- coredcc has no unit family for these, so the properties are plain floats whose UI name and description say
  the unit ("Intensity (lux)"). A request for unit families is in §9.
- `RenderSettings`' own lights keep C2's relative units with `exposure` as a plain multiplier, so existing
  scripts draw as before (§3.8).

### 3.3 Material
`render.Material`, a block. The metallic-roughness core that glTF, Unreal and C2's renderer share:

| Member | Kind | Default | Range |
|---|---|---|---|
| `baseColor` | vec3, `Color`, linear | 0.8, 0.8, 0.8 | 0 to 1 |
| `metallic` | float, `Factor` | 0 | 0 to 1 |
| `roughness` | float, `Factor`, perceptual | 0.5 | 0 to 1 |
| `emission` | vec3, `Color`, linear | 0, 0, 0 | 0 to 1 |
| `emissionStrength` | float, nits | 0 | 0 and up |

- No alpha, no textures, no double-sidedness: C2's renderer draws none of them, and a value nobody draws is a
  trap for an agent. They come as new members later; a file keeps entries it doesn't know.
- The payload is a `PropertyBag` written with `BlockWriter::bag`, `payloadVersion` 1. Writes go through
  `core.property.set`, so every edit is undoable with no kit code.
- `duplicate` copies the bag.

### 3.4 Where a material is assigned
`render.MaterialSlot`, an attachment with one member, `material`: an `OptStrong` pointer to a `render.Material`,
**Optional** (empty means "no material here").
- **It may be on the object or on its data block.** The renderer takes the object's slot if it has one with a
  material, else the data block's, else the default material (C3's defaults above, which equal C2's fixed one).
  - The data block's slot is what glTF and Unreal's static meshes do: every object that uses the mesh shares
    it. The object's slot is Unreal's per-component override, and Blender's "link to object".
  - Putting it on the data block needs nothing from the data's kit, since attachments go on any block.
- **One material per slot attachment in C3.** Per-face materials become a list of materials in the same
  attachment, with index ranges per slot from the render-geometry capability (A3 §7), when the list values of
  strategy §6 exist. The attachment's payload version moves then; a file from C3 reads as a list of one.
- `onDuplicate = Copy`, so a duplicated object keeps its material.
- **Empty, deleted or not a material:** a slot whose material was deleted reads empty (`OptStrong`) and the
  renderer goes on to the next place. Pointer writes are checked against `render.Material` by `setPointer`.

### 3.5 Light and camera
Both are object data (struct parent `coredcc.ObjectData`), so an object's transform places them, as Blender,
glTF and Unreal do. Neither has geometry or `Spatial` in C3; picking them in a viewport is milestone 4's.

**`render.Light`:**

| Member | Kind | Default | Notes |
|---|---|---|---|
| `kind` | enum `sun`, `point`, `environment` | `point` | |
| `color` | vec3, `Color`, linear | 1, 1, 1 | 0 to 1 |
| `intensity` | float | 1000 | lux for `sun`, candela for `point`, nits for `environment`; 0 and up |
| `castShadows` | bool | true | `sun` only in C2's renderer |
| `image` | string, a file path | "" | `environment` only: an equirectangular `.hdr`; empty is a constant color |

- A `sun` shines along its object's −z; a `point` sits at its object's origin; an `environment` ignores its
  object's transform (rotating the environment is later).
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

- It looks down its object's −z with +y up, as glTF's camera does. The renderer drops the object's scale.
- The picture's aspect comes from the render's width and height. The field of view is vertical, as glTF's
  `yfov` is; Unreal's is horizontal and its host converts.

**The scene's camera:** `render.SceneView`, an attachment on the scene block with one member, `camera`: an
`OptStrong` pointer to an object, **Optional**. A camera object made when the scene has none becomes it.

### 3.6 Commands
Each is undoable as one step. Names, UI names, descriptions and errors follow §12's writing rules. Inputs are
required unless they have an explicit default or are Optional, as coredcc's optional-properties plan requires.

| Command | Inputs | Output | What it does |
|---|---|---|---|
| `render.material.new` | `name` (default "Material"), then any of §3.3's members (each defaulted) | `material` | Makes a material block |
| `render.material.assign` | `target` (required: an object or a data block), `material` (Optional) | — | Puts `material` in `target`'s slot, attaching one if needed; an empty `material` empties the slot |
| `render.light.newObject` | `name` (default "Light"), `kind` (default `point`), `location` (default 0, 0, 0) | `object` | Makes a light block and an object for it, through `core.object.new` |
| `render.camera.newObject` | `name` (default "Camera"), `location` (default 0, 0, 0) | `object` | Makes a camera block and an object for it; it becomes the scene's camera if the scene has none |
| `render.scene.setCamera` | `camera` (Optional: an object whose data is a camera) | — | Sets or empties the scene's camera |
| `render.lookAt` | `object` (required), `target` (required, a point) | — | Turns `object` so its −z points at `target`, with +z up where it can be; a Rotate delta |

- Outputs are written last, after the edits they describe (the optional-properties plan's rule for outputs).
- Errors say what went wrong and what to do: "'Cube' isn't a camera. Choose an object whose data is a camera."

### 3.7 What the renderer reads
forgedcc's extractor (C2's `render/extract/`) gains a pass over the evaluated scene, each frame:
- **Materials:** for each drawn object, the slot rule of §3.4, through `renderkit::materialOf(lib, object, data)`.
  It reads five values; the cache's byte comparison of `GpuObject` already decides what to write.
- **Lights:** every visible member whose data is a `render.Light`.
  - The renderer draws one sun: the brightest visible `sun`. Others are reported ("Only one sun is drawn; 'Sun.001'
    was left out.").
  - The first 16 `point` lights in scene order; the rest are reported.
  - One `environment`, the first; others reported. A missing or unreadable image is reported and drawn as its
    color.
- **Camera:** the scene's `render.SceneView` camera, if set, Live and visible. Its object's world matrix without
  scale, and its block's values. A near clip at or beyond the far clip is reported, and the frame uses C2's
  defaults for them.
- No versions are kept: reading these values each frame costs less than comparing versions would save, and the
  renderer already writes only bytes that changed. The environment image is read again only when its path
  changes (as C2 does now).

### 3.8 `forgedcc::render` and its settings
- **The camera:** the scene's camera when it has one and `RenderSettings.useSceneCamera` is true (the default);
  otherwise the settings' camera, framed or given, as in C2.
- **The lights:** the scene's lights when it has any and `useSceneLights` is true (the default); otherwise the
  settings' sun and environment, in C2's relative units.
- **Exposure:** with the scene's lights, EV100 from the scene's camera, or from `RenderSettings.ev100` (default
  15) when the settings give the camera. With the settings' lights, `exposure` as in C2.
- The result says which was used (`cameraFrom`, `lightsFrom`: "scene" or "settings"), so a script can tell.
- C2's tests and smoke test have no light or camera blocks, so they draw as before.

## 4. Edge cases
- **A material deleted while assigned:** the slot reads empty, and the next place in §3.4's order is used; undo
  brings it back.
- **A light or camera object hidden:** not drawn, not used. A hidden scene camera falls back as if unset, with a
  warning.
- **The scene camera's object no longer holds a camera** (its data was changed): reported, and the fallback is
  used.
- **A material on a data block shared by objects with different object slots:** each object resolves alone.
- **A light with intensity 0:** drawn as no light; not an error.
- **An object scaled to zero** as the camera: its matrix has no rotation to keep; reported, fallback camera.
- **Loading a file whose kit isn't loaded:** coredcc keeps the blocks as placeholders (strategy §6); that is
  coredcc's, not C3's.
- **The Unreal host:** reads the same members. Nothing in the kit refers to forgedcc's renderer.

## 5. Steps
Each ends with its tests passing on WARP and the RTX 5050 locally and on CI, committed and pushed.

| Step | Work | Proof |
|---|---|---|
| 1 | The host loads kits: forgedcc's own registrations become kit `forgedcc`; UberTopo loads through `ubertopo_kit()`; `forEachUnowned` is empty; `setStrict()` | `apiCatalog` lists kits `forgedcc` and `ubertopo`; a registration outside a kit is refused; S3 run unchanged |
| 2 | `source/renderkit/`: the kit, `render.Material`, its struct, `materials` root member, `render.material.new` | In a bare coredcc Runtime (no forgedcc): make, edit, undo, redo, save, load, with an unknown entry kept; the configure check refuses a forgedcc link |
| 3 | `render.MaterialSlot`, `render.material.assign`; the extractor's slot rule | Two boxes, one red and one metal, rendered; object slot beats data slot beats default; editing a color writes only that object's bytes (C2's counted rules); delete and undo of an assigned material |
| 4 | `render.Light`, `render.light.newObject`, `render.lookAt`; the extractor's lights; `useSceneLights`, `ev100`; photometric exposure | The same picture from scene lights and from equal settings lights, converted, within C2's reference tolerances; one sun of two reported; 17 points, one reported |
| 5 | `render.Camera`, `render.SceneView`, `render.camera.newObject`, `render.scene.setCamera`; `useSceneCamera` | The same picture from a scene camera and from `lookFrom` with the same eye and target; a deleted camera falls back with a warning; the result names the source |
| 6 | Scripts: the smoke test builds a scene from commands alone (boxes, materials, a sun, an environment, a camera), renders, saves and loads | Under Node, the PNG matches its rendering before the save; the catalog's names and descriptions reviewed against §12's writing rules |
| 7 | Outcome: times, what was learned; strategy notes for forge-planner | — |

## 6. Claims this design depends on
1. A kit in its own static library can register block types, attachment types, structs and commands with only
   coredcc's headers, and load into a Runtime with no forgedcc code.
2. `BlockWriter::bag` and `BlockReader::bag` round-trip a bag payload with an unknown entry kept, at `82c9899`.
3. An attachment can be put on an object block and on UberTopo's complex block, and its `OptStrong` ref keeps the
   material alive, empties on delete, and comes back on undo.
4. `core.property.set` undoes a write to a member of a kit's block with no kit code.
5. A block type whose struct has parent `coredcc.ObjectData` and no `Spatial` is accepted by `core.object.new`,
   and `evaluateScene` lists its object with `data` set and empty bounds.
6. A Rotate delta through coredcc's delta command can aim an object, as one undo step.
7. The renderer's existing pass structure needs no change: lights and the camera already arrive through the
   render world.
8. Reading materials, lights and the camera each frame costs well under a millisecond for 1,000 objects.
9. The host can make its root struct, its own registrations and the kits' root members inside kit scopes in an
   order that `ApiRegistry` accepts.

## 7. Not in this step
- Textures and images on materials, alpha, double-sidedness: with shading networks (C4) or later.
- Per-face materials: a list in the slot, after list values (strategy §6) and A3's slot ranges.
- Spot and area lights, light linking, rotating the environment.
- Depth of field, physical camera sensors, auto exposure.
- Viewport drawing and picking of lights and cameras: milestone 4.
- Animated values: strategy §6, milestone 6.

## 8. Questions for the owner
1. **Strategy §16, open decision 1:** do materials, lights and cameras become neutral blocks below the host?
   The strategy recommends yes and C3 assumes it.
2. **The kit's id:** `render` (recommended; its structs read `render.Material`, `render.Light`) or another.
3. **Units:** photometric, lux, candela, nits and EV100 (recommended, §3.2), or C2's relative units.
4. **Where a material is assigned:** the object's slot, else the data block's (recommended, §3.4), or only one
   of the two.

## 9. For forge-planner
Nothing here blocks C3; each makes the kit better to use.
- **`attachments` on the datapath of `coredcc.Object`, `coredcc.Scene` and `coredcc.ObjectData`** (through
  `addAttachments`). Without it, `objects["Cube"].attachments["render.MaterialSlot"].material` isn't a path, so
  scripts and agents assign materials only through `render.material.assign`, and an editor can't show the slot.
  With it on `coredcc.ObjectData`, every data type has it, UberTopo's included.
- **Unit families for light:** illuminance (lux), luminous intensity (candela), luminance (nits) and exposure
  (EV), so a property sheet shows and converts them as it does lengths.

## 10. Pressure test record
Not yet run.
