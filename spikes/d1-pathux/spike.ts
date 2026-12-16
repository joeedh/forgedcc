/**
 * The D1 spike: path.ux's own widgets edit a real coredcc document through a mounted model, and this prints what
 * each edit leaves in coredcc's history, and what the model's calls cost. It fails if a result isn't the plan's.
 * run.mjs bundles and starts it.
 */
import assert from 'node:assert/strict'
import {createRequire} from 'node:module'

import {iconmanager, UIBase} from 'pathux/core/ui_base'
import 'pathux/pathux'
import cconst from 'pathux/config/const'
import {DataAPI} from 'pathux/path-controller/controller/controller'
import {flushPathNotifications} from 'pathux/path-controller/controller/pathwatch'
import {ToolStack} from 'pathux/path-controller/toolsys/toolstack'
import {buildToolSysAPI} from 'pathux/path-controller/toolsys/toolsys'
import {keymap} from 'pathux/path-controller/util/events'
import {Vector3} from 'pathux/path-controller/util/vectormath'
import {_setModalAreaClass} from 'pathux/path-controller/util/simple_events'

import * as cdcc from 'coredcc-script'
import {Session, type Context} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'

import {CoredccModel} from './adapter.ts'

/* The widgets' internals are driven by hand. */
type Any = any

/* ---- the document ---- */

cdcc.load(createRequire(import.meta.url)(process.env.FORGEDCC_ADDON as string))
const host = (fd as Any).newDocument()
const ctx = new Session(host, (fd as Any).context(host) as Context).ctx
const box = (fd as Any).addBox(host, 'b', 2)
assert.ok(box.ok(), box.message())
cdcc.invoke(ctx, "render.material.new(name='Red' baseColor=(0.8, 0.05, 0.05))")

const LOCATION = 'scene.objects[0].transform.location'
const MODE = 'scene.objects[0].transform.rotationMode'
const FLAGS = 'scene.objects[0].flags'
const WEIGHT = 'complexes["b"].faces[2].weight'
const VERTEX = 'complexes["b"].verts[0].co'
const COLOR = 'materials["Red"].baseColor'
const UNIT = 'scene.units.lengthUnit'

const read = (path: string) => {
  const v = cdcc.get(ctx, path) as Any
  return typeof v === 'object' ? (Array.from(v) as number[]) : v
}
const head = () => cdcc.historyState(ctx).undoId

/* ---- the widgets' side ---- */

const proto = HTMLCanvasElement.prototype as Any
const pixels = (w = 1, h = 1) => ({data: new Uint8ClampedArray(w * h * 4), width: w, height: h})
proto.getContext = () =>
  new Proxy({}, {
    get: (_t, key) =>
      key === 'measureText' ? () => ({width: 10})
      : key === 'createImageData' || key === 'getImageData' ? pixels
      : () => undefined,
    set: () => true,
  })
for (const sheet of (iconmanager as Any).iconsheets) sheet.image ||= {src: ''}
_setModalAreaClass({lock() {}, unlock() {}} as never)
/* path.ux logs each parsed unit and each clipboard copy. */
console.warn = () => {}
const print = console.log
console.log = () => {}

class Root {
  api!: DataAPI<never>
  toolstack!: ToolStack<never>
  state = {}
  /** A struct member, to compare a mounted path's cost with. */
  plain = new Vector3([1, 2, 3])
  screen: Any = {_enterPopupSafe() {}, _exitPopupSafe() {}}
  toLocked() {
    return this
  }
}
const root = new Root()
root.api = new DataAPI<never>()
root.api.rootContextStruct = root.api.mapStruct(Root)
root.api.rootContextStruct.vec3('plain', 'plain')
buildToolSysAPI(root.api as never, false)
root.toolstack = new ToolStack(root as never)
root.toolstack.ctx = root as never
const model = new CoredccModel(ctx)
root.api.mountModel('doc', model)

/** What a host does once per frame: coredcc's changes go to path.ux's watchers. */
const watched = [LOCATION, MODE, FLAGS, WEIGHT, VERTEX, COLOR, UNIT]
const reader = new cdcc.PathReader(ctx, watched)
reader.watch()
function sync() {
  cdcc.flushChanges(ctx)
  for (const change of reader.takeChanges()) {
    if (change.metaChanged) model.forget()
    /* A unit changes the text of every number, so every widget hears of it. */
    if (watched[change.index] === UNIT) root.api.notifyChange()
    else root.api.notifyChange('doc.' + watched[change.index])
  }
}

async function settle() {
  for (let i = 0; i < 8; i++) await new Promise((accept) => setTimeout(accept, 0))
  sync()
  flushPathNotifications()
}

async function mount(tag: string, path?: string, prefix = 'doc.'): Promise<Any> {
  const widget = UIBase.createElement(tag) as Any
  if (path !== undefined) widget.setAttribute('datapath', prefix + path)
  document.body.appendChild(widget)
  widget.ctx = root
  widget.checkInit()
  for (let i = 0; i < 3; i++) {
    widget.flushUpdate()
    await settle()
  }
  return widget
}

/** happy-dom lays nothing out and leaves `x` and `y` off its events. */
const rect = {x: 0, y: 0, left: 0, top: 0, right: 200, bottom: 20, width: 200, height: 20}
function pointer(target: EventTarget, type: string, x: number) {
  const e = new PointerEvent(type, {clientX: x, clientY: 10, bubbles: true, cancelable: true})
  Object.defineProperties(e, {x: {value: x}, y: {value: 10}})
  target.dispatchEvent(e)
}
function key(target: EventTarget, keyCode: number) {
  const e = new KeyboardEvent('keydown', {bubbles: true, cancelable: true})
  Object.defineProperty(e, 'keyCode', {value: keyCode})
  target.dispatchEvent(e)
}

/** The roller a press lands on, of any of path.ux's slider widgets. */
function roller(widget: Any): Any {
  const slider = widget.numslider ?? widget
  slider.getBoundingClientRect = () => rect
  slider.getClientRects = () => [rect]
  return slider
}

/** Presses at `from` and moves through `xs`; the modal the press opens hears the window's events. */
async function drag(slider: Any, from: number, xs: number[]) {
  pointer(slider, 'pointerdown', from)
  for (const x of xs) {
    slider.last_time = 0
    pointer(slider.modalRunning ? window : slider, 'pointermove', x)
    await settle()
  }
}
const release = (x: number) => pointer(window, 'pointerup', x)
const escape = () => key(window, keymap.Escape)

async function type(box: Any, ...texts: string[]) {
  box.dom.focus()
  for (const text of texts) {
    box.dom.value = text
    box.dom.dispatchEvent(new Event('input'))
    await settle()
  }
}

/**
 * Runs one user edit and prints how many records it left, which is how many undos lead back to the record before it
 * (`undoId` is an id, not a count). Then it redoes them.
 */
async function edit(name: string, path: string, records: number, run: () => unknown) {
  const before = {head: head(), value: read(path)}
  await run()
  await settle()
  const after = {head: head(), value: read(path)}
  let made = 0
  while (head() !== before.head && cdcc.canUndo(ctx)) {
    cdcc.undo(ctx)
    made++
  }
  assert.equal(head(), before.head, name)
  assert.deepEqual(read(path), before.value, name)
  for (let i = 0; i < made; i++) cdcc.redo(ctx)
  assert.deepEqual({head: head(), value: read(path)}, after, name)
  await settle()
  const change = `${JSON.stringify(before.value)} -> ${JSON.stringify(after.value)}`
  print(`${name}: ${made} record${made === 1 ? '' : 's'}; ${change}`)
  assert.equal(made, records, name)
}

/* ---- the edits ---- */

print('== edits')
const panel = await mount('vector-panel-x', LOCATION)
const x = roller(panel.sliders[0])
await edit('drag location X', LOCATION, 1, async () => {
  await drag(x, 100, [130, 160])
  release(160)
})
await edit('drag location X, Escape', LOCATION, 0, async () => {
  await drag(x, 100, [130, 160])
  escape()
})
await edit('press and release', LOCATION, 0, async () => {
  await drag(x, 100, [])
  release(100)
})
await edit('arrow press', LOCATION, 1, async () => {
  await drag(x, 198, [])
  release(198)
})
await edit('arrow press that becomes a drag', LOCATION, 1, async () => {
  await drag(x, 198, [160, 130])
  release(130)
})
await edit('arrow press that becomes a drag, Escape', LOCATION, 0, async () => {
  await drag(x, 198, [160, 130])
  escape()
  release(130)
})

const boxOfY = panel.sliders[1]._textbox
await edit('type "2 cm" into location Y', LOCATION, 1, async () => {
  await type(boxOfY, '2', '2 ', '2 c', '2 cm')
  key(boxOfY.dom, keymap.Enter)
})
assert.equal(read(LOCATION)[1], 0.02)
print(`  shown: ${JSON.stringify(boxOfY.text)}`)
await edit('type into location Y, Escape', LOCATION, 1, async () => {
  await type(boxOfY, '7', '75')
  key(boxOfY.dom, keymap.Escape)
})

cdcc.set(ctx, LOCATION, [0.0123456, 0.0123456, 0.0123456])
await settle()
await edit(`visit location Y, shown as ${JSON.stringify(boxOfY.text)}`, LOCATION, 0, () => {
  boxOfY.dom.focus()
  boxOfY.dom.blur()
})
await edit('copy location X and paste it on Z', LOCATION, 0, () => {
  let clip: Any
  cconst.setClipboardData = ((_name: string, _mime: string, data: string) => (clip = data)) as never
  cconst.getClipboardData = (() => clip) as never
  x.clipboardCopy()
  print(`  clipboard: ${JSON.stringify(clip)}`)
  roller(panel.sliders[2]).clipboardPaste()
})

/* The scene shows centimeters, while the property's own unit stays the meter. */
cdcc.set(ctx, UNIT, 'centimeter')
await settle()
panel.flushUpdate()
await settle()
print(`the scene in centimeters: the field shows ${JSON.stringify(boxOfY.text)}, the slider ${JSON.stringify(x._genLabel())}`)
assert.match(boxOfY.text, / cm$/)
assert.match(x._genLabel(), / cm$/)
x.realtime = false
await edit('drag location X, written on release', LOCATION, 1, async () => {
  const before = read(LOCATION)
  await drag(x, 100, [130, 160])
  assert.deepEqual(read(LOCATION), before)
  assert.notEqual(x.value, before[0])
  print(`  shown before the write: ${JSON.stringify(x._genLabel())}`)
  assert.ok(x._genLabel().endsWith(cdcc.formatAs(ctx, LOCATION + '[0]', x.value)))
  assert.match(x._genLabel(), / cm$/)
  release(160)
})
assert.ok(x._genLabel().endsWith(cdcc.format(ctx, LOCATION + '[0]')))
x.realtime = true
await edit('type "3" into location Y', LOCATION, 1, async () => {
  await type(boxOfY, '3')
  key(boxOfY.dom, keymap.Enter)
})
assert.equal(read(LOCATION)[1], 0.03)
cdcc.set(ctx, LOCATION, [0.0123456, 0.0123456, 0.0123456])
await settle()
await edit('copy location X and paste it on Z, in centimeters', LOCATION, 0, () => {
  x.clipboardCopy()
  roller(panel.sliders[2]).clipboardPaste()
})
cdcc.set(ctx, UNIT, 'meter')
await settle()

const weight = await mount('numslider-x', WEIGHT)
await edit('drag a face weight (interactive command)', WEIGHT, 1, async () => {
  await drag(roller(weight), 100, [130, 160])
  release(160)
})
await edit('drag a face weight, Escape', WEIGHT, 0, async () => {
  await drag(roller(weight), 100, [130, 160])
  escape()
})
await edit('press and release on a face weight', WEIGHT, 0, async () => {
  await drag(roller(weight), 100, [])
  release(100)
})
await edit('type a face weight', WEIGHT, 1, () => weight.setValue(0.3))
/* coredcc keeps a weight in 32 bits, so 0.3 isn't the value it has and the write isn't skipped. */
await edit('type the same face weight again', WEIGHT, 1, () => weight.setValue(0.3))
{
  /* An undo during the drag takes the command back; the drag's later writes are refused. */
  const before = {head: head(), value: read(WEIGHT)}
  await drag(roller(weight), 100, [130])
  cdcc.undo(ctx)
  slow(weight)
  pointer(window, 'pointermove', 170)
  release(170)
  await settle()
  assert.deepEqual({head: head(), value: read(WEIGHT)}, before)
  assert.equal(weight.modalRunning, false)
  print('undo during a face weight drag: 0 records, and the drag ends quietly')
}

const vertex = await mount('vector-panel-x', VERTEX)
await edit('drag a vertex that the box refuses (NonPlanarFace)', VERTEX, 0, async () => {
  await drag(roller(vertex.sliders[0]), 100, [130, 160])
  release(160)
})
assert.deepEqual(Array.from(vertex.value), read(VERTEX))

const mode = await mount('dropbox-x', MODE)
await edit('pick a rotation mode', MODE, 1, async () => {
  mode.prop = root.api.resolvePath(root as never, 'doc.' + MODE)!.prop
  await mode._build_menu()
  await mode._menu._onselect(2)
})
const row = await mount('colframe-x')
row.checkenum('doc.' + MODE, 'Mode')
row.prop('doc.' + FLAGS)
for (let i = 0; i < 3; i++) {
  row.flushUpdate()
  await settle()
}
const checks: Any[] = []
const visit = (w: Any) => {
  if ('checked' in w) checks.push(w)
  w._forEachChildWidget(visit)
}
visit(row)
await edit('press a rotation mode button', MODE, 1, () => (checks[0].checked = true))
await edit('set a flag', FLAGS, 1, () => (checks.at(-1).checked = true))
await edit('clear the flag', FLAGS, 1, () => (checks.at(-1).checked = false))

const color = await mount('color-picker-button-x', COLOR)
await edit('set a color (four components on three)', COLOR, 1, () => color.setRGBA([0.1, 0.2, 0.3, 1]))
const popup = await mount('container-x')
root.screen.popup = () => popup
await edit('open the color popup', COLOR, 0, () => color._onClickButton(new MouseEvent('mousedown')))
assert.equal(root.toolstack.length, 0)
print("path.ux's toolstack: empty")

function slow(slider: Any) {
  slider.last_time = 0
}

/* ---- the timings ---- */

print('== microseconds per call')
function time(name: string, run: (i: number) => void, n = 5000) {
  for (let i = 0; i < 500; i++) run(i)
  const start = performance.now()
  for (let i = 0; i < n; i++) run(i)
  print(`${name}: ${(((performance.now() - start) / n) * 1000).toFixed(2)}`)
}
const none = undefined as never
time('describe location, not cached', () => {
  model.forget()
  model.describe(none, LOCATION)
})
time('describe location, cached', () => model.describe(none, LOCATION))
time('getValue location', () => model.getValue(none, LOCATION))
time('getValue location[0]', () => model.getValue(none, LOCATION + '[0]'))
time('formatNumber', (i) => model.formatNumber(none, LOCATION + '[0]', i / 7))
time('formatNumber, exact', (i) => model.formatNumber(none, LOCATION + '[0]', i / 7, {exact: true}))
time('parseNumber "2 cm"', () => model.parseNumber(none, LOCATION + '[0]', '2 cm'))
time('resolvePath through the DataAPI', () => root.api.resolvePath(root as never, 'doc.' + LOCATION))
const plain = await mount('vector-panel-x', 'plain', '')
const idle = (name: string, widget: Any, n: number) =>
  time(`flushUpdate() of an idle ${name}`, () => widget.flushUpdate(), n)
const calls: Record<string, number> = {}
for (const name of ['describe', 'getValue', 'formatNumber', 'parseNumber'] as const) {
  const method = (model as Any)[name]
  ;(model as Any)[name] = function (...args: unknown[]) {
    calls[name] = (calls[name] ?? 0) + 1
    return method.apply(this, args)
  }
}
idle('vector panel', panel, 500)
idle('slider', weight, 2000)
print(`  model calls in those updates (500 and 2000, after 500 each to warm up): ${JSON.stringify(calls)}`)
idle('vector panel on a struct path', plain, 500)
