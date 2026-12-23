/**
 * Making complexes from TS (docs/plans/2026-12-22-script-geometry.md, stage 3): `makeComplex` from typed arrays and
 * subarrays, a face with a hole walked through a view, undo and redo, and refusals that name the face.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {makeComplex, topology} from 'forgedcc-script'

import {open} from './support.ts'

/* A box [0,2]^3: corner i at bits x | y << 1 | z << 2, each face counter-clockwise from outside. */
const corners = new Float64Array(24)
for (let i = 0; i < 8; i++) corners.set([(i & 1) * 2, ((i >> 1) & 1) * 2, ((i >> 2) & 1) * 2], 3 * i)
const boxLoops = Uint32Array.from([0, 2, 3, 1, 4, 5, 7, 6, 0, 1, 5, 4, 2, 6, 7, 3, 0, 4, 6, 2, 1, 3, 7, 5])
const fours = Uint32Array.from([4, 4, 4, 4, 4, 4])

test('makeComplex: a box from a Float64Array, with its object and keys in input order', () => {
  using session = open()
  const ctx = session.ctx
  const made = makeComplex(ctx, {positions: corners, loops: boxLoops, loopSizes: fours}, {name: 'Box', origin: [1, 2, 3]})
  assert.ok(made.object instanceof cdcc.Ref && made.complex instanceof cdcc.Ref)
  assert.deepEqual(made.warnings, [])
  const keys = made.faceKeys()
  assert.equal(keys.length, 6)
  assert.equal(made.vertKeys().length, 8)
  const t = topology(ctx, 'Box')
  assert.equal(t.count('face'), 6)
  /* face i of the input is the face with key i */
  for (let i = 0; i < 6; i++) {
    const got = cdcc.get(ctx, `complexes["Box"].faces["${keys[i]}"].vertKeys`) as string[]
    const want = Array.from(boxLoops.subarray(4 * i, 4 * i + 4), (v) => made.vertKeys()[v])
    assert.deepEqual(new Set(got), new Set(want))
  }
  assert.deepEqual(cdcc.get(ctx, 'complexes["Box"].origin'), [1, 2, 3])
  /* the same seed gives the same keys */
  const again = makeComplex(ctx, {positions: corners, loops: boxLoops, loopSizes: fours}, {name: 'Again', seed: 'Box'})
  assert.deepEqual(again.faceKeys(), keys)
})

test('makeComplex: arrays from subarrays of bigger buffers', () => {
  using session = open()
  const ctx = session.ctx
  const big = new Float64Array(100)
  big.set(corners, 7)
  const loopsBig = new Uint32Array(40)
  loopsBig.set(boxLoops, 3)
  const made = makeComplex(ctx, {positions: big.subarray(7, 31), loops: loopsBig.subarray(3, 27), loopSizes: [4, 4, 4, 4, 4, 4]}, {name: 'Sub'})
  assert.equal(made.faceKeys().length, 6)
  const v = cdcc.get(ctx, `complexes["Sub"].verts["${made.vertKeys()[7]}"].co`)
  assert.deepEqual(v, [2, 2, 2])
})

test('makeComplex: a sheet with a hole, walked through a view', () => {
  using session = open()
  const ctx = session.ctx
  /* stored hole first: the view and the members still give the outer loop first */
  const positions = [3, 3, 0, 3, 7, 0, 7, 7, 0, 7, 3, 0, 0, 0, 0, 10, 0, 0, 10, 10, 0, 0, 10, 0]
  const made = makeComplex(ctx, {positions, loops: [0, 1, 2, 3, 4, 5, 6, 7], loopSizes: [4, 4], faceLoops: [2]}, {name: 'Sheet'})
  const t = topology(ctx, 'Sheet')
  const [face] = [...t.faces()]
  assert.equal(face.key(), made.faceKeys()[0])
  const loops = [...face.loops()]
  assert.equal(loops.length, 2)
  assert.ok(loops[0].isOuter && !loops[1].isOuter)
  assert.deepEqual(new Set([...loops[0].verts()].map((v) => v.key())), new Set(made.vertKeys().slice(4)))
  assert.deepEqual(cdcc.get(ctx, `complexes["Sheet"].faces["${face.key()}"].loopSizes`), [4, 4])
  assert.equal([...t.edges()].length, 8)
})

test('makeComplex: undo removes the complex and its object; redo brings them back with their keys', () => {
  using session = open()
  const ctx = session.ctx
  const before = Number(cdcc.get(ctx, 'scene.objects.length'))
  const made = makeComplex(ctx, {positions: corners, loops: boxLoops, loopSizes: fours}, {name: 'Box'})
  assert.equal(cdcc.get(ctx, 'complexes.length'), 1)
  assert.equal(Number(cdcc.get(ctx, 'scene.objects.length')), before + 1)
  cdcc.undo(ctx)
  assert.equal(cdcc.get(ctx, 'complexes.length'), 0)
  assert.equal(Number(cdcc.get(ctx, 'scene.objects.length')), before)
  cdcc.redo(ctx)
  assert.equal(Number(cdcc.get(ctx, 'scene.objects.length')), before + 1)
  assert.deepEqual([...topology(ctx, 'Box').faces()].map((f) => f.key()).sort(), made.faceKeys().sort())
})

test('makeComplex: refusals name what is wrong, and make nothing', () => {
  using session = open()
  const ctx = session.ctx
  const bent = Float64Array.from(corners)
  bent[3 * 7 + 2] = 2.5
  assert.throws(() => makeComplex(ctx, {positions: bent, loops: boxLoops, loopSizes: fours}), /face 1: /)
  const wrong = Uint32Array.from(boxLoops)
  wrong[9] = 8
  assert.throws(() => makeComplex(ctx, {positions: corners, loops: wrong, loopSizes: fours}), /corner 9 names vertex 8/)
  assert.throws(() => makeComplex(ctx, {positions: corners, loops: boxLoops, loopSizes: [4, 4, 4]}), /loopSizes add up to 12/)
  assert.equal(cdcc.get(ctx, 'complexes.length'), 0)
  /* the bent box is accepted when faces may project */
  makeComplex(ctx, {positions: bent, loops: boxLoops, loopSizes: fours}, {name: 'Bent', projectable: true})
  assert.equal(cdcc.get(ctx, 'complexes.length'), 1)
  /* no object, no ids */
  const bare = makeComplex(ctx, {positions: corners, loops: boxLoops, loopSizes: fours}, {name: 'Bare', object: false, returnIds: false})
  assert.equal(bare.object, undefined)
  assert.equal(bare.vertIds, undefined)
  assert.deepEqual(bare.faceKeys(), [])
})
