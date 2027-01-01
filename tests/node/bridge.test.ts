/**
 * A road that crosses a river on a bridge and a brook on a culvert: the graph `bridge_and_culvert` of UberTopo's plan for bridges,
 * made from UberTopo's own text (bridge_maker.ts). It checks what a user sees: what a click hits, what the cut view shows in the
 * tunnel, that the road has no hole, and that the culvert follows the brook.
 *
 * The cases share one document, and each leaves it as it was.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {generatedOverlaps, undoGroup, updateGenerated} from 'forgedcc-script'

import {makeBridges, paintBridges, PARTS, VALUES, type Bridges, type Part} from './bridge_maker.ts'
import {click} from './clicks.ts'
import type {Vec} from './stand_maker.ts'
import {gpu, hostOf, ok, open, rendered, renderer, settings, values, type RenderResult, type RenderSettings} from './support.ts'

const UP: Vec = [0, 0, 1]
const SOUTH: Vec = [0, -1, 0]
const DOWN: Vec = [0, 0, -1]
/** From the brook's highest water to the tunnel's roof in UberTopo's text. */
const FREE_HEIGHT = 0.8

let made: Bridges | undefined
function bridges(): Bridges {
  if (made) return made
  made = makeBridges(open().ctx)
  paintBridges(made.ctx)
  update()
  return made
}
function update() {
  const runs = updateGenerated((made as Bridges).ctx)
  assert.deepEqual(runs.map((r) => [r.name, r.state, r.error]).sort(), Object.keys(PARTS).sort().map((name) => [name, 'Ready', '']))
}
const setValue = (place: string, value: number, member = '') => cdcc.set(bridges().ctx, bridges().graph.at(place) + member, value)
const near = (a: number, b: number, what: string, by: number) => assert.ok(Math.abs(a - b) < by, `${what}: ${a}, and not ${b}`)
/** The object, the class and the material at a place, seen from the side to which `normal` points. */
function seen(target: Vec, normal: Vec) {
  const {block, class: kind, material} = click(bridges().ctx, target, normal)
  return [block, kind, material]
}

test('bridge: a click gives the object, the part and its material, and the row of a pier', () => {
  const {ctx} = bridges()
  assert.deepEqual(seen([-48, 2, 59.2], UP), ['Bridge', 'top', 'asphalt'])
  assert.deepEqual(seen([-48, -5.1, 59.2], SOUTH), ['Bridge', 'side', 'concrete'])
  assert.deepEqual(seen([-48, -4.9, 60.5], SOUTH), ['Bridge', '', 'steel'])
  assert.deepEqual(seen([41, 2, 59.9], UP), ['Culvert', 'top', 'asphalt'])
  assert.deepEqual(seen([41, -3, 59.3], SOUTH), ['Culvert', 'head wall', 'concrete'])
  assert.deepEqual(seen([41, 2, 59.1], DOWN), ['Culvert', 'roof', 'concrete'])
  assert.deepEqual(seen([20, 4, 59.9], UP), ['Ground', 'lane', 'asphalt'])
  assert.deepEqual(seen([-57.7, 0, 58], [1, 0, 0]), ['Ground', 'abutment', 'concrete'])
  assert.deepEqual(seen([41, 20, 58.3], UP), ['Water', 'water', 'water'])

  const pier = click(ctx, [-49.1, 0, 57.5], [-1, 0, 0])
  assert.deepEqual([pier.block, pier.class, pier.material, pier.rowKey], ['Bridge', 'wall', 'concrete', 'river/1'])
})

test('bridge: the culvert follows the brook, and a roof that is too high for the road is an error that says what is missing', () => {
  const {ctx} = bridges()
  const road = click(ctx, [41, 2, 59.9], UP)
  undoGroup(ctx, 'Move the brook', () => [39, 31, 37].forEach((x, i) => setValue(VALUES.brook, x, `[${i}].x`)))
  update()
  assert.deepEqual(seen([32, 2, 59.8], UP), ['Culvert', 'top', 'asphalt'])
  assert.deepEqual(seen([41, 2, 59.7], UP), ['Ground', 'lane', 'asphalt'])
  assert.equal(click(ctx, [32, 2, 59.8], UP).placement, road.placement, 'the culvert keeps its key')
  cdcc.undo(ctx)
  update()

  setValue(VALUES.freeHeight, 1.4)
  for (const run of updateGenerated(ctx)) {
    assert.equal(run.state, run.name === 'Culvert' ? 'Failed' : 'Ready', run.name)
    if (run.name === 'Culvert') assert.match(run.error, /the culvert "river B": the road is too low for a roof.*has to be 0\.26 m higher/)
  }
  setValue(VALUES.culvertRoom, 2.1)
  update()
  near(click(ctx, [41, 2, 60.5], UP).point[2], road.point[2] + 0.6, 'the road', 0.01)
  cdcc.undo(ctx)
  cdcc.undo(ctx)
  update()
  assert.deepEqual(click(ctx, [41, 2, 59.9], UP).point, road.point)
})

test('bridge: only parts that are meant to stand in each other do', () => {
  const {ctx} = bridges()
  const pairs = (tolerance?: number) => {
    const {notCompared, undecided, skipped, groups} = generatedOverlaps(ctx, {tolerance})
    assert.deepEqual([notCompared, undecided, skipped], [[], [], []])
    return groups.map((g) => [g.tableA, g.tableB].sort().join(' and ')).sort()
  }
  const meant = ['deck and piers', 'piers and tile', 'piers and water', 'tile and water']
  assert.deepEqual(pairs(), ['culvert and tile', 'deck and piers', 'deck and tile', ...meant.slice(1)])
  /* The deck and the culvert go 5 cm into the walls beside them. */
  assert.deepEqual(pairs(0.06), meant)
})

/** Metres a pixel of the cut views. */
const PIXEL = 0.05
/** The cut at `at` from the side that `side` names, 20 x 8 m around `middle`, seen straight on. */
function cutView(side: string, at: number, eye: Vec, middle: Vec) {
  const {ctx, objects} = bridges()
  using s = settings(400, 160) as RenderSettings & {orthographic: boolean; orthoHeight: number; farClip: number}
  s.cameraFrom = 'settings'
  s.lookFrom(...eye, ...middle)
  s.orthographic = true
  s.orthoHeight = 160 * PIXEL
  s.farClip = 1000
  s.depth = true
  ok(s.cutAt(side, at))
  const r: RenderResult = rendered(renderer()(hostOf(ctx), s))
  const names = new Map(Object.entries(objects).map(([name, object]) => [object.text, name as Part]))
  return {
    [Symbol.dispose]: () => r[Symbol.dispose](),
    /** What is cut at a pixel, or 'open'. */
    at: (x: number, y: number) => (r.isCut(x, y) ? (names.get(r.objectOf(r.idAt(x, y))) as Part) : 'open'),
    position: (x: number, y: number) => values(r.positionAt(x, y)),
  }
}
/** Neighbours that show the same, as one entry with their number. */
function runsOf(shown: string[]) {
  const runs: [string, number][] = []
  for (const what of shown) {
    const last = runs.at(-1)
    if (last?.[0] === what) last[1]++
    else runs.push([what, 1])
  }
  return runs
}
const range = (from: number, to: number) => Array.from({length: to - from}, (_, i) => from + i)

test('render: a cut along the brook shows the open tunnel over the water, between filled concrete and earth', {skip: gpu}, () => {
  using view = cutView('right', 40.9, [140, 2, 58], [40, 2, 58])
  for (const x of range(0, 400).filter((column) => column % 5 === 0)) {
    const y = view.position(x, 150)[1]
    const runs = runsOf(range(0, 160).map((row) => view.at(x, row)))
    /* The head walls end at y = -2.95 and 7.35 m. */
    const inside = y > -2.8 && y < 7.2
    if (!inside && y > -3.1 && y < 7.5) continue
    const expected = inside ? ['open', 'Culvert', 'open', 'Water', 'Ground'] : ['open', 'Water', 'Ground']
    assert.deepEqual(runs.map(([what]) => what), expected, `at y = ${y}`)
    near(runs.at(-2)![1] * PIXEL, 0.42, `the water at y = ${y}`, 0.12)
    if (inside) near(runs[2][1] * PIXEL, FREE_HEIGHT, `the tunnel at y = ${y}`, 0.08)
  }
})

test('render: a cut along the road shows the tunnel closed on both sides and above', {skip: gpu}, () => {
  using view = cutView('front', 2, [41, -100, 58], [41, 2, 58])
  const row = (z: number) => runsOf(range(0, 400).map((x) => view.at(x, Math.round((62 - z) / PIXEL))))
  assert.deepEqual(row(59.5).map(([what]) => what), ['Ground', 'Culvert', 'Ground'], 'the roof')
  const tunnel = row(59)
  assert.deepEqual(tunnel.map(([what]) => what), ['Ground', 'open', 'Ground'], 'the tunnel')
  near(tunnel[1][1] * PIXEL, 6, 'the width of the tunnel', 0.15)
  assert.deepEqual(row(58.2).map(([what]) => what), ['Ground', 'Water', 'Ground'], 'the water')
})

test('render: the road goes on over bridge and culvert, and no inside is seen from any side', {skip: gpu}, () => {
  const {ctx, objects} = bridges()
  const views: [Vec, Vec][] = [[[0, 0, 300], [0, 0.01, 0]], [[-48, -40, 58], [-48, 0, 58]], [[41, -20, 59], [41, 2, 59]], [[42.5, 25, 59.5], [41, 2, 59]], [[150, 120, 120], [0, 0, 58]]]
  for (const [eye, target] of views) {
    using s = settings(360, 360) as RenderSettings & {farClip: number}
    s.cameraFrom = 'settings'
    s.lookFrom(...eye, ...target)
    s.farClip = 1000
    s.backFaces = 'marked'
    using r = rendered(renderer()(hostOf(ctx), s))
    assert.equal(r.backFacePixels, 0, `from ${eye}`)
  }
  /* A strip along the road's middle, from above. Its line is between y = -6 and 4 m. */
  for (const [part, from, to] of [['Bridge', -60, -36], ['Culvert', 35, 47]] as const) {
    using s = settings(200, 20) as RenderSettings & {orthographic: boolean; orthoHeight: number; farClip: number}
    const y = part === 'Bridge' ? -1 : 2
    s.cameraFrom = 'settings'
    s.lookFrom((from + to) / 2, y, 200, (from + to) / 2, y, 0)
    s.orthographic = true
    s.orthoHeight = (to - from) / 10
    s.farClip = 1000
    s.depth = true
    using r = rendered(renderer()(hostOf(ctx), s))
    const shown = new Set<string>()
    for (let b = 0; b < 20; b++) for (let a = 0; a < 200; a++) {
      shown.add(r.objectOf(r.idAt(a, b)))
      assert.ok(values(r.positionAt(a, b))[2] > 59, `a hole beside the ${part} at ${a} ${b}`)
    }
    assert.deepEqual([...shown].sort(), [objects.Ground.text, objects[part].text].sort())
  }
})
