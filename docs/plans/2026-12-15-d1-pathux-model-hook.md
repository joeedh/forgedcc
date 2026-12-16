# D1: a model hook, drag signals and unit text in path.ux

- **Strategy:** §12 and §14, Track D step 1. The owner approved starting it on 2026-12-15.
- **State:** draft, not pressure-tested.
- **Where the code goes:** path.ux, and its submodule path-controller. forgedcc gets this plan and a spike.
- **Read at:** path.ux `18758e5a`, path-controller `801acab`, coredcc `02042d8`.

## Goal
path.ux widgets edit a native document (coredcc) through a supported interface:
- a host plugs its model into a `DataAPI` under a path prefix, without replacing methods of the instance;
- one slider drag, or one typed value, is one undo record in that model, and Escape takes a drag back;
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
- **Nothing routes the signals.** `beginPathInteractive` looks for the hooks on `ctx.api` itself, and `DataAPI` has
  none.
- **Undo runs:** path.ux folds consecutive writes of one user action by a run id (`runId` in
  `ui_base_datapath.ts`), which only `DataPathSetOp` receives.
- **Number text** is made and read by `units.buildString` and `units.parseValue` at each widget.

## Design

### 1. Mounting a model (path-controller)
New file `controller/path_model.ts`; `DataAPI` gets thin overrides (`controller.ts` is already over the size limit).

```ts
/** What a model says of one path. */
export interface ModelPathInfo {
  prop: ToolProperty
  /** The component, enum key or flag key that the path ends in. */
  subkey?: string | number
}

/** A data model outside the DataAPI's structs. Paths are its own, without the mount's prefix. */
export interface PathModel<CTX> {
  /** Undefined, or a thrown DataPathError that says why, when there is no such path. */
  describe(ctx: CTX, path: string): ModelPathInfo | undefined
  getValue(ctx: CTX, path: string): unknown
  /** One undoable write. Writes with the same `run` are one user action. Copies `value`, which the widget
   * keeps. Throws a DataPathError to refuse. */
  setValue(ctx: CTX, path: string, value: unknown, run?: string): void
  beginInteractive?(ctx: CTX, path: string): unknown
  endInteractive?(ctx: CTX, token: unknown, cancelled: boolean): void
  /** `value`, which may not be written yet, as the text a user sees. Undefined: path.ux formats it. */
  formatNumber?(ctx: CTX, path: string, value: number): string | undefined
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
- **`resolvePath`** builds the `ResolvePathResult` from `describe` and `getValue`, so a model never makes a
  `DataPath` or a `DataStruct`. A thrown `DataPathError` becomes `lastResolveError`, as for other paths.
- **`getValue`** goes straight to the model, without `describe`.
- **`setValue`** goes to the model, then calls `notifyPathChange` with the full path.
- **`getDescription` and `validPath`** work unchanged on top of those.
- **A `rootStruct` argument skips the mounts.** Mass-set filters pass an object as the context and a path relative
  to it.
- **Selectors:** the model gets `location[0]` with a number, and `order[XYZ]` or `flags[KEY]` with a truth value.
  That is what coredcc's `set` takes.
- **Mounting and unmounting** call `notifyPathChange()`, so watchers resolve again and widgets on a removed model
  disable.
- **Changes made outside the widgets:** the host calls `api.notifyChange(prefix + "." + path)`, from coredcc's
  `PathReader`. If a path's description changed, the host rebuilds the widget, as the spike did.

### 2. Undo belongs to the model
- `setPathValue` and `setPathValueUndo` push no `DataPathSetOp` for a mounted path, whatever `useDataPathUndo`
  says. They call the model's `setValue` with the run id. The spike had to turn `useDataPathUndo` off on each widget.
- **The run covers what has no drag signal:** typing into a realtime number field, the color picker, held arrow
  keys. An adapter maps each new run to a `beginGesture` id and passes that to `set`.
- A refused write puts the model's value back into the widget (`refreshRefused`), as for read-only paths.
- Joining the model's history with a toolstack's Ctrl+Z is the host's work (the facade in §12), not this plan's.

### 3. Drag signals
- `DataAPI.beginInteractive` and `endInteractive` forward to the mounted model. The token remembers the model, so
  a drag ends on the model it began on. After the end, `DataAPI` notifies the path, because a cancel changes values.
- **`pathOwner`:** a new field on `UIBase`, `{widget, sub?}`, names the widget that writes for this one.
  `beginPathInteractive` uses the widget's own `datapath` if it has one, else it follows `pathOwner`.
  - `VectorPanel` sets it on its sliders with `sub` `"[0]"`, `"[1]"` and so on, and on the uniform slider.
  - `SliderWithTextbox` sets it on its inner slider and text box with an empty `sub`.
  - The drag begins on the owner's path (`location`), since that is what the panel writes.
- **Not the color picker.** Its drags are one record through the run. Escape there commits today, and changing that
  is a separate decision for path.ux.

### 4. Unit text
- `pathNumberText` and `parsePathNumber`, in a new `scripts/core/base/ui_base_number_text.ts`, ask the model and
  fall back to `units`. The path they use is the widget's own, or its owner's path plus `sub`.
- **Callers changed:** `NumSlider` (label, the text box it swaps in, paste), `SliderWithTextbox` (its text and what
  is typed), `TextBox` (its text and what is typed), and the path label in `ui.ts`.
- **What stays with path.ux:** integers shown in another radix, and `editAsBaseUnit`, which is ignored for
  text the model handles.
- `units.isNumber` doesn't gate text that the model parses: the model decides what is a number.
- **No rounding for such paths.** `writePlaces` returns undefined when the model has `formatNumber`. It would round
  in path.ux's units, so 0.0125 m shown as "1.25 cm" would become 0.01 m.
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
| `endInteractive` | `commitInteractive` or `cancelInteractive`; for a gesture, nothing or `cancelGesture` |
| `formatNumber` | `formatUnit(value, meta)` (see "For forge-planner") |
| `parseNumber` | `parse(ctx, path, text)` |

## Not in this plan
- **Mass set on a mounted path.** `resolveMassSetPaths` needs a `DataList`, so it reports an error, as it does for
  any path that isn't one. Editing several objects at once needs its own design.
- **A path.ux submodule in forgedcc.** Nothing in forgedcc builds against path.ux until the window.
- **Generated path types** for a mounted model. `KnownDataPath` accepts any string.
- **Polling.** Widgets read their path on each update by default (`UIBase.dataPathPolling`), which is an N-API call
  each. The spike measures it. An app can turn polling off today.

## Steps
1. **path-controller:** `path_model.ts`, the `DataAPI` overrides, exports. PR to `joeedh/path-controller`.
2. **path.ux, writes and drags:** runs to the model, no `DataPathSetOp`, `pathOwner`, `VectorPanel`.
3. **path.ux, number text:** the two functions and their callers.
4. **path.ux documentation:** a "Mounting a model" section in `documentation/controller.md`. PR to
   `joeedh/path.ux`; it names the path-controller PR, which merges first, and its gitlink moves to the merged commit
   after that.
5. **Spike in forgedcc,** `spikes/d1-pathux/`: an adapter over a real `forgedcc.node` and path.ux's `DataAPI` under
   Node. It records what one drag, one typed value and one Escape leave in coredcc's history, and times
   `describe`, `getValue` and `formatNumber`.

### Tests (path.ux, vitest)
- **Mount:** resolve, get, set, describe, a missing path, a leading `/`, a name that only starts with the prefix
  (`docs` beside `doc`), a clash with a root member, unmounting with a live watcher, a `rootStruct` read.
- **Undo:** a widget with `useDataPathUndo` on leaves the toolstack empty; writes of one action share a run, and
  two actions don't; a refused write restores the widget.
- **Drags:** `VectorPanel`, with and without text boxes and with the uniform slider: begin, writes, end. Escape ends
  cancelled after the start value is written. Unmounting during a drag ends it on the old model.
- **Text:** "2 cm" typed into each kind of number widget, bad text, no rounding, one `formatNumber` call for
  repeated updates of an unchanged value.
- **Unchanged behavior:** the whole existing suite, with no test edited to pass.

## Claims to test
1. Every widget read and write of a path goes through `resolvePath`, `getValue`, `setValue` or `getDescription` of
   `ctx.api`, or through `setPathValue` and `setPathValueUndo`.
2. No widget that `Container.prop` can build uses `dpath`, `dstruct`, `obj` or `parent` of a resolve result in a way
   that fails for a mounted path.
3. All writes of a `VectorPanel` drag, the Escape write included, happen between begin and end.
4. The run id changes exactly when a user action ends, also for the typed fields inside a `VectorPanel`.
5. `pathOwner` can't name a stale widget after a rebuild.
6. The callers in "Unit text" are all the places that turn a bound number into text or back.
7. coredcc's `set` with a gesture, and `ubertopo.complex.drag`, accept what the adapter table sends them, whole
   vectors included.
8. A `DataAPI` without a mount behaves as before, also where a host assigned `beginInteractive` to it.

## Coordination
- **pathux-uxmodel-designer** (2026-12-15) has nothing planned for these three. Its branch `owner-decisions` is
  changing `ui_textbox.ts`, `ui_base_datapath.ts`, `container_prop.ts` and `controller_abstract.ts`. D1 branches from
  `origin/master` and rebases when that lands.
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
