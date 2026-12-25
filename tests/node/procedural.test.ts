/**
 * Generated objects by script (docs/plans/2026-12-25-generated-output.md): the building G1 made with coredcc's calls
 * for graphs, drawn, given more storeys, undone, saved and loaded. The library brings the block up to date where it
 * asks coredcc about the scene, and picking on a generated object gives no key.
 */
import assert from 'node:assert/strict'
import {copyFileSync, mkdtempSync, rmSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {Session, type Context, type Ref} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'
import {box, objectMaterials, pickKey, updateGenerated} from 'forgedcc-script'

import {makeBuilding, makeBuildingGroup} from './building.ts'
import {GraphMaker} from './graph_maker.ts'
import {gpu, hostOf, ok, open, renderer, rendered, settings, type RenderResult} from './support.ts'

const build = (ctx: Context) => makeBuilding(ctx, 'G1', makeBuildingGroup(ctx))
const strings = (ctx: Context, path: string) => Array.from(cdcc.get(ctx, path) as string[])
const NAMES = ['bitumen', 'brick', 'concrete', 'glass', 'wood']

/** The document as a file, loaded into a new one. */
function reopened(ctx: Context) {
  const {bytes} = cdcc.saveLibrary(ctx)
  const host = fd.newEmptyDocument() as Host
  const session = new Session(host, fd.context(host) as Context)
  cdcc.loadLibrary(session.ctx, bytes)
  ok(fd.useFirstScene(host))
  return session
}

test('procedural: the building G1 by script, and what updateGenerated tells', (t) => {
  using session = open()
  const ctx = session.ctx
  const start = performance.now()
  const {site, building} = build(ctx)
  const madeMs = performance.now() - start
  for (const graph of [site.path, 'graphs["building"]']) assert.deepEqual(cdcc.graphDiagnostics(ctx, graph), [])
  assert.deepEqual([cdcc.get(ctx, 'graphs.length'), cdcc.get(ctx, 'generated.length')], [2, 1])
  assert.equal(cdcc.get(ctx, 'generated["G1"].state'), 'NotRun')

  const [run, ...others] = updateGenerated(ctx)
  assert.deepEqual(others, [])
  assert.deepEqual([run.name, run.state, run.error, run.changed, run.wires], ['G1', 'Ready', '', true, 0])
  assert.equal(run.block.text, (cdcc.get(ctx, 'generated[0]') as Ref).text)
  assert.ok(run.opRuns > 60)
  assert.deepEqual(strings(ctx, 'generated["G1"].materials'), NAMES)
  assert.deepEqual(strings(ctx, 'generated["G1"].outputs'), ['items'])
  assert.deepEqual(updateGenerated(ctx), [], 'nothing changed')

  /* A wrong value: the reason names the graph and the node, and undo mends it. */
  building.set('storey_height', -1)
  const [failed] = updateGenerated(ctx)
  assert.equal(failed.state, 'Failed')
  assert.match(failed.error, /^building\/\d+: /)
  assert.equal(cdcc.get(ctx, 'generated["G1"].error'), failed.error)
  assert.deepEqual(updateGenerated(ctx), [], 'it says so once')
  cdcc.undo(ctx)
  assert.deepEqual(updateGenerated(ctx).map((r) => [r.state, r.opRuns]), [['Ready', 0]], 'every node was known')
  t.diagnostic(
    `${GraphMaker.calls} calls in ${madeMs.toFixed(1)} ms; the first run: ${run.opRuns} nodes, read ${run.translateMs.toFixed(2)} ms, ` +
      `run ${run.runMs.toFixed(2)} ms, mesh ${run.meshMs.toFixed(2)} ms`
  )
})

test('procedural: which materials the names of a building mean', () => {
  using session = open()
  const ctx = session.ctx
  const {object, building} = build(ctx)
  cdcc.run(ctx, 'render.material.new', {name: 'brick'})
  const {material: oak} = cdcc.run(ctx, 'render.material.new', {name: 'Oak'}) as {material: Ref}
  cdcc.run(ctx, 'render.material.assign', {target: object, material: oak, name: 'wood'})
  const from = () => objectMaterials(ctx, [object])[0].parts.map((p) => [p.name, p.from]).sort()
  const others = [['bitumen', 'none'], ['concrete', 'none'], ['glass', 'none'], ['wood', 'objectPair']]
  assert.deepEqual(from(), [['brick', 'name'], ...others].sort(), 'it ran the graph, which had not run')
  building.set('wall_material', 'plaster')
  assert.deepEqual(from(), [['plaster', 'none'], ...others].sort(), 'and again after the change')
  cdcc.undo(ctx)
  assert.deepEqual(from(), [['brick', 'name'], ...others].sort())
})

test('render: the parts of a building have the materials of their names', {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  const {object, building} = build(ctx)
  setTheScene(ctx, object)
  lookFrom(ctx, [128, -54.5, 8.5], [106.6, -34.3, 5.2])
  using s = settings(320, 240)
  s.cameraFrom = 'scene'
  using all = rendered(renderer()(hostOf(ctx), s))
  /* Glass off: the panes get the single material, and nothing else changes. */
  const {material} = cdcc.run(ctx, 'render.material.new', {name: 'Plaster', baseColor: [0.62, 0.55, 0.45]}) as {material: Ref}
  cdcc.run(ctx, 'render.material.assign', {target: object, material})
  cdcc.run(ctx, 'render.material.assign', {target: object, name: 'glass'})
  using noGlass = rendered(renderer()(hostOf(ctx), s))
  const panes = differing(all, noGlass)
  assert.ok(panes > 300 && panes < 6000, `${panes} pixels of glass`)
  /* A name that nobody has painted: the walls get the single material too, and the brick isn't used. */
  building.set('wall_material', 'marble')
  using marble = renderer()(hostOf(ctx), s)
  assert.ok(marble.status.ok(), marble.status.message())
  const warnings = Array.from({length: marble.warningCount()}, (_, i) => marble.warning(i))
  assert.ok(differing(noGlass, marble) > 5000)
  assert.deepEqual(warnings.length, 1, warnings.join('\n'))
  assert.match(warnings[0], /'G1' has a material for 'brick', but its mesh has no such name/)
})

/** From above: x and y within 20 of (104, -34), 200 pixels wide. */
const above: cdcc.ViewSpec = {
  viewport: [0, 0, 200, 200],
  view: [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -104, 34, -60, 1],
  proj: [0.05, 0, 0, 0, 0, 0.05, 0, 0, 0, 0, -0.01, 0, 0, 0, 0, 1],
  ortho: true,
}
const pixel = (x: number, y: number): [number, number] => [100 + (x - 104) * 5, 100 - (y + 34) * 5]

test('procedural: pickKey gives nothing on a generated object, nor what is behind it', () => {
  using session = open()
  const ctx = session.ctx
  build(ctx)
  /* One corner of it is under the building, and another beside it. */
  box(ctx, [20, 2, 1], {name: 'Under', origin: [102, -36.7, -3]})
  assert.equal(pickKey(ctx, above, ...pixel(120, -35.7))?.complex, 'Under')
  assert.equal(cdcc.get(ctx, 'generated["G1"].state'), 'Ready', 'picking ran the graph')
  assert.equal(pickKey(ctx, above, ...pixel(104, -35.7)), undefined)
  assert.equal(pickKey(ctx, above, ...pixel(102, -36.7)), undefined)
  /* Without faces, what is behind counts too, as it does behind a complex. */
  assert.equal(pickKey(ctx, above, ...pixel(102, -36.7), {domains: 1 << 0})?.complex, 'Under')
  box(ctx, [4, 4, 1], {name: 'Over', origin: [120, -38.7, 0]})
  assert.equal(pickKey(ctx, above, ...pixel(122, -36.7))?.complex, 'Over')
  assert.equal(pickKey(ctx, above, ...pixel(122, -36.7), {domains: 1 << 0})?.complex, 'Under')
})

/** The picture's scene around the building: the ground, a sun, a sky and a camera. */
function setTheScene(ctx: Context, object: Ref) {
  const made = (invocation: string) => cdcc.invoke(ctx, invocation) as Record<string, Ref>
  const paint = (target: Ref, name: string, color: number[], more = '', part = '') => {
    const numbers = color.map((c) => c.toFixed(3)).join(', ')
    const material = made(`render.material.new(name='${name}' baseColor=(${numbers}) ${more})`).material
    made(`render.material.assign(target='${target.text}' material='${material.text}'${part && ` name='${part}'`})`)
  }
  const ground = box(ctx, [240, 240, 1], {name: 'Ground', origin: [-16, -154, -1.005]}).object as Ref
  paint(ground, 'Grass', [0.11, 0.15, 0.06], 'roughness=1.0')
  /* The sun's shadow map then fits the building alone. */
  made(`render.object.setCastShadows(object='${ground.text}' castShadows=false)`)
  paint(object, 'Brick', [0.36, 0.13, 0.08], 'roughness=0.9', 'brick')
  paint(object, 'Glass', [0.05, 0.08, 0.1], 'roughness=0.08', 'glass')
  paint(object, 'Wood', [0.2, 0.09, 0.035], 'roughness=0.6', 'wood')
  paint(object, 'Concrete', [0.45, 0.44, 0.41], 'roughness=0.85', 'concrete')
  paint(object, 'Bitumen', [0.05, 0.05, 0.055], 'roughness=0.95', 'bitumen')
  const sun = made("render.light.newObject(name='Sun' kind='sun' location=(88.0, -64.0, 26.0))").object
  made(`render.lookAt(object='${sun.text}' target=(104.0, -34.0, 0.0))`)
  made("render.light.newObject(name='Sky' kind='environment')")
  cdcc.set(ctx, 'lights["Sky"].color', [0.6, 0.78, 1])
  cdcc.set(ctx, 'lights["Sky"].intensity', 9000)
  made("render.camera.newObject(name='Cam')")
  cdcc.set(ctx, 'cameras["Cam"].exposure', 14.3)
}
/** Moves the camera. */
function lookFrom(ctx: Context, from: number[], to: number[]) {
  cdcc.set(ctx, 'scene.objects["Cam"].transform.location', from)
  const cam = cdcc.get(ctx, 'scene.objects["Cam"]') as Ref
  cdcc.invoke(ctx, `render.lookAt(object='${cam.text}' target=(${to.map((x) => x.toFixed(3)).join(', ')}))`)
}

const differing = (a: RenderResult, b: RenderResult) => {
  let n = 0
  for (let y = 0; y < a.height; y++) for (let x = 0; x < a.width; x++) n += +(a.colorAt(x, y) !== b.colorAt(x, y))
  return n
}

test('render: the building, with 6 storeys, undone, saved and loaded', {skip: gpu}, (t) => {
  using session = open()
  const ctx = session.ctx
  const host = hostOf(ctx)
  const {object, building} = build(ctx)
  setTheScene(ctx, object)
  lookFrom(ctx, [128, -54.5, 8.5], [106.6, -34.3, 5.2])
  const keep = process.env.FORGEDCC_RENDER_OUT
  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-procedural-'))
  using s = settings(320, 240)
  s.cameraFrom = 'scene'
  using three = rendered(renderer()(host, s))
  assert.equal(three.objectsDrawn, 2)
  assert.ok(three.generateMs > 0)
  using again = rendered(renderer()(host, s))
  assert.deepEqual([differing(three, again), again.meshesBuilt, again.objectsWritten], [0, 0, 0])

  building.set('storeys', 6)
  using six = rendered(renderer()(host, s))
  assert.ok(differing(three, six) > 3000, `the storeys change ${differing(three, six)} pixels`)
  {
    using loaded = reopened(ctx)
    using same = rendered(renderer()(hostOf(loaded.ctx), s))
    assert.equal(differing(six, same), 0, 'loaded, it is the same picture')
    assert.equal(cdcc.get(loaded.ctx, building.at('storeys')), 6)
  }
  cdcc.undo(ctx)
  using undone = rendered(renderer()(host, s))
  assert.equal(differing(three, undone), 0)

  /* For people: the two pictures, large. */
  if (keep) {
    using large = settings(1500, 1125)
    large.cameraFrom = 'scene'
    large.accumulate = 16
    large.environmentShadows = true
    large.outline.on = true
    large.displayPath = join(dir, 'g1.png')
    rendered(renderer()(host, large))[Symbol.dispose]()
    copyFileSync(large.displayPath, join(keep, 'k1-forgedcc-g1.png'))
    building.set('storeys', 6)
    lookFrom(ctx, [133, -59.5, 12], [106.6, -34.3, 9.6])
    rendered(renderer()(host, large))[Symbol.dispose]()
    copyFileSync(large.displayPath, join(keep, 'k1-forgedcc-g1-6-storeys.png'))
  }
  t.diagnostic(
    `first render ${three.totalMs.toFixed(1)} ms (graphs ${three.generateMs.toFixed(2)}); unchanged ${again.totalMs.toFixed(1)} ms ` +
      `(graphs ${again.generateMs.toFixed(3)}); 6 storeys ${six.totalMs.toFixed(1)} ms (graphs ${six.generateMs.toFixed(2)}); adapter ${three.adapter}`
  )
  rmSync(dir, {recursive: true, force: true})
})
