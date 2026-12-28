/**
 * Making and moving complexes from TS (docs/plans/2026-12-22-script-geometry.md, stages 3 and 4): `makeComplex` from
 * typed arrays and subarrays, a face with a hole walked through a view, undo and redo, refusals that name the face,
 * and inputs one make doesn't pass to the next; `setPositions` by keys and by ids, as one undo step, leaving the old
 * view stale; and columns (stage 5): one added, written from a typed array and read back, the wrong typed array
 * refused, and UVs read by a layout's name after an unwrap.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {StaleView, ensureColumn, listColumns, makeComplex, readColumn, setColumn, setPositions, topology, uvCoords} from 'forgedcc-script'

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

test('complexes[i], length and names follow every make, deletion, renaming, undo and redo', () => {
  using session = open()
  const ctx = session.ctx
  /* Read after every step: forgedcc keeps the list between reads. */
  const names = () => Array.from({length: Number(cdcc.get(ctx, 'complexes.length'))}, (_, i) => String(cdcc.get(ctx, `complexes[${i}].name`)))
  const make = (name: string) => makeComplex(ctx, {positions: corners, loops: boxLoops, loopSizes: fours}, {name}).complex as cdcc.Ref
  assert.deepEqual(names(), [])
  const [a, b] = [make('A'), make('B')]
  assert.deepEqual(names(), ['A', 'B'])
  make('C')
  assert.deepEqual(names(), ['A', 'B', 'C'])
  cdcc.run(ctx, 'core.block.rename', {block: a, name: 'D'})
  assert.deepEqual(names(), ['D', 'B', 'C'])
  assert.equal((cdcc.get(ctx, 'complexes["D"]') as cdcc.Ref).text, a.text)
  assert.equal((cdcc.get(ctx, 'complexes[1]') as cdcc.Ref).text, b.text)
  cdcc.undo(ctx)
  cdcc.undo(ctx)
  assert.deepEqual(names(), ['A', 'B'])
  assert.throws(() => cdcc.get(ctx, 'complexes[2]'))
  cdcc.redo(ctx)
  assert.deepEqual(names(), ['A', 'B', 'C'])
  for (const other of ['A', 'B', 'C']) assert.ok(cdcc.get(ctx, `complexes["${other}"]`) instanceof cdcc.Ref)
  /* Another document has its own. */
  using second = open()
  assert.equal(cdcc.get(second.ctx, 'complexes.length'), 0)
  assert.deepEqual(names(), ['A', 'B', 'C'])
})

test('complexes[i]: a document opened after another is closed lists its own', () => {
  /* The same edits each time, so a later Library can have an earlier one's address and epoch. */
  for (let i = 0; i < 20; i++) {
    using session = open()
    const ctx = session.ctx
    const {complex} = makeComplex(ctx, {positions: corners, loops: boxLoops, loopSizes: fours}, {name: `C${i}`})
    assert.equal(cdcc.get(ctx, 'complexes.length'), 1)
    assert.equal(cdcc.get(ctx, 'complexes[0].name'), `C${i}`)
    assert.equal((cdcc.get(ctx, 'complexes[0]') as cdcc.Ref).text, (complex as cdcc.Ref).text)
  }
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

test('makeComplex: one make passes none of its inputs to the next', () => {
  using session = open()
  const ctx = session.ctx
  const mesh = {positions: corners, loops: boxLoops, loopSizes: fours}
  const a = makeComplex(ctx, mesh, {name: 'A', seed: 'X', weld: true, location: [5, 0, 0]})
  /* without a seed, each derives its ids from its own name */
  assert.deepEqual(makeComplex(ctx, mesh, {name: 'X'}).faceKeys(), a.faceKeys())
  assert.notDeepEqual(makeComplex(ctx, mesh, {name: 'C'}).faceKeys(), a.faceKeys())
  /* explicit ids, then none */
  const d = makeComplex(ctx, {...mesh, vertIds: a.vertIds, faceIds: a.faceIds}, {name: 'D'})
  assert.deepEqual(d.vertKeys(), a.vertKeys())
  assert.notDeepEqual(makeComplex(ctx, mesh, {name: 'E'}).vertKeys(), a.vertKeys())
})

test('setPositions: the top face up from a script, by keys and by ids; undo, redo and the stale view', () => {
  using session = open()
  const ctx = session.ctx
  const made = makeComplex(ctx, {positions: corners, loops: boxLoops, loopSizes: fours}, {name: 'Box'})
  const top = [4, 5, 6, 7] /* the corners with z = 2 */
  const keys = top.map((c) => made.vertKeys()[c])
  const at = (z: number) => {
    const out = new Float64Array(12)
    top.forEach((c, j) => out.set([(c & 1) * 2, ((c >> 1) & 1) * 2, z], 3 * j))
    return out
  }
  const co = (key: string) => cdcc.get(ctx, `complexes["Box"].verts["${key}"].co`)
  const old = topology(ctx, 'Box')

  const {version} = setPositions(ctx, 'Box', keys, at(3), {expectVersion: old.version})
  assert.equal(version, Number(cdcc.get(ctx, 'complexes["Box"].version')))
  assert.deepEqual(co(keys[3]), [2, 2, 3])
  /* the old view is stale and says so; a new one has the move */
  assert.equal(old.isCurrent(), false)
  assert.throws(() => old.positions(), StaleView)
  const now = topology(ctx, 'Box')
  assert.notEqual(now, old)
  const p = now.positions()
  assert.equal(Math.max(...Array.from({length: now.rows.vert}, (_, r) => p[3 * r + 2])), 3)

  /* one undo step */
  cdcc.undo(ctx)
  assert.deepEqual(co(keys[3]), [2, 2, 2])
  cdcc.redo(ctx)
  assert.deepEqual(co(keys[3]), [2, 2, 3])

  /* by ids: the four top corners are made.vertIds' rows 4 to 7 */
  setPositions(ctx, 'Box', made.vertIds!.subarray(64, 128), at(4))
  assert.deepEqual(co(keys[0]), [0, 0, 4])

  /* turned by its corners: rounding doesn't bend a face */
  const [c, s] = [Math.cos(0.7), Math.sin(0.7)]
  const turned = Array.from({length: 8}, (_, i) => {
    const [x, y, z] = [corners[3 * i], corners[3 * i + 1], corners[3 * i + 2] * 2]
    return [c * x - s * z, y, s * x + c * z]
  })
  setPositions(ctx, 'Box', made.vertKeys(), turned.flat())
  cdcc.undo(ctx)

  /* refusals change nothing */
  assert.throws(() => setPositions(ctx, 'Box', keys, at(5), {expectVersion: old.version}), /the complex moved on/)
  assert.throws(() => setPositions(ctx, 'Box', [keys[0]], [0, 0, 9]), /NonPlanarFace at face [0-9a-f]{32}/)
  assert.throws(() => setPositions(ctx, 'Box', [keys[0], keys[0]], at(5).subarray(0, 6)), /is given twice/)
  assert.throws(() => setPositions(ctx, 'Nobody', keys, at(5)), /no complex named "Nobody"/)
  assert.deepEqual(co(keys[0]), [0, 0, 4])
})

test('columns: an f32 face column from a Float32Array, read back by keys and whole; the wrong typed array refused', () => {
  using session = open()
  const ctx = session.ctx
  const made = makeComplex(ctx, {positions: corners, loops: boxLoops, loopSizes: fours}, {name: 'Box'})
  const faces = made.faceKeys()
  assert.equal(ensureColumn(ctx, 'Box', 'faces', 'heat', 'f32', [0.5]), true)
  assert.equal(ensureColumn(ctx, 'Box', 'faces', 'heat', 'f32'), false)
  assert.throws(() => ensureColumn(ctx, 'Box', 'faces', 'heat', 'f64'), /of type f32, not f64/)
  const heat = listColumns(ctx, 'Box').find((c) => c.domain === 'faces' && c.name === 'heat')
  assert.deepEqual(heat, {domain: 'faces', name: 'heat', type: 'f32', size: 4, writable: true})
  assert.equal(listColumns(ctx, 'Box').find((c) => c.domain === 'verts' && c.name === 'pos')?.writable, false)

  const version = setColumn(ctx, 'Box', 'faces', 'heat', [faces[1], faces[4]], Float32Array.from([1.25, -3]))
  assert.equal(version, Number(cdcc.get(ctx, 'complexes["Box"].version')))
  const some = readColumn(ctx, 'Box', 'faces', 'heat', {elements: [faces[4], faces[1], faces[0]]})
  assert.ok(some.values instanceof Float32Array)
  assert.deepEqual(Array.from(some.values), [-3, 1.25, 0.5])
  assert.equal(some.version, version)
  /* whole: one value a row, as a view's rows */
  const t = topology(ctx, 'Box')
  const whole = readColumn(ctx, 'Box', 'faces', 'heat', {expectVersion: t.version})
  assert.equal(whole.values.length, t.rows.face)
  assert.deepEqual(new Set(Array.from(whole.values)), new Set([0.5, 1.25, -3]))
  /* by ids */
  setColumn(ctx, 'Box', 'faces', 'heat', made.faceIds!.subarray(0, 16), Float32Array.from([7]))
  assert.deepEqual(Array.from(readColumn(ctx, 'Box', 'faces', 'heat', {elements: [faces[0]]}).values), [7])
  /* each write is one undo step */
  cdcc.undo(ctx)
  assert.deepEqual(Array.from(readColumn(ctx, 'Box', 'faces', 'heat', {elements: [faces[0]]}).values), [0.5])

  /* an f64 column given a Float32Array twice as long: the byte count would pass, the type doesn't */
  ensureColumn(ctx, 'Box', 'faces', 'mass', 'f64')
  assert.throws(() => setColumn(ctx, 'Box', 'faces', 'mass', [faces[0]], new Float32Array(2)), /takes a Float64Array, not a Float32Array/)
  assert.throws(() => setColumn(ctx, 'Box', 'faces', 'heat', [faces[0]], new Float32Array(2)), /2 values for 1 elements/)
  ensureColumn(ctx, 'Box', 'faces', 'flag', 'bool')
  assert.throws(() => setColumn(ctx, 'Box', 'faces', 'flag', [faces[0]], Uint8Array.from([2])), /values\[0\] is 2: a bool is 0 or 1/)
  assert.throws(() => setColumn(ctx, 'Box', 'verts', 'pos', made.vertKeys().slice(0, 1), new Float64Array(3)), /setPositions/)
})

test('columns: UVs by a layout\'s name after an unwrap, "UVMap" and "UVMap.001"', () => {
  using session = open()
  const ctx = session.ctx
  makeComplex(ctx, {positions: corners, loops: boxLoops, loopSizes: fours}, {name: 'Box'})
  const block = cdcc.get(ctx, 'complexes["Box"]') as cdcc.Ref
  for (const layout of ['UVMap', 'UVMap.001']) cdcc.run(ctx, 'ubertopo.complex.unwrap', {block, layout})
  const t = topology(ctx, 'Box')
  for (const layout of ['UVMap', 'UVMap.001']) {
    const {version, coords} = uvCoords(ctx, 'Box', layout)
    assert.equal(version, t.version)
    assert.equal(coords.length, 2 * t.rows.coedge)
    /* every live coedge has a corner UV, in [0, 1] */
    for (let r = 0; r < t.rows.coedge; r++) {
      if (!t.live('coedge', r)) continue
      for (const x of [coords[2 * r], coords[2 * r + 1]]) assert.ok(x >= 0 && x <= 1, `coedge ${r}: ${x}`)
    }
  }
  const stored = listColumns(ctx, 'Box').find((c) => c.layout === 'UVMap.001' && c.role === 'coord')
  assert.equal(stored?.name, 'uv.UVMap%2E001.coord')
  assert.equal(stored?.writable, false)
  assert.throws(() => uvCoords(ctx, 'Box', 'Nope'), /no UV layout "Nope"/)
})
