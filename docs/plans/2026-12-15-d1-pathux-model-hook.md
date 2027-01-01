# D1: a model hook, drag signals and unit text in path.ux

- **Strategy:** §12 and §14, Track D step 1. The owner approved starting it on 2026-12-15.
- **State:** pressure-tested on 2026-12-15 and revised (v2, "Pressure test" below). Steps 1 to 5 are done
  ("Results" below). [path-controller#4](https://github.com/joeedh/path-controller/pull/4) (`d22ba79`) and
  [path.ux#29](https://github.com/joeedh/path.ux/pull/29) (`8d07f8bd`) are merged (2026-12-16). Numbers are in the
  scene's units since coredcc `3253206` ("The scene's units" below), which also needs [path.ux#30](https://github.com/joeedh/path.ux/pull/30) (merged as `168629cc`).
- **Where the code goes:** path.ux, and its submodule path-controller. forgedcc gets this plan and a spike.
- **Read at:** path.ux `18758e5a`, path-controller `801acab`, coredcc `02042d8`.

## Goal
path.ux widgets edit a native document (coredcc) through a supported interface:
- a host plugs its model into a `DataAPI` under a path prefix, without replacing methods of the instance;
- one slider drag (or one typed value) makes one undo record in that model, and Escape takes a drag back;
- numbers are shown and typed in the model's own unit text ("2 cm").

A `DataAPI` with no model plugged in behaves exactly as it does today.

## What exists already
- **P6b step 11** wrapped `resolvePath`, `getValue`, `setValue` and `getDescription` on faberforge's `DataAPI`
  instance, and built `ResolvePathResult` with casts (`sheet.ts` in `webgl-app-framework-coredcc-spike`).
- **Slider drag signals are on path.ux master.** `cf153444` (2026-12-02) added `InteractiveModel`: an optional
  `beginInteractive(ctx, path)` before a drag's first write, and `endInteractive(ctx, token, cancelled)` after its
  last. `NumSlider` and `NumSliderSimpleBase` call them. The strategy's §12 still lists this as missing.
- **The signals don't reach vector components.** `VectorPanel`'s sliders have no `datapath` attribute. They write
  through the panel from `on_change`, and `beginPathInteractive` returns early when there is no path. Location,
  rotation and scale are all drawn this way.
- No code yet passes **the signals** on to a model. `beginPathInteractive` looks for the hooks on `ctx.api` itself, and
  `DataAPI` has none.
- **Undo runs:** path.ux folds consecutive writes of one user action by a run id (`runId` in
  `ui_base_datapath.ts`), which only `DataPathSetOp` receives.
- **Number text** is made and read by `units.buildString` and `units.parseValue` at each widget.

## Design

### 1. Mounting a model (path-controller)
New file `controller/path_model.ts`; `DataAPI` gets thin overrides (`controller.ts` is already over the size limit).

```ts
/** What a model says of one path. */
export interface ModelPathInfo {
  /** May be kept and returned again, but widgets may call `setValue` on it. */
  prop: ToolProperty
  /** The path's last selector: a component as a number, an enum's or flag's key as a string. */
  subkey?: string | number
}

/** A data model outside the DataAPI's structs. Paths are its own, without the mount's prefix. */
export interface PathModel<CTX> {
  /** Undefined, or a thrown DataPathError that says why, when there is no such path. */
  describe(ctx: CTX, path: string): ModelPathInfo | undefined
  getValue(ctx: CTX, path: string): unknown
  /** One undoable write. Writes with the same `run` are one user action. Copies `value`, which the widget
   * keeps. Clamps to its own range. Throws to refuse. */
  setValue(ctx: CTX, path: string, value: unknown, run?: string): void
  beginInteractive?(ctx: CTX, path: string): unknown
  endInteractive?(ctx: CTX, token: unknown, cancelled: boolean): void
  /** `value`, which may not be written yet, as the text a user sees. `exact` keeps every digit, for the
   * clipboard. Undefined: path.ux formats it. */
  formatNumber?(ctx: CTX, path: string, value: number, opts?: {exact?: boolean}): string | undefined
  /** The number that typed text means. Undefined: path.ux parses it. NaN: it isn't one. */
  parseNumber?(ctx: CTX, path: string, text: string): number | undefined
}

class DataAPI {
  /** Paths `prefix` and `prefix.…` go to `model`. Returns the function that takes it out again. */
  mountModel(prefix: string, model: PathModel<CTX>): () => void
  /** The model that answers `path`, and the path as that model knows it. */
  modelOf(path: string): {model: PathModel<CTX>; path: string} | undefined
}
```

- **The prefix** is one identifier. `mountModel` throws if it is mounted already or names a member of the root
  struct.
- **`resolvePath`** builds the `ResolvePathResult` from `describe`, so a model never makes a `DataPath` or a
  `DataStruct`. A thrown `DataPathError` becomes `lastResolveError`, as for other paths.
  - `value` is read from the model only when something asks for it. If that read throws, it is undefined.
  - A property without a `uiname` gets one from the path's last name, since path labels need it.
- **`getValue`** goes straight to the model, without `describe`.
- **`setValue`** goes to the model, then calls `notifyPathChange` with the full path.
  - Anything the model throws comes out as a `DataPathError`, which widgets treat as a refusal. An error of another
    kind (coredcc's `ScriptError`) is kept as its `cause`.
  - `false` written to an enum key does nothing and doesn't reach the model. A row of enum buttons sends it for the
    button that goes off, and coredcc refuses it.
- **`getDescription` and `validPath`** work unchanged on top of those.
- All of these strip **a leading `/`**. The bare prefix is the model's path `""`.
- **A `rootStruct` argument skips the mounts.** Mass-set filters pass an object as the context and a path relative
  to it.
- **Selectors:** the model gets `location[0]` with a number, and `order[XYZ]` or `flags[KEY]` with a truth value.
  That is what coredcc's `set` takes.
- **Mounting and unmounting** call `notifyPathChange()`, so watchers resolve again and widgets on a removed model
  disable.
- **Changes made outside the widgets:** the host calls `api.notifyChange(prefix + "." + path)`, from coredcc's
  `PathReader`. If a path's description changed, or the scene's units did, the host rebuilds the widgets, as the
  spike did.
- **Mounted paths aren't polled,** unless a widget sets `pollDataPath` to true. The host notifies every change, and
  polling would cost about 0.1 ms per slider per update (measured).

### 2. Undo belongs to the model
- `setPathValue` and `setPathValueUndo` push no `DataPathSetOp` for a mounted path, whatever `useDataPathUndo`
  says. They call the model's `setValue` with the run id. The spike had to turn `useDataPathUndo` off on each widget.
- **The run covers what has no drag signal:** typing into a realtime number field and the color picker. An adapter
  maps each new run to a `beginGesture` id and passes that to `set`. A held arrow key stays one step per repeat, as it
  is on path.ux's toolstack.
- **Clicking back into a field while typing** continues the run. `headRunId` finds the last run in the toolstack
  today, so for a mounted path it uses the last run written to that model. A run that outlives an undo is harmless:
  coredcc folds a gesture only into the record at its history's head.
- **A write that changes nothing is skipped,** compared component by component with the model's value. A press and
  release on a vector slider would otherwise leave a record.
- **A vector longer than the model's is cut to its length.** A color button writes four components to a three
  component color, and coredcc refuses that.
- **Opening a color button's popup writes nothing** on a mounted path. Today it writes the color back, with rounding
  noise.
- **`mass_set_path` is ignored** for a mounted path, and the widget's own value is written.
- A refused write puts the model's value back into the widget (`refreshRefused`), as for read-only paths.
- Joining the model's history with a toolstack's Ctrl+Z is the host's work (the facade in §12), not this plan's.

### 3. Drag signals
- `beginPathInteractive` asks `ctx.api.modelOf` for the path first and calls that model's hooks. For any other path
  it looks on `ctx.api`, as now. `DataAPI` itself gets no such methods, so a host that assigned them is unaffected.
- The widget keeps the model, so a drag ends on the model it began on.
- **After a cancelled end** the owner calls `refreshPathWatches`, which shows the model's value even if no change was
  seen. Without it, a uniform slider dragged to 0 and cancelled left the panel at zero.
- **If `beginInteractive` throws,** the drag goes on with ordinary writes, which share a run.
- A slider's `cancel` pops **its modal** and ends the drag in a `finally`, so the modal closes in every case.
- **A press on a slider's arrow** begins the drag before the arrow's write, and the release ends it. Otherwise an
  arrow press that becomes a drag is two records, and Escape keeps the first.
- **A slider removed during a drag** closes its modal as well as ending the drag, when the model was told of the
  drag. A `VectorPanel` rebuild removes its sliders, and the modal went on writing.
- **`pathOwner`:** a new field on `UIBase`, `{widget, sub?}`, names the widget that writes for this one.
  `beginPathInteractive` uses the widget's own `datapath` if it has one, else it follows `pathOwner`.
  - `VectorPanel` sets it on its sliders with `sub` `"[0]"`, `"[1]"` and so on. The uniform slider gets `"[0]"`, for its text.
  - `SliderWithTextbox` sets it on its inner slider and text box with an empty `sub`.
  - The lookup repeats until it finds a `datapath`, and joins the `sub`s: inner slider, `SliderWithTextbox`, panel.
  - The drag begins on the owner's path (`location`), since that is what the panel writes.
- This change leaves out **the color picker**. The picker already records a drag as one record through the run. Escape there commits today, and changing that
  is a separate decision for path.ux.

### 4. Unit text
- `pathNumberText` and `parsePathNumber`, in a new `scripts/core/base/ui_base_number_text.ts`, ask the model and
  fall back to `units`. The path they use is the widget's own, or its owner's path plus `sub`.
- **Callers changed:** `NumSlider` (label, the text box it swaps in, copy, paste), `SliderWithTextbox` (its text and what
  is typed), `TextBox` (its text and what is typed), and the path label in `ui.ts`, which
  also formats a vector's component.
- **What stays with path.ux:** integers shown in another radix, and `editAsBaseUnit`, which is ignored for
  text the model handles.
- `units.isNumber` doesn't gate text that the model parses: the model decides what is a number.
- **No rounding for such paths.** `writePlaces` returns undefined when the model formats the path's numbers. It would
  round in path.ux's units, so 0.0125 m shown as "1.25 cm" would become 0.01 m.
- **Text that wasn't edited isn't applied.** Leaving a field writes only if its text changed since the focus, and
  Escape restores the starting number, not its text. Otherwise 0.0123456 m, shown as "1.235 cm", becomes 0.01235 m when
  the field is only visited. This applies to text the model makes; other fields stay as they are.
- **Copy** uses `formatNumber` with `exact`, so that pasting reads the same unit back.
- **Labels are cached** on the widget by path, value and structure generation, because `_genLabel` runs on every
  update and redraw and the call crosses N-API.

### How coredcc fits it
The adapter belongs to forgedcc's shell (milestone 4). The spike (step 5) has a first version.

| PathModel | coredcc TS |
|---|---|
| `describe` | `meta`, turned into a `ToolProperty`; cached until `metaChanged` |
| `getValue` | `get` |
| `setValue` | `set(ctx, path, value, gesture)`, one `beginGesture` per run; `writeInteractive` during a drag |
| `beginInteractive` | on a complex: `beginInteractive('ubertopo.complex.drag', {block})`; elsewhere a new gesture |
| `endInteractive` | `commitInteractive`, or `cancelInteractive` if cancelled or nothing was written; for a gesture, nothing or `cancelGesture` |
| `formatNumber` | `formatAs(ctx, path, value)`; for `exact`, `formatUnit(value, meta)` with 15 places |
| `parseNumber` | `parse(ctx, path, text)` |

- **The complex's block** comes from `meta(path).canonical`, which starts with `@block(type, id)`.
- **An undo during a complex drag** cancels the command, and later writes and the commit are refused. The adapter then
  marks the drag dead, refuses its other writes and ignores its end.
- **A refused tick is normal:** moving one vertex of a box is refused with `NonPlanarFace`.
- **Kinds that `Container.prop` can't draw** (lists, bytes, pointers) come from `describe` as a read-only string.

## Not in this plan
- **Editing several objects at once** on a mounted path (`mass_set_path`). It needs its own design.
- **Rich text, list boxes and the uxadapter** on a mounted path. They need a `DataList` or their own undo step.
- **A path.ux submodule in forgedcc.** Nothing in forgedcc builds against path.ux until the window.
- **Generated path types** for a mounted model. `KnownDataPath` accepts any string.

## Steps
1. **path-controller:** `path_model.ts`, the `DataAPI` overrides, exports. PR to `joeedh/path-controller`.
   - Done: path-controller `bdabd57`, path.ux `96585d69` (the gitlink and the tests).
     The types are exported in path-controller `3e9167c` and path.ux `f8a3175a`.
2. **path.ux, writes and drags:** runs to the model, no `DataPathSetOp`, `pathOwner`, `VectorPanel`, the modal fixes.
   - Done: path.ux `de0aa9f6`.
3. **path.ux, number text:** the two functions and their callers.
   - Done: path.ux `d40f4324`.
4. **path.ux documentation:** a "Mounting a model" section in `documentation/controller.md`. PR to
   `joeedh/path.ux`; it names the path-controller PR, which merges first, and its gitlink moves to the merged commit
   after that.
   - Written: path.ux `28654484`. The gitlink points at path-controller's merged `d22ba79`.
5. **Spike in forgedcc,** `spikes/d1-pathux/`: an adapter over a real `forgedcc.node`, driving path.ux's own
   widgets under Node (happy-dom). It records what one drag, one typed value and one Escape leave in coredcc's history, and times
   `describe`, `getValue` and `formatNumber`.
   - Done: `adapter.ts`, `spike.ts`, and `run.mjs`, which bundles and runs them.

### Tests (path.ux, vitest)
- **Mount:** resolve, get, set, describe, a missing path, a leading `/`, a name that only starts with the prefix
  (`docs` beside `doc`), a clash with a root member, unmounting with a live watcher, a `rootStruct` read.
- **Undo:** a widget with `useDataPathUndo` on leaves the toolstack empty; writes of one action share a run, and
  two actions don't; a refused write restores the widget.
- **Drags:** `VectorPanel`, with and without text boxes and with the uniform slider: begin, writes, end. Escape ends
  cancelled after the start value is written. Unmounting during a drag ends it on the old model.
- **Text:** "2 cm" typed into each kind of number widget, bad text, no rounding, one `formatNumber` call for
  repeated updates of an unchanged value.
- **The pressure test's scenarios,** each as a test that fails without its change.
- **Unchanged behavior:** the whole existing suite, with no test edited to pass.

## Pressure test (2026-12-15)
A fresh agent got the plan and the code. It tried a rough version of the design in a copy of path.ux with a fake model
(the existing suite passed on it, 3795 tests), and called a real `forgedcc.node` from Node. Widgets and real coredcc
were not run together; step 5 does that.

| Claim | Verdict | What changed |
|---|---|---|
| 1. Widgets use only the listed calls | survived for what `Container.prop` builds | rich text, list boxes and the uxadapter are out of scope |
| 2. Resolve results work without a real struct | survived, with conditions | `uiname` is filled in; selector types are stated; the property may be mutated |
| 3. A `VectorPanel` drag's writes are between begin and end | broke: an arrow press before a drag, a rebuild during one | begin at the press; a removed slider closes its modal |
| 4. A run changes when an action ends | broke: clicking back into a field split it; it changes when the next action starts | the last run written to the model is kept |
| 5. `pathOwner` can't be stale | survived | the lookup repeats and joins the `sub`s |
| 6. The text callers are all listed | broke: copy, and component labels | both added |
| 7. coredcc takes what the adapter sends | partly broke: clearing an enum key, four components for three, empty drags | `false` is dropped, vectors are cut, empty drags are cancelled |
| 8. Nothing changes without a mount | survived; broke for a host with its own hooks beside a mount | `modelOf` is asked first, and `DataAPI` gets no hooks |
| No rounding | broke: visiting a field rounded its value | text that wasn't edited isn't applied |
| Polling can just be turned off | broke: describe and read calls remained | mounted paths aren't polled; `value` is read lazily |

- **The most serious finding:** a model that throws anything but a `DataPathError` left the drag's modal up and the
  drag open. Errors are now converted, and the modal ends in a `finally`.
- **Measured per call:** `get` 14 µs for a component and 24 µs for a vector, `meta` 12 µs, `formatUnit` 5 µs.
- These results do **not settle** whether the whole path from a widget to coredcc's history works (step 5 tests it).

## Results (2026-12-15)
`spikes/d1-pathux` drives path.ux's own widgets at `49113bdd` against a real document. The addon was the native-msvc
RelWithDebInfo build in forgedcc's main checkout, with that checkout's coredcc sources (`e9735f2`). happy-dom stands in
for the browser, so layout and real pointer input weren't tested.

### What an edit leaves in coredcc's history
| Edit | Records |
|---|---|
| Drag location X in a vector panel | 1 |
| The same drag, then Escape | 0, and the old value is back |
| Press and release without moving | 0 |
| Press an arrow | 1 |
| Press an arrow and go on to drag | 1, and 0 with Escape |
| Type "2 cm" into location Y, four keystrokes | 1, and the field shows "0.02 m" |
| Type into location Y, then Escape | 1, whose value is the starting value |
| Visit a field that shows 0.0123456 as "0.012 m" | 0, and the number keeps its digits |
| Copy a component and paste it on an equal one | 0; the clipboard has "0.0123456 m" |
| Drag a face weight (`ubertopo.complex.drag`) | 1, 0 with Escape, 0 without moving |
| Undo during a face weight drag | 0, and the drag's end is harmless |
| Drag a box's vertex (refused, `NonPlanarFace`) | 0, and the panel shows the document's value |
| Pick an enum value, press an enum button, set or clear a flag, set a color | 1 each |
| Open a color button's popup | 0 |

path.ux's toolstack stayed empty throughout.

### Cost, in microseconds per call
| Call | Time |
|---|---|
| `describe`, not cached by the adapter | 8 |
| `describe`, cached | 0.03 |
| `getValue`, a vector and a component | 13 to 18, 7 to 12 |
| `formatNumber` | 3.3 |
| `parseNumber` | 9 |
| `resolvePath` through the `DataAPI`, description cached | 0.7 |
| `flushUpdate` of an idle slider | 19, with one cached `describe` and no other model call |
| `flushUpdate` of an idle vector panel | 1280 under happy-dom, against 1260 on a struct path |

### What it showed
- **Escape after typing into a realtime field leaves a record that changes nothing.** The keystrokes were written
  under one run, and Escape writes the old value under the same run. path.ux has no call that tells a model that a run
  was cancelled, so the user has one undo that does nothing.
- **A 32-bit value is written again when the same number is typed.** A face weight of 0.3 reads back as
  0.30000001192092896, so the write isn't skipped and leaves a record. An adapter can compare in the property's own
  precision.
- **`undoId` is an id and not a count.** A cancelled gesture uses one up, so the spike counts records by undoing.

### The scene's units (2026-12-16)
The adapter's `formatNumber` now uses coredcc's `formatAs` (pinned at `3253206`). The spike sets the scene to centimeters
while the property's own unit stays the meter. It ran on a native-msvc RelWithDebInfo addon at that pin and path.ux
`197d0127` (path.ux#30's branch).

| Edit with the scene in centimeters | Result |
|---|---|
| Change the unit | the text box shows "1.235 cm" and the slider "X: 1.235 cm" for 0.0123456 |
| Drag a slider that writes only on release | it shows "X: 1.31 cm" before anything is written; 1 record |
| Type "3" into location Y | 0.03 is stored; 1 record |
| Copy a component and paste it on an equal one | 0 records, so the clipboard text kept every digit |

- With the scene in centimeters, every other edit in "What an edit leaves in coredcc's history" leaves **the same
  records** as that table shows.
- **path.ux needed a fix:** text boxes and path labels kept the old unit's text, since a watcher reports only changed
  values. path.ux#30 fixes it, and without it the spike fails at the first row.
- **The host must say when units change:** it watches `scene.units.lengthUnit` and calls `notifyChange()` with no path.
- **Cost:** `formatNumber` took 9 to 10 µs, and 6.6 µs for `exact`, in a run where most other calls were about a third
  to a half slower than in the table. path.ux caches the text, so an idle widget asks for none.

### Where the code differs from the plan
- **`DataAPI.setValue` has a fifth argument, `run`,** which is how a widget hands the model its run.
- **`getValue` calls `describe` when the model returns undefined,** to tell a missing path from an undefined value.
- **The release that ends an arrow press is heard on the window,** since the pointer may have left the slider by then.
- **A host that assigned `beginInteractive` on its `DataAPI`,** without a mount, now hears vector components and arrow
  presses too.

## Coordination
- **pathux-uxmodel-designer** (2026-12-15) has nothing planned for the model hook, the drag signals or the unit text. Its branch `owner-decisions`
  landed on 2026-12-16, and both D1 branches are rebased onto it (path.ux `55b5496e`, path-controller `5a6a1a8`). The
  undo counts in "Results" were the same afterwards; the times are from before the rebase.
- No PR was open in path.ux or path-controller on 2026-12-15.

## For forge-planner
- **Strategy §12 is out of date:** slider drags have had start and end signals since path.ux `cf153444`. What was
  missing is vector components and the routing to a model.
- **Request, not blocking: text for a value that isn't written yet, in the active scene's units.**
  - `format(ctx, path)` uses the scene's units, but only for the current value. `formatUnit(value, meta)` takes any
    value, but uses the property's display unit.
  - A slider that writes only on release shows values the document doesn't have. Until there is a call for it, such a
    slider can show "2 cm" while `parse` reads a bare number as the scene's unit.
  - Proposed: `formatValueAs(ctx, path, value)`, the same as `formatValue` with the value given.
  - **Built** (2026-12-16): coredcc `3253206`, in TypeScript `formatAs(ctx, path, value)`. forgedcc
    pins it, and the adapter's `formatNumber` uses it. It has no precision argument, so text with every digit (`exact`)
    still uses `formatUnit`, whose text names its unit.
