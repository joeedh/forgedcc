/**
 * Placed parts that follow a twisted or a bent shape (placed_maker.ts): clicks on three sides of each part say where it is and
 * how it is turned, and these are compared with numbers that this file computes from the angle. And the bottom of a solid
 * block, which is seen from below.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'
import {pickKey, updateGenerated} from 'forgedcc-script'

import {block, finish, makeObject, painted, paintBent, place, rectangle, TERRACE, TOWER, type Made} from './bent_maker.ts'
import {makePlacedTerrace, makePlacedTower, TERRACE_ROWS, TOWER_ROWS, type Row} from './placed_maker.ts'
import type {Vec} from './stand_maker.ts'
import {gpu, hostOf, open, rendered, renderer, settings, values} from './support.ts'

/** @p a, and @p amount times @p b. */
const plus = (a: Vec, b: Vec, amount: number) => a.map((v, i) => v + amount * b[i]) as Vec
const cross = (a: Vec, b: Vec): Vec => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
/** Turned about z by an angle in radians. */
const turned = ([x, y, z]: Vec, angle: number): Vec => [x * Math.cos(angle) - y * Math.sin(angle), x * Math.sin(angle) + y * Math.cos(angle), z]

/** Where a place of the straight shape goes, and the angle by which a part there turns. */
type Moved = (at: Vec, radians: number) => {at: Vec; angle: number}
const between = (a: Vec, b: Vec, share: number) => plus(a, plus(b, a, -1), share)
/** A twist about z, with a cut at each floor. Between two cuts an upright edge is straight, and the angle grows steadily. */
const twisted: Moved = (at, radians) => {
  const storey = at[2] / TOWER.height
  const k = Math.floor(storey)
  const step = radians / TOWER.storeys
  return {at: between(turned(at, step * k), turned(at, step * (k + 1)), storey - k), angle: step * storey}
}
/** A bend from x towards y. The cuts lie on circles, and between two of them everything is straight. */
const bent: Moved = ([x, y, z], radians) => {
  const {length, bands} = TERRACE
  const radius = length / radians
  const cut = (k: number): Vec => [(radius - y) * Math.sin((radians * k) / bands), radius - (radius - y) * Math.cos((radians * k) / bands), z]
  if (x < 0) return {at: [x, y, z], angle: 0}
  if (x > length) return {at: plus(cut(bands), turned([1, 0, 0], radians), x - length), angle: radians}
  const band = (x * bands) / length
  const k = Math.floor(band)
  if (band === k) return {at: cut(k), angle: (radians * k) / bands}
  return {at: between(cut(k), cut(k + 1), band - k), angle: (radians * (k + 0.5)) / bands}
}

/** What a click shows that looks at @p target from 30 cm away, against the direction @p normal. */
function click(ctx: Context, target: Vec, normal: Vec) {
  const right: Vec = Math.abs(normal[2]) > 0.5 ? [1, 0, 0] : cross([0, 0, 1], normal)
  const up = cross(normal, right)
  const eye = plus(target, normal, 0.3)
  const to = (axis: Vec) => -axis.reduce((sum, v, i) => sum + v * eye[i], 0)
  const hit = pickKey(ctx, {
    viewport: [0, 0, 33, 33],
    view: [0, 1, 2].flatMap((i) => [right[i], up[i], normal[i], 0]).concat(to(right), to(up), to(normal), 1),
    proj: [20, 0, 0, 0, 0, 20, 0, 0, 0, 0, -0.1, 0, 0, 0, 0, 1],
    ortho: true,
  }, 16.5, 16.5)
  assert.ok(hit, `nothing at ${target}`)
  const member = (name: string) => cdcc.get(ctx, `${hit.path}.${name}`)
  return {point: hit.pick.point as Vec, normal: hit.pick.normal as Vec, material: member('material'), class: member('class'), placement: member('placement')}
}
const near = (is: Vec, wanted: Vec, tolerance: number, what: string) =>
  assert.ok(Math.hypot(...plus(is, wanted, -1)) < tolerance, `${what}: ${is.map((v) => v.toFixed(4))}, and not ${wanted.map((v) => v.toFixed(4))}`)

/** Checks each part of the rows from the front, from a side and from below, and the wall beside the first ones. Returns the parts' ids. */
function checkParts(ctx: Context, rows: Row[], move: Moved, degrees: number, wall: {rows: number; beside: number; up: number}) {
  const ids: unknown[] = []
  rows.forEach(({count, from, step, out: straight, box, material}, r) => {
    for (let i = 0; i < count; i++) {
      const {at, angle} = move(plus(from, step, i), (degrees * Math.PI) / 180)
      const what = `${degrees} degrees, part ${i} of row ${r}`
      const out = turned(straight, angle)
      const up: Vec = [0, 0, 1]
      const side = cross(up, out)
      const middle = plus(at, up, box.height / 2)
      const sides: [string, Vec, Vec][] = [
        ['front', plus(middle, out, box.far), out],
        ['side', plus(plus(middle, out, (Math.max(box.near, 0) + box.far) / 2), side, box.half), side],
        ['bottom', plus(at, out, box.far - 0.03), [0, 0, -1]],
      ]
      const seen = sides.map(([name, target, normal]) => {
        const hit = click(ctx, target, normal)
        assert.equal(hit.material, material, `${what}, ${name}`)
        near(hit.point, target, 0.001, `${what}, ${name}`)
        near(hit.normal, normal, 0.001, `${what}, normal of the ${name}`)
        return hit.placement
      })
      assert.equal(new Set(seen).size, 1, what)
      ids.push(seen[0])
      if (r >= wall.rows) continue
      const beside = plus(plus(at, side, wall.beside), up, wall.up)
      const hit = click(ctx, beside, out)
      assert.equal(hit.class, 'wall', what)
      near(hit.point, beside, 0.02, `${what}, the wall beside it`)
    }
  })
  return ids
}

const SHAPES: {name: string; make(ctx: Context): Made; rows: Row[]; move: Moved; wall: Parameters<typeof checkParts>[4]}[] = [
  {name: 'balconies and lamps follow a twisted tower', make: (ctx) => makePlacedTower(ctx), rows: TOWER_ROWS, move: twisted, wall: {rows: 2, beside: 1.6, up: 0.02}},
  {name: 'lamps, downpipes and bollards follow a curved terrace', make: (ctx) => makePlacedTerrace(ctx), rows: TERRACE_ROWS, move: bent, wall: {rows: 1, beside: 0.3, up: 0.1}},
]
for (const {name, make, rows, move, wall} of SHAPES) {
  test(`placed parts: ${name}, also at another angle and after undo`, () => {
    using session = open()
    const ctx = session.ctx
    const {at} = make(ctx)
    const check = (degrees: number) => {
      for (const run of updateGenerated(ctx)) assert.deepEqual([run.state, run.error], ['Ready', ''])
      return checkParts(ctx, rows, move, degrees, wall)
    }
    const before = check(60)
    assert.equal(new Set(before).size, rows.reduce((sum, row) => sum + row.count, 0))
    /* One value, to which the shape and all of its parts are linked. */
    cdcc.set(ctx, at('angle'), 35)
    assert.deepEqual(check(35), before, 'the same parts')
    cdcc.undo(ctx)
    assert.deepEqual(check(60), before, 'undone')
  })
}

test('render: a solid block has a bottom, which is seen from below', {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  paintBent(ctx)
  makeObject(ctx, 'Block', (g) => {
    const part = finish(g, painted(g, block(g, rectangle(0.3, 0.3), 1, 0.4), 'iron', {}), 'solid')
    return {items: [place(g, part, g.add('frame.make', 'frame', {at: [0, 0, 1]}))], at: String}
  })
  using s = settings(100, 100)
  s.cameraFrom = 'settings'
  s.lookFrom(0.4, -0.5, 0, 0, 0, 1.1)
  s.backFaces = 'marked'
  s.normals = true
  using r = rendered(renderer()(hostOf(ctx), s))
  assert.equal(r.backFacePixels, 0)
  let bottom = 0
  for (let i = 0; i < 100 * 100; i++) {
    const [x, y] = [i % 100, Math.floor(i / 100)]
    if (r.hit(x, y) && values(r.normalAt(x, y))[2] < -0.99) bottom++
  }
  assert.ok(bottom > 500, `${bottom} pixels of the bottom`)
})
