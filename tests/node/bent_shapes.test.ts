/**
 * Shapes that a procedural graph twists and bends (docs/plans/2026-12-29-graph-bending-in-forgedcc.md): a tower and a terrace,
 * both with windows, drawn, picked, given another angle, undone, saved and loaded, and what averaged normals do to them.
 * Whether the shapes are right is tested in UberTopo.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {Session, type Context} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'
import {pickKey, shadeFlat, shadeSmooth, updateGenerated} from 'forgedcc-script'

import {makeBar, makeTerrace, makeTower, paintBent, rectangle, type Made} from './bent_maker.ts'
import {differing, faceOf, gpu, hostOf, ok, open, renderer, rendered, settings, values, type RenderResult, type RenderSettings} from './support.ts'

/** The document as a file, loaded into a new one. */
function reopened(ctx: Context) {
  const {bytes} = cdcc.saveLibrary(ctx)
  const host = fd.newEmptyDocument() as Host
  const session = new Session(host, fd.context(host) as Context)
  cdcc.loadLibrary(session.ctx, bytes)
  ok(fd.useFirstScene(host))
  return session
}
function update(ctx: Context) {
  for (const run of updateGenerated(ctx)) assert.deepEqual([run.state, run.error], ['Ready', ''], run.name)
}

const SIZE = 200
/** What a view from the south shows: 40 m around (x, z), `SIZE` pixels wide. */
interface Middle {
  x: number
  z: number
}
const viewOf = ({x, z}: Middle): cdcc.ViewSpec => ({
  viewport: [0, 0, SIZE, SIZE],
  view: [1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 0, -x, -z, -80, 1],
  proj: [0.05, 0, 0, 0, 0, 0.05, 0, 0, 0, 0, -0.01, 0, 0, 0, 0, 1],
  ortho: true,
})
/** The same view as a render. */
function drawn(ctx: Context, {x, z}: Middle) {
  using s = settings(SIZE, SIZE) as RenderSettings & {orthographic: boolean; orthoHeight: number}
  s.cameraFrom = 'settings'
  s.lookFrom(x, -80, z, x, 0, z)
  s.orthographic = true
  s.orthoHeight = 40
  s.faces = true
  return rendered(renderer()(hostOf(ctx), s))
}
/** The path and the class of the face in the middle of some pixels, by `X,Y`. Pixels beside the object are left out. */
function picks(ctx: Context, middle: Middle) {
  const found = new Map<string, {path: string; class: string}>()
  const view = viewOf(middle)
  for (let y = 2; y < SIZE; y += 4) {
    for (let x = 2; x < SIZE; x += 4) {
      const hit = pickKey(ctx, view, x + 0.5, y + 0.5)
      if (hit) found.set(`${x},${y}`, {path: hit.path, class: cdcc.get(ctx, `${hit.path}.class`) as string})
    }
  }
  return found
}

/** Each with the angle that it is changed to, and the classes that the view shows. */
const SHAPES: {name: string; make(ctx: Context): Made; other: number; middle: Middle; classes: string[]}[] = [
  {name: 'a twisted tower', make: (ctx) => makeTower(ctx), other: 35, middle: {x: 0, z: 12}, classes: ['pane', 'reveal', 'wall']},
  {name: 'a curved terrace', make: (ctx) => makeTerrace(ctx, {roof: true}), other: 25, middle: {x: 16, z: 6}, classes: ['door', 'reveal', 'roof', 'wall', 'window']},
]
for (const {name, make, other, middle, classes} of SHAPES) {
  test(`bent shapes: the picked faces of ${name} keep their keys at another angle, after undo and in a file`, () => {
    using session = open()
    const ctx = session.ctx
    const {at} = make(ctx)
    update(ctx)
    const before = picks(ctx, middle)
    const seen = new Set([...before.values()].map((face) => face.class))
    assert.deepEqual([...seen].sort(), classes)

    cdcc.set(ctx, at('angle'), other)
    update(ctx)
    for (const face of before.values()) assert.equal(cdcc.get(ctx, `${face.path}.class`), face.class, 'a face of the other angle')
    const turned = picks(ctx, middle)
    const moved = [...before].filter(([where, face]) => turned.get(where)?.path !== face.path)
    assert.ok(moved.length > before.size / 10, `${moved.length} of ${before.size} points show another face`)

    cdcc.undo(ctx)
    assert.deepEqual(picks(ctx, middle), before, 'undone; picking ran the graph')
    using file = reopened(ctx)
    assert.deepEqual(picks(file.ctx, middle), before, 'loaded')
  })

  test(`render: ${name} is closed, shows the faces that a pick gives, and comes back after undo and from a file`, {skip: gpu}, () => {
    using session = open()
    const ctx = session.ctx
    const {name: block, at} = make(ctx)
    paintBent(ctx)
    using first = drawn(ctx, middle)
    let [same, all] = [0, 0]
    for (const [where, face] of picks(ctx, middle)) {
      const [x, y] = where.split(',').map(Number)
      const ref = first.faceAt(x, y)
      all++
      if (ref && faceOf(ctx, block, ref).path === face.path) same++
    }
    assert.ok(all > 300 && same > 0.98 * all, `${same} of ${all} points`)
    {
      using s = settings(SIZE, SIZE)
      s.cameraFrom = 'settings'
      s.lookFrom(middle.x - 25, -45, 30, middle.x, 0, middle.z)
      s.backFaces = 'marked'
      using r = rendered(renderer()(hostOf(ctx), s))
      assert.equal(r.backFacePixels, 0, 'the inside is seen')
    }

    cdcc.set(ctx, at('angle'), other)
    using turned = drawn(ctx, middle)
    assert.ok(differing(first, turned) > 1000)
    cdcc.undo(ctx)
    using undone = drawn(ctx, middle)
    assert.equal(differing(first, undone), 0, 'undone')
    using file = reopened(ctx)
    using loaded = drawn(file.ctx, middle)
    assert.equal(differing(first, loaded), 0, 'loaded')
    assert.equal(loaded.faceAt(SIZE / 2, SIZE / 2), first.faceAt(SIZE / 2, SIZE / 2))
  })
}

/** The degrees between the normals of neighbouring pixels on the object. */
function steps(r: RenderResult) {
  const normals = Array.from({length: r.width * r.height}, (_, i) => {
    const [x, y] = [i % r.width, Math.floor(i / r.width)]
    return r.hit(x, y) ? values(r.normalAt(x, y)) : undefined
  })
  const all: number[] = []
  const add = (a?: number[], b?: number[]) => {
    if (a && b) all.push((Math.acos(Math.min(1, a[0] * b[0] + a[1] * b[1] + a[2] * b[2])) * 180) / Math.PI)
  }
  normals.forEach((n, i) => {
    if (i % r.width) add(normals[i - 1], n)
    add(normals[i - r.width], n)
  })
  return all
}
const between = (all: number[], low: number, high: number) => all.filter((angle) => angle >= low && angle < high).length

test('render: averaged normals hide the folds of a twisted bar from 45 degrees on, and keep its corners', {skip: gpu}, (t) => {
  using session = open()
  const ctx = session.ctx
  /* The two triangles of a band meet at about angle × width / length = 36 degrees, whatever the number of bands. */
  const {object} = makeBar(ctx, 'Bar', rectangle(0.3, 0.3), 1.5, {op: 'twist', angle: 180, bands: 18})
  paintBent(ctx)
  const look = () => {
    using s = settings(160, 240)
    s.cameraFrom = 'settings'
    s.lookFrom(-1.3, -2.2, 0.9, 0, 0, 0.75)
    s.normals = true
    using r = rendered(renderer()(hostOf(ctx), s))
    return steps(r)
  }
  const count = (all: number[]) => [between(all, 10, 60), between(all, 60, 181)]
  const flat = count(look())
  shadeSmooth(ctx, object)
  const usual = count(look())
  shadeSmooth(ctx, object, 45)
  const smooth = count(look())
  shadeFlat(ctx, object)
  assert.deepEqual(count(look()), flat)
  t.diagnostic(`folds and corners: flat ${flat}, at 25 degrees ${usual}, at 45 degrees ${smooth}`)
  assert.ok(flat[0] > 500 && flat[1] > 100)
  assert.deepEqual(usual, flat, '25 degrees are less than the folds')
  assert.ok(smooth[0] < flat[0] / 40)
  assert.equal(smooth[1], flat[1], 'the corners')
})

test('render: averaged normals hide the bands of a terrace at 25 degrees, and keep its edges', {skip: gpu}, (t) => {
  using session = open()
  const ctx = session.ctx
  const {object} = makeTerrace(ctx, {roof: true})
  paintBent(ctx)
  const look = () => {
    using s = settings(320, 200)
    s.cameraFrom = 'settings'
    s.lookFrom(-2, -30, 13, 16.5, 9, 3.5)
    s.normals = true
    using r = rendered(renderer()(hostOf(ctx), s))
    return steps(r)
  }
  const count = (all: number[]) => [between(all, 4, 30), between(all, 30, 181)]
  const flat = count(look())
  shadeSmooth(ctx, object)
  const smooth = count(look())
  t.diagnostic(`bands and edges: flat ${flat}, at 25 degrees ${smooth}`)
  assert.ok(flat[0] > 200 && flat[1] > 200)
  assert.ok(smooth[0] < flat[0] / 10)
  assert.equal(smooth[1], flat[1], 'the corners, reveals and the edges of the roof')
})
