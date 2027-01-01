/**
 * Generated objects by script (docs/plans/2026-12-25-generated-output.md): the building G1 made with coredcc's calls
 * for graphs, drawn, given more storeys, undone, saved and loaded. The library brings the block up to date where it
 * asks coredcc about the scene, and picking on a generated object gives a key that holds after its graph has changed.
 */
import assert from 'node:assert/strict'
import {copyFileSync, mkdtempSync, readFileSync, rmSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {Session, type Context, type Ref} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'
import {box, elementPath, objectMaterials, objectPath, pickKey, updateGenerated} from 'forgedcc-script'

import {makeBuilding, makeBuildingGroup} from './building.ts'
import {ColumnMaker, GraphMaker, type Output} from './graph_maker.ts'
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
  assert.deepEqual([run.name, run.state, run.error, run.changed, run.wires, run.bodyCopies], ['G1', 'Ready', '', true, 0, 0])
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

/** From the south: x and z within 20 of (104, 10), 200 pixels wide. */
const south: cdcc.ViewSpec = {...above, view: [1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 0, -104, -10, -80, 1]}
const facing = (x: number, z: number): [number, number] => [100 + (x - 104) * 5, 100 - (z - 10) * 5]

test('procedural: a picked wall keeps its key when the building gets more storeys', () => {
  using session = open()
  const ctx = session.ctx
  const {object, building} = build(ctx)
  /** The first wall along a line at the height z. */
  const wallAt = (z: number) => {
    for (let x = 86; x < 122; x += 0.5) {
      const found = pickKey(ctx, south, ...facing(x, z))
      if (found && cdcc.get(ctx, `${found.path}.class`) === 'wall') return found
    }
    throw new Error(`no wall at ${z}`)
  }
  const facts = (path: string) => ['class', 'material', 'area', 'placement'].map((m) => cdcc.get(ctx, `${path}.${m}`))
  const wall = wallAt(1.5)
  assert.deepEqual([wall.domain, wall.complex, wall.generated, wall.object.text], ['face', '', 'G1', object.text])
  assert.match(wall.key, /^[0-9a-f]{32}\/[0-9a-f]{32}$/)
  assert.equal(wall.path, `generated["G1"].faces["${wall.key}"]`)
  const before = facts(wall.path)
  assert.deepEqual([before[0], before[1], before[3]], ['wall', 'brick', wall.key.slice(0, 32)])
  assert.ok((before[2] as number) > 1)

  building.set('storeys', 6)
  assert.deepEqual(wallAt(1.5).key, wall.key, 'picking ran the graph, and the wall has its key')
  assert.deepEqual(facts(wall.path), before)
  /* A wall that only the higher building has. */
  const high = wallAt(16.5)
  assert.notEqual(high.key, wall.key)
  building.set('storeys', 3)
  updateGenerated(ctx)
  assert.deepEqual(facts(wall.path), before)
  assert.throws(() => cdcc.get(ctx, `${high.path}.class`), /NotFound/)
  cdcc.undo(ctx)
  updateGenerated(ctx)
  assert.equal(cdcc.get(ctx, `${high.path}.class`), 'wall')
})

test('procedural: pickKey gives the nearest of buildings and complexes', () => {
  using session = open()
  const ctx = session.ctx
  build(ctx)
  /* One corner of it is under the building, and another beside it. */
  box(ctx, [20, 2, 1], {name: 'Under', origin: [102, -36.7, -3]})
  const under = pickKey(ctx, above, ...pixel(120, -35.7))
  assert.deepEqual([under?.complex, under?.generated], ['Under', ''])
  assert.deepEqual(cdcc.get(ctx, `${under?.path}.loopSizes`), [4], 'its path is that of a face')
  assert.equal(cdcc.get(ctx, 'generated["G1"].state'), 'Ready', 'picking ran the graph')
  assert.equal(pickKey(ctx, above, ...pixel(104, -35.7))?.generated, 'G1')
  assert.equal(pickKey(ctx, above, ...pixel(102, -36.7))?.generated, 'G1')
  /* Without faces, what is behind counts too, as it does behind a complex. */
  assert.equal(pickKey(ctx, above, ...pixel(102, -36.7), {domains: 1 << 0})?.complex, 'Under')
  box(ctx, [4, 4, 1], {name: 'Over', origin: [120, -38.7, 0]})
  assert.equal(pickKey(ctx, above, ...pixel(122, -36.7))?.complex, 'Over')
  assert.equal(pickKey(ctx, above, ...pixel(122, -36.7), {domains: 1 << 0})?.complex, 'Under')
})

test('procedural: a wire has no key and hides what is behind it, and an insulator has one', () => {
  const host = fd.newEmptyDocument() as Host
  using session = new Session(host, fd.context(host) as Context)
  const ctx = session.ctx
  cdcc.loadLibrary(ctx, readFileSync(join(process.env.FORGEDCC_ROOT as string, 'extern/UberTopo/source/ubertopo/tests/data/proc/kept/documents/power-line-1.document')))
  ok(fd.useFirstScene(host))
  updateGenerated(ctx)
  /* A view from above of the first pole and what leaves it, covering 4 m in 400 pixels. */
  const top: cdcc.ViewSpec = {
    viewport: [0, 0, 400, 400],
    view: [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -60, 1],
    proj: [0.5, 0, 0, 0, 0, 0.5, 0, 0, 0, 0, -0.01, 0, 0, 0, 0, 1],
    ortho: true,
  }
  box(ctx, [4, 4, 1], {name: 'Field', origin: [-2, -2, -3]})
  const column = (x: number) => Array.from({length: 400}, (_, y) => ({hit: cdcc.pick(ctx, top, x, y)[0], found: pickKey(ctx, top, x, y)}))
  /* 80 cm beside the pole there are only wires, and the field below them. */
  const beside = column(280)
  const wireCount = cdcc.get(ctx, 'generated["Line"].wires') as number
  const isWire = (hit: {instance: number}) => hit.instance >= 0 && hit.instance < wireCount
  const wires = beside.filter(({hit}) => isWire(hit))
  assert.ok(wires.length >= 4 && wires.length < 100, `${wires.length} pixels of wires`)
  assert.ok(wires.every(({found}) => found === undefined), 'a wire has no key, and nothing behind it counts')
  assert.ok(beside.every(({hit, found}) => isWire(hit) || found?.complex === 'Field'))
  /* The object of a wire is that of the line. */
  assert.equal(cdcc.get(ctx, `${objectPath(ctx, wires[0].hit.object)}.data.name`), 'Line')
  /* The pole and its arms have keys, where no wire is above them. */
  const pole = column(200).filter(({hit}) => hit.instance < 0)
  assert.ok(pole.some(({found}) => found?.generated && cdcc.get(ctx, `${found.path}.key`) === found.key))
  /* An insulator is a copy too, behind the wires in the list, but its faces have keys. */
  const insulator = column(208).filter(({hit}) => hit.instance >= wireCount)
  assert.ok(insulator.length > 0, 'no pixel of an insulator')
  assert.ok(insulator.every(({found}) => found?.generated === 'Line' && cdcc.get(ctx, `${found.path}.material`) === 'porcelain'))
})

test('procedural: repeated detailed bodies are counted apart from wires, when they are copies', () => {
  const host = fd.newEmptyDocument() as Host
  using session = new Session(host, fd.context(host) as Context)
  const ctx = session.ctx
  cdcc.loadLibrary(ctx, readFileSync(join(process.env.FORGEDCC_ROOT as string, 'extern/UberTopo/source/ubertopo/tests/data/proc/kept/documents/power-line-1.document')))
  ok(fd.useFirstScene(host))
  const counts = () => Object.fromEntries(updateGenerated(ctx).map((r) => [r.name, [r.wires, r.bodyCopies, r.kindsWithRooms]]))
  const now = (name: string) => {
    using copies = fd.generatedCopies(ctx, (cdcc.get(ctx, `generated["${name}"]`) as Ref).text)
    ok(copies.status)
    return JSON.parse(copies.value)
  }
  assert.deepEqual(counts(), {Line: [32, 27, 0], Poles: [0, 0, 0]}, 'they are copies unless something says otherwise')
  ok(fd.listGeneratedBodies(ctx, false))
  assert.deepEqual(counts(), {Line: [32, 0, 0], Poles: [0, 0, 0]})
  assert.deepEqual(now('Line'), {bodyCopies: 0, kindsWithRooms: 0})
  ok(fd.listGeneratedBodies(ctx, true))
  assert.deepEqual(counts(), {Line: [32, 27, 0], Poles: [0, 0, 0]}, 'the insulators')
  assert.deepEqual([now('Line'), now('Poles')], [{bodyCopies: 27, kindsWithRooms: 0}, {bodyCopies: 0, kindsWithRooms: 0}])
  assert.equal(cdcc.get(ctx, 'generated["Line"].wires'), 32, 'the block counts only wires')
})

test("procedural: a picked face's path is that of its own block, also if another has the name", () => {
  using session = open()
  const ctx = session.ctx
  build(ctx)
  cdcc.run(ctx, 'ubertopo.generated.new', {name: 'Other'})
  cdcc.set(ctx, 'generated["Other"].name', 'G1')
  const found = pickKey(ctx, above, ...pixel(104, -35.7))
  assert.equal(found?.generated, 'G1')
  assert.equal(cdcc.get(ctx, `${found?.path}.key`), found?.key)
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

test('render: a cut fills a solid body, also a mirrored one', {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  /* A block of 16 by 12 by 3 with a hole of 6 by 4 through it. */
  const {object} = cdcc.run(ctx, 'ubertopo.generated.new', {name: 'Yard'}) as {object: Ref}
  const g = new ColumnMaker(ctx, 'graphs["Yard"]')
  const corners = {a: [0, 0, 0], b: [16, 0, 0], c: [16, 12, 0], d: [0, 12, 0], p: [5, 4, 1], q: [5, 8, 1], r: [11, 8, 1], s: [11, 4, 1]}
  let before: Output | undefined
  for (const [key, [x, y, ring]] of Object.entries(corners)) before = g.add('corner.add', 'items', {key, x, y, ring, ...(before && {before})})
  const rows = g.add('series', 'items', {first: 0, count: 1})
  const heights = g.add('column.math', 'values', {a: g.get(rows, 'number'), number: 3}, {op: 'add'})
  const profile = g.add('profile.make', 'profile', {before: before as Output})
  const shape = g.add('extrude', 'shape', {profile, storeys: g.put(rows, 'height', heights), base: 0, parapet: 0})
  const body = g.add('body.finish', 'body', {shape, inside: 'solid'}, {check: 'quick'})
  const prototype = g.add('proto.make.body', 'prototype', {content: body})
  const frame = g.add('frame.make', 'frame', {at: [-5, 9, -1], x: [0.28, -0.96, 0], z: [0, 0, 1]})
  const placed = g.add('place.set', 'items', {prototype, frame})
  g.addOutput('items', 'proc.coll', placed)

  const areas = [false, true].map((mirrored) => {
    cdcc.set(ctx, `graphs["Yard"].nodes[#${placed.node}].inputs.mirrored`, mirrored)
    using s = settings(160, 120)
    s.isolate(object.text)
    s.view = 'top'
    ok(s.cutAt('top', 0.5))
    using r = renderer()(hostOf(ctx), s)
    assert.ok(r.status.ok(), r.status.message())
    assert.ok(!Array.from({length: r.warningCount()}, (_, i) => r.warning(i)).some((w) => w.includes('closed solid')))
    return Array.from(r.cutAreas(), (line) => Number(line.split(' ')[0]))
  })
  assert.ok(areas.every(([area, ...others]) => Math.abs(area - 168) < 1e-3 && others.length === 0), JSON.stringify(areas))
})

test('render: the face at a pixel names a face of the building', {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  const {object, building} = build(ctx)
  setTheScene(ctx, object)
  lookFrom(ctx, [128, -54.5, 8.5], [106.6, -34.3, 5.2])
  using s = settings(320, 240)
  s.cameraFrom = 'scene'
  s.faces = true
  using r = rendered(renderer()(hostOf(ctx), s))
  const paths = new Set<string>()
  for (let y = 0; y < r.height; y += 8) for (let x = 0; x < r.width; x += 8) paths.add(r.faceAt(x, y))
  const named = [...paths].filter((p) => p.endsWith('ubertopo.GeneratedFace')).map((p) => elementPath(ctx, p) as string)
  const classes = named.map((path) => cdcc.get(ctx, `${path}.class`))
  assert.ok(named.every((p) => p.startsWith('generated["G1"].faces["')) && classes.includes('wall') && classes.includes('window'), classes.join())
  building.set('storeys', 4)
  updateGenerated(ctx)
  assert.deepEqual(named.map((path) => cdcc.get(ctx, `${path}.class`)), classes, 'the paths hold')
  const [ground] = [...paths].filter((p) => p.endsWith('ubertopo.Face'))
  assert.match(elementPath(ctx, ground) as string, /^complexes\["Ground"\]\.faces\["[0-9a-f]{32}"\]$/)
  assert.equal(elementPath(ctx, object), undefined)
})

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
