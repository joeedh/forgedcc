/**
 * Topology views and their iterators (docs/plans/2026-12-22-script-geometry.md, stage 2), on
 * complexes made by `addSolid` and `addBox`: walks against the live members, stale and gone views,
 * the size check, picks as keys, typed paths, and the times of a big walk.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {typed, type Context} from 'coredcc-script'
import type {Commands, Root} from 'coredcc-gen/forgedcc/paths'
import * as fd from 'coredcc-gen/forgedcc/functions'
import {
  DatapathSource,
  StaleView,
  Topology,
  ViewGone,
  ViewTooLarge,
  keysOf,
  pickKey,
  topology,
} from 'forgedcc-script'

import {hostOf, ok, open} from './support.ts'

const live = (ctx: Context, path: string) => cdcc.get(ctx, path) as string[]

/** A solid from corners and one loop a face. */
function solid(ctx: Context, name: string, xyz: number[], faces: number[][]) {
  ok(fd.addSolid(hostOf(ctx), name, xyz, faces.flat(), faces.map((f) => f.length), 0, 0, 0))
}

/** A box [0,2]^3 as addSolid takes it: corner i at bits x | y << 1 | z << 2. */
const boxCorners = Array.from({length: 8}, (_, i) => [(i & 1) * 2, ((i >> 1) & 1) * 2, ((i >> 2) & 1) * 2]).flat()
const boxFaces = [
  [0, 2, 3, 1],
  [4, 5, 7, 6],
  [0, 1, 5, 4],
  [2, 6, 7, 3],
  [0, 4, 6, 2],
  [1, 3, 7, 5],
]

test('a box: six faces of four corners, and V - E + F = 2', () => {
  using session = open()
  const ctx = session.ctx
  solid(ctx, 'box', boxCorners, boxFaces)
  const t = topology(ctx, 'box')
  const faces = [...t.faces()]
  assert.equal(faces.length, 6)
  for (const f of faces) assert.equal([...f.verts()].length, 4)
  assert.equal(t.count('vert') - t.count('edge') + t.count('face'), 2)
  assert.equal(t.version, cdcc.get(ctx, 'complexes["box"].version'))
})

test("the walks are the live members'", () => {
  using session = open()
  const ctx = session.ctx
  solid(ctx, 'box', boxCorners, boxFaces)
  const t = topology(ctx, 'box')
  const at = (coll: string, key: string) => `complexes["box"].${coll}["${key}"]`
  for (const f of t.faces()) {
    assert.deepEqual([...f.verts()].map((v) => v.key()), live(ctx, `${at('faces', f.key())}.vertKeys`))
    assert.deepEqual([...f.edges()].map((e) => e.key()), live(ctx, `${at('faces', f.key())}.edgeKeys`))
    assert.deepEqual(cdcc.get(ctx, `${at('faces', f.key())}.loopSizes`), [...f.loops()].map((l) => l.size))
  }
  for (const e of t.edges()) {
    assert.deepEqual([...e.faces()].map((f) => f.key()), live(ctx, `${at('edges', e.key())}.faceKeys`))
    assert.deepEqual(e.verts().map((v) => v.key()), live(ctx, `${at('edges', e.key())}.vertKeys`))
    for (const c of e.coedges()) {
      assert.equal(c.edge().row, e.row)
      assert.equal(c.next().vert().row, c.endVert().row)
    }
  }
  for (const v of t.verts()) {
    assert.deepEqual([...v.edges()].map((e) => e.key()), live(ctx, `${at('verts', v.key())}.edgeKeys`))
    assert.deepEqual(v.position(), cdcc.get(ctx, `${at('verts', v.key())}.co`))
    assert.equal([...v.faces()].length, 3)
  }
  /* the keys of a whole column at once */
  assert.deepEqual(new Set(keysOf(t.bytes('faceIds'))), new Set([...t.faces()].map((f) => f.key())))
})

test('an edge of three faces: three walls meeting', () => {
  using session = open()
  const ctx = session.ctx
  /* a floor and two walls on its edge (0,0,0)-(2,0,0): one up, one down */
  const xyz = [0, 0, 0, 2, 0, 0, 2, 2, 0, 0, 2, 0, 2, 0, 2, 0, 0, 2, 2, 0, -2, 0, 0, -2]
  solid(ctx, 'walls', xyz, [
    [0, 1, 2, 3],
    [0, 5, 4, 1],
    [1, 6, 7, 0],
  ])
  const t = topology(ctx, 'walls')
  const shared = [...t.edges()].filter((e) => [...e.faces()].length === 3)
  assert.equal(shared.length, 1)
  const key = shared[0].key()
  assert.deepEqual([...shared[0].faces()].map((f) => f.key()), live(ctx, `complexes["walls"].edges["${key}"].faceKeys`))
})

test('a stale view: an unread column throws, a read one still reads', () => {
  using session = open()
  const ctx = session.ctx
  ok(fd.addBox(hostOf(ctx), 'box', 2))
  const t = topology(ctx, 'box')
  const keys = [...t.faces()].map((f) => f.key())
  assert.ok(t.isCurrent())
  cdcc.set(ctx, `complexes["box"].faces["${keys[0]}"].weight`, 0.5)
  assert.ok(!t.isCurrent())
  assert.throws(() => t.positions(), StaleView)
  assert.deepEqual([...t.faces()].map((f) => f.key()), keys)
  /* topology() gives a new view of the new version */
  const t2 = topology(ctx, 'box')
  assert.notEqual(t2, t)
  assert.ok(t2.version > t.version && t2.isCurrent())
  assert.equal(topology(ctx, 'box'), t2)
})

test('a view of a deleted or renamed complex is gone', () => {
  using session = open()
  const ctx = session.ctx
  ok(fd.addBox(hostOf(ctx), 'box', 2))
  const t = Topology.open(new DatapathSource(ctx, 'box'))
  const block = cdcc.get(ctx, 'complexes["box"]') as cdcc.Ref
  cdcc.run(ctx, 'core.block.rename', {block, name: 'other'})
  assert.throws(() => t.isCurrent(), ViewGone)
  assert.throws(() => new DatapathSource(ctx, 'box'), ViewGone)
  cdcc.undo(ctx)
  assert.ok(t.isCurrent())
})

test('a column over the cap throws ViewTooLarge before it is read', () => {
  using session = open()
  const ctx = session.ctx
  ok(fd.addBox(hostOf(ctx), 'box', 2))
  /* 8 vertices: positions are 192 bytes, ids 128, live 8 */
  const t = Topology.open(new DatapathSource(ctx, 'box', {cap: 150}))
  assert.throws(() => t.positions(), ViewTooLarge)
  assert.equal(t.bytes('vertIds').length, 128)
  assert.equal(t.count('vert'), 8)
})

/** An orthographic view of x and y from -10 to 10, 100 pixels wide, looking down z. */
const at = (x: number, y: number, z: number) => [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1]
const view: cdcc.ViewSpec = {
  viewport: [0, 0, 100, 100],
  view: at(0, 0, -5),
  proj: [0.1, 0, 0, 0, 0, 0.1, 0, 0, 0, 0, -0.05, 0, 0, 0, 0.5, 1],
  ortho: true,
}
const pixel = (x: number, y: number): [number, number] => [50 + x * 5, 50 - y * 5]

test('pickKey: a face, a vertex and nothing on a light', () => {
  using session = open()
  const ctx = session.ctx
  ok(fd.addBox(hostOf(ctx), 'box', 2))
  cdcc.invoke(ctx, "render.light.newObject(name='Lamp' kind='point' location=(6.0, 6.0, 1.0))")
  const t = topology(ctx, 'box')
  const top = [...t.faces()].find((f) => [...f.verts()].every((v) => v.position()[2] === 2))
  assert.ok(top)
  const corner = [...t.verts()].find((v) => v.position().join() === '2,2,2')
  assert.ok(corner)
  const face = pickKey(ctx, view, ...pixel(1, 1), {domains: 1 << 2})
  assert.equal(face?.key, top.key())
  assert.equal(face?.domain, 'face')
  assert.equal(face?.complex, 'box')
  const vert = pickKey(ctx, view, ...pixel(2, 2), {domains: 1 << 0})
  assert.equal(vert?.key, corner.key())
  assert.equal(pickKey(ctx, view, ...pixel(6, 6)), undefined)
  assert.equal(pickKey(ctx, view, ...pixel(-8, -8)), undefined)
})

test('typed paths: the topology members have their kinds', () => {
  using session = open()
  const ctx = session.ctx
  ok(fd.addBox(hostOf(ctx), 'box', 2))
  const doc = typed<Root, Commands>(ctx)
  const v: number | bigint = doc.get('complexes["box"].topology.version')
  assert.equal(Number(v), topology(ctx, 'box').version)
  const ids = doc.get('complexes["box"].topology.vertIds')
  assert.ok(ids instanceof Uint8Array)
  // @ts-expect-error: no such member
  assert.throws(() => doc.get('complexes["box"].topology.noSuchColumn'))
})

test('times: a 10,000-face grid, its view and a face-to-vertex walk', () => {
  using session = open()
  const ctx = session.ctx
  const n = 100
  const xyz: number[] = []
  for (let j = 0; j <= n; j++) for (let i = 0; i <= n; i++) xyz.push(i, j, 0)
  const faces: number[][] = []
  for (let j = 0; j < n; j++) {
    for (let i = 0; i < n; i++) {
      const v = j * (n + 1) + i
      faces.push([v, v + 1, v + n + 2, v + n + 1])
    }
  }
  solid(ctx, 'grid', xyz, faces)
  const t0 = performance.now()
  const t = topology(ctx, 'grid')
  for (const c of ['faceLive', 'faceLoop', 'faceOuterLoop', 'loopNext', 'loopCoedge', 'coedgeNext', 'coedgeVert', 'vertIds'] as const) {
    t.bytes(c)
  }
  const t1 = performance.now()
  let corners = 0
  for (const f of t.faces()) for (const v of f.verts()) corners += v.key().length > 0 ? 1 : 0
  const t2 = performance.now()
  assert.equal(corners, 4 * n * n)
  console.log(`grid of ${n * n} faces: view ${(t1 - t0).toFixed(1)} ms, face-to-vertex walk with keys ${(t2 - t1).toFixed(1)} ms`)
})
