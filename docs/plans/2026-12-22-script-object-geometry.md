# Drawing script objects' own geometry

Open item 2 of `2026-12-22-open-items.md`, the drawing half. The owner asked for the plan on 2026-12-22. coredcc's half,
script-defined data block types, is coredcc-1's (forge-planner, 2026-12-22) and isn't needed here.

Draft 2, after the pressure test below.

## What happens now
- A script defines an object type with `defineObjectType`, and may give it `renderGeometry` (`version`, `fill`, and
  optionally `changes`). coredcc registers `RenderGeometry` on the object block itself (`bind/foreign_object.cc`).
- Such an object has no data block: its `read` sets `info.data` to null, so `ObjectEval::data` is null.
- The extractor asks `e.data` for its geometry (`extract.cc`, `geometryVersion(lib, e.data)`). A null handle has none,
  so the object is counted in `objectsSkipped` and never drawn.
- renderkit's commands refuse such objects. `render.material.assign` checks `canHoldMaterial` (`slot.cc`), which accepts
  only `coredcc.Object` and object data. `render.object.setCastShadows` accepts only `coredcc.Object`
  (`object_shadows.cc`).

## The change
- **The geometry's source.** An object that has a data block takes its geometry from that block. An object that has no
  data block but has `RenderGeometry` provides the geometry itself. Everything about geometry is keyed by the source:
  - `asked`, `meshes_`, `used`, the world's mesh ids, `data_` and `dataOf`, and `faceRef`;
  - `buildMesh`'s `activeAttribute` call;
  - and `warnUnreadable`'s grouping (`results[other.index].data == e.data`). Without that, every script object shares the
    null data handle and all of them are named in one warning.
  - `extract.h`'s "one per data block" comment says "one per geometry source".
- A script object's mesh is never shared. When coredcc-1's data block types land, they arrive as ordinary data blocks
  with `RenderGeometry` and take the existing path.
- **Materials:** `assignedMaterial(lib, object, e.data)` stays as it is. It reads the object's own slot first.
- **renderkit accepts script objects.** `canHoldMaterial`, the ObjectShadows check and `render.object.lookAt` also accept
  a block whose type's struct is a `coredcc.SceneObject` (`ApiRegistry::isA`). Script object types register under that
  struct. `lookAt` turns its object through `core.object.applyDelta`, which reaches the script's `writeChannels`.
- **Cameras stay as they are.** A camera's settings (projection, field of view, exposure) live in its data block, a
  `render.Camera`, and coredcc always gives a script object a null data block. Widening `render.scene.setCamera`'s type
  check would only move its refusal to "isn't a camera". A script object as a camera needs a design of its own, such as
  camera settings in an attachment.
- **UV sets:** `activeAttribute` on an object without active attributes gives `""`, so the bare `uv` is read. The TS sink
  writes the bare set as `uv`.
- **Hidden, isolate, frameOn, shadows, culling and the cut view** go by the object or by the world's meshes' bounds. Nothing
  in forgedcc reads the evaluator's `localBounds`.

## Errors from the script
- **`fill` throws:** the ObjectAdapter returns an Internal status. `GeometryBuffers::update` takes it, `readMesh` fails,
  and the mesh entry is marked failed against its version. That path exists for native blocks: `warnUnreadable` names
  the object and the message, the object goes into `unreadable_` and is skipped, and the frame goes on. It is not asked
  again until `version` changes.
- **`version` throws:** C++ gets 0.0 and the Runtime's sticky error. Today the next `buildMesh` takes that error and
  fails the whole frame with the script's message.
  - Around every `version()` call, for any source: if a sticky error is pending before the call, the frame is refused
    with it, as `buildMesh` does now. If one is pending after, it is taken and that object is skipped with a warning:
    "Object 'o1' wasn't drawn: its renderGeometry.version failed: <message>".
  - The object goes into `unreadable_`, so `hide`, `isolate` and `frameOn` still accept its name. The extractor remembers nothing else
    about the failure, so it calls `version` on that object again next frame.
- **A version that isn't a whole number from 1 to 2^53:** `GeometryBuffers::update` refuses it, so the object isn't read
  and is named in a warning. A NaN version never compares equal to the previous NaN, so the extractor reads that object's version again
  and warns about the object every frame. `rendering.md` documents this.
- A rebuild calls `version` twice, once in the extractor and once in `GeometryBuffers::update`, and `fill` once.

## Guards
- **A render from inside the script.** A script slot (`read`, `localBounds`, `version` or `fill`) that calls
  `forgedcc.render` or `renderSheet` would re-enter the scene evaluator or extractor mid-run, and
  `beginRenderCall` would reset the outer call's image state.
  - A process-wide count of renders running, raised by an RAII guard around the whole of `renderDocument` and
    `renderSheet`, and checked at their top before `beginRenderCall`. A render started while it is above zero
    returns a result whose status is FailedPrecondition: "A render can't start while a script gives an object's
    geometry for another render."
  - Sheets check it only at their entry point, so their own tiles aren't refused.
  - `compareRenders` reads two results only, so it isn't guarded.
  - coredcc has native `inForeignCall`, but it is per Runtime: it wouldn't see a render of another document, and it
    would also refuse renders from a command's exec. So forgedcc keeps its own count.
- **The document changed from inside the script.** coredcc already refuses every facade taking a Context inside an
  ObjectModel slot, as Busy, so a command in `fill` fails `fill`. forgedcc's own Host functions (such as `addBox`) aren't
  gated.
  - `Library::epoch()` is read before and after each `version` and `fill`. If it moved, the frame fails: "The script of
    object 'o1' changed the document while giving its geometry. renderGeometry must only read."
  - The epoch moves only in `Library::changed`, `changedUnnamed` and a GC sweep. Lazy renumbering and evaluator overrides
    happen outside these calls, so the check isn't fooled.

## Tests
- `tests/node/script_geometry.test.ts`, with the GPU, added to `suites` in `tests/node/run.mjs`. It defines a transform
  type and a type `test.tetra` whose `renderGeometry` gives a tetrahedron from a key's table, counting its calls.
  - **Drawn:** an object of the type covers the middle of the picture, `objectsSkipped` is 0, and its id is in the id
    output. Its face pixel is set, but `faceAt` gives `""` there: face paths come only from UberTopo.
  - **Its material:** `render.material.assign` to the object, then the pixels are red.
  - **Left out of shadows:** `render.object.setCastShadows` on it removes its shadow from a box beneath it.
  - **Turned:** `render.object.lookAt` turns it, its `writeChannels` gets the new rotation, and undo turns it back.
  - **Kept:** an unchanged second render calls `fill` zero times and `version` once. A new version calls `fill` once and
    `version` twice, and the picture changes.
  - **`fill` throws:** a warning names the object and the message. A box beside it is still drawn, and `fill` is called
    again only after `version` changes.
  - **`version` throws:** a warning, the box still drawn, and `hide` of the object is accepted. The next render draws it
    once `version` stops throwing.
  - **A render inside `fill`:** the inner result's status is FailedPrecondition with the guard's text. The script then
    throws, and the outer frame warns about the object. Also a render inside `read`, which is refused the same way.
  - **`addBox` inside `fill`:** the frame fails with the epoch guard's message, and the next frame without it draws.
  - **A command inside `fill`:** refused as Busy, so `fill` fails and the frame warns about the object.
  - **Two objects of the type:** they draw separately, with separate fills and separate warnings.
- `tests/renderkit/`: material assignment, `setCastShadows` and `lookAt` accept a script object type's object, in the bare runtime.
- The extractor's existing tests, `test_extract_uvs`, the cut view's and the script suites run unchanged.

## Docs
- `rendering.md`: a section on script object types: what `version` must promise, errors, and the two guards.
- `tasklist.md`: a C5 row. `index.md` gets the plan.

## Not in it
- `renderGeometry.changes`: nothing in the extractor reads changes yet, for any block.
- Face paths for `faceAt` on script objects. They would need a way for a script to name its faces.
- Script objects as cameras: their settings need a block or attachment to live in.
- Script data block types (coredcc-1's half).

## Pressure test (2026-12-22, a fresh subagent given the plan and the code)
- **Held:**
  - script objects have no data block, and RenderGeometry is on the object;
  - their EvalStatus is Ok;
  - handles never collide, since a reused slot gets a new generation;
  - `assignedMaterial` reads the object's slot first;
  - an object without active attributes reads `uv`;
  - framing, shadows and culling use the meshes' bounds;
  - a throw in `fill` takes the existing failed-read path;
  - the epoch moves only on real changes;
  - tests can define object types on a Host's Runtime.
- **Broke, and how the plan changed:**
  - **renderkit refuses script objects** for materials and shadows. It now accepts the `coredcc.SceneObject` struct.
  - **`faceAt` gives `""`**, because face paths come from UberTopo only. The test checks that, and face paths are out of
    scope.
  - **The keyed-by-data list was short:** `data_`, `buildMesh`'s `activeAttribute` and the warning's grouping, which
    would have merged every script object. All now use the source.
  - **`version`'s throw** returns 0.0, and `buildMesh` already takes the sticky error and fails the frame. The plan now
    checks before and after every call, puts the object in `unreadable_` so `hide` still works, and counts two `version`
    calls per rebuild.
  - **The re-entry guard** only around `extract` missed `evaluateScene`, which calls `read`, and `beginRenderCall`. It now
    spans the whole of `renderDocument` and `renderSheet`. `compareRenders` needs none.
  - **A render inside `fill`** returns a failed status; it doesn't throw. The test checks the status.
  - **Commands inside slots** are already refused by coredcc as Busy, so the epoch guard's test uses `addBox`.
  - **The `inSlot` remark** was wrong: native `inForeignCall` exists, but it is per Runtime, so the count stays.

## Outcome (2026-12-22, branch `script-object-geometry`)
- **Built as planned,** on coredcc `868c6cf`: `extract.cc` (the source, the sticky error around `version`, the epoch
  check), `host/render/frame.h` and `document.cc` (`RenderCall`, also held by `sheet.cc`), and renderkit's
  `isSceneObject` (`blocks.cc`) in `slot.cc`, `object_shadows.cc` and `look_at.cc`. The guide's "Objects of a script's
  type" says what a script may do.
- **Different from the plan:**
  - The three renderkit commands are tested in `script_geometry.test.ts`, not in `tests/renderkit/`. A bare Runtime in C++
    can't define a script's object type without coredcc's script layer.
  - A script's types must be defined inside `defineKit`, since the host refuses registrations outside a kit.
  - The look-at command is `render.lookAt`.
  - The face pixel isn't checked. The test writes no `face` attribute, and `faceAt` gives `""` either way.
- **A finding about the shadow test:** hiding an object brightens more ground pixels than leaving it out of shadows does,
  because the blended pixels along its outline still hold some of it. A native box in the same place gives 23 against 33,
  and the script's object 16 against 23. So the test asks for at least 55% of the hidden count, and the native box agrees.
- **After the rebase onto master (2026-12-23, coredcc `e4f03c5`, UberTopo `9690290`):**
  - Master put coredcc's `script::hostGate` in front of forgedcc's renders and edits. It sees the whole stack of script
    calls, so a render from `read` inside a command such as `render.lookAt` is refused too, which `RenderCall` alone
    let through.
  - `RenderCall` and the epoch check stay behind the gate. coredcc leaves a render from a slot that runs during another
    render to the host, and the epoch check catches a change through a function that isn't gated. No script reaches
    either today: forgedcc's functions that edit are all gated.
  - The guard case in `script_geometry.test.ts` expects the gate's messages, and the guide says so.
- **coredcc's script data types weren't built.** Their plan was retired (coredcc `cc1ed79`); `docs/render-geometry.md`
  there records the design. So there are no shared script data blocks to probe or skip one by one, and nothing follows
  this plan.
- **Tests run after the rebase** (clang, RelWithDebInfo): `script_geometry.test.ts` 4 of 4, `render_extract` 15 of 15,
  `renderkit` 19 of 19, `read_mesh` 4 of 4, `scene_shadows` 2 of 2. The rest of `forgedcc_smoke` wasn't run.
- **Tests run before the rebase** (clang, RelWithDebInfo):
  - `forgedcc_smoke`, all suites: 24 of 24, including the 4 new cases.
  - `renderkit`: 19 of 19. `render_extract`: 15 of 15. `read_mesh`: 4 of 4. `scene_shadows`: 2 of 2.
  - Not run: the full suite, the cut view's, and MSVC (CI covers them).
