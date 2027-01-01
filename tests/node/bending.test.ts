/**
 * Bending a mesh that exists (UberTopo's plans 2026-12-27-bent-faces and 2026-12-27-mesh-bands): `cutBands`, then
 * `setPositions` with `split`, and `triangulate`. Volumes, places given as distances and as points, faces limited and
 * cut again in another direction, the maps from old faces to new ones, one undo step, saving, and wrong calls.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {Session, type Context, type Ref} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'
import {box, cutBands, cutHole, ensureColumn, idsOf, makeComplex, prism, readColumn, setColumn, setPositions, topology, triangulate, type BandOptions} from 'forgedcc-script'

import {ok, open} from './support.ts'

type Point = [number, number, number]
const block = (ctx: Context, name: string) => cdcc.get(ctx, `complexes[${JSON.stringify(name)}]`) as Ref
const hash = (ctx: Context, name: string) => cdcc.run(ctx, 'ubertopo.complex.contentHash', {block: block(ctx, name)}).hash
const keysNow = (ctx: Context, name: string) => Array.from(topology(ctx, name).faces(), (f) => f.key())

/** From the corners of each loop: right for every flat face, also with holes. */
function volume(ctx: Context, name: string): number {
  let sum = 0
  for (const f of topology(ctx, name).faces()) {
    const [first] = f.verts()
    const p = first.position()
    for (const loop of f.loops()) {
      const at = Array.from(loop.verts(), (v) => v.position())
      at.forEach((a, i) => {
        const b = at[(i + 1) % at.length]
        sum += p[0] * (a[1] * b[2] - a[2] * b[1]) + p[1] * (a[2] * b[0] - a[0] * b[2]) + p[2] * (a[0] * b[1] - a[1] * b[0])
      })
    }
  }
  return sum / 6
}

/** The mesh has no faults and no open edges. */
function sound(ctx: Context, name: string) {
  const {valid, openEdgeCount} = cdcc.run(ctx, 'ubertopo.complex.validate', {block: block(ctx, name)})
  assert.deepEqual([valid, openEdgeCount], [true, 0], name)
}

function move(ctx: Context, name: string, to: (p: Point) => Point) {
  const corners = [...topology(ctx, name).verts()]
  return setPositions(ctx, name, corners.map((v) => v.key()), corners.flatMap((v) => to(v.position())), {split: true})
}
/** Turns what is at the height z by z * `rate`, about the line x = cx, y = cy. */
const twist = (rate: number, cx: number, cy: number) => ([x, y, z]: Point): Point => {
  const [c, s] = [Math.cos(rate * z), Math.sin(rate * z)]
  return [cx + (x - cx) * c - (y - cy) * s, cy + (x - cx) * s + (y - cy) * c, z]
}
/** Bends a plate of this thickness by 90 degrees between x = from and x = to. */
const bend = (from: number, to: number, thick: number) => ([x, y, z]: Point): Point => {
  if (x <= from) return [x, y, z]
  const radius = (to - from) / (Math.PI / 2)
  const angle = Math.min((x - from) / (to - from), 1) * (Math.PI / 2)
  const [inward, rest] = [radius - (z - thick / 2), Math.max(x - to, 0)]
  const [c, s] = [Math.cos(angle), Math.sin(angle)]
  return [from + inward * s + rest * c, y, thick / 2 + radius - inward * c + rest * s]
}
const near = (got: number, want: number, off: number, what = '') =>
  assert.ok(Math.abs(got - want) <= off, `${what} ${got} is not ${want}`)

test('a twisted box has the right volume with enough bands, and each step is one undo step', () => {
  using session = open()
  const ctx = session.ctx
  /* the volumes of UberTopo's outcome, for a twist by 45 degrees */
  for (const [count, want] of [[1, 0.9024], [4, 0.9936], [16, 0.9996]]) {
    const name = `Twisted ${count}`
    box(ctx, [4, 4, 4], {name})
    if (count > 1) assert.equal(cutBands(ctx, name, {along: [0, 0, 1], count}).cuts, count - 1)
    near(volume(ctx, name), 64, 1e-9, name)
    move(ctx, name, twist(Math.PI / 16, 2, 2))
    near(volume(ctx, name) / 64, want, 1e-4, name)
    sound(ctx, name)
  }

  box(ctx, [1, 1, 4], {name: 'Post'})
  const whole = hash(ctx, 'Post')
  const {version} = topology(ctx, 'Post')
  assert.throws(() => cutBands(ctx, 'Post', {along: [0, 0, 1], count: 32, expectVersion: version + 1}), /version/)
  cutBands(ctx, 'Post', {along: [0, 0, 1], count: 32, expectVersion: version})
  const banded = hash(ctx, 'Post')
  const moved = move(ctx, 'Post', twist(Math.PI / 8, 0.5, 0.5))
  assert.equal(moved.version, topology(ctx, 'Post').version)
  /* the counts cover the four side faces of every band but exclude the two end caps */
  assert.deepEqual([moved.pieces().size, moved.faceKeys().length], [128, 256])
  near(volume(ctx, 'Post'), 4, 0.004)
  const twisted = hash(ctx, 'Post')
  cdcc.undo(ctx)
  assert.equal(hash(ctx, 'Post'), banded)
  cdcc.undo(ctx)
  assert.equal(hash(ctx, 'Post'), whole)
  assert.equal(topology(ctx, 'Post').count('face'), 6)
  cdcc.redo(ctx)
  cdcc.redo(ctx)
  assert.equal(hash(ctx, 'Post'), twisted)
})

test('a plate with a hole is bent in its middle, with the places as distances and as points', () => {
  using session = open()
  const ctx = session.ctx
  const plate = (name: string, opts: Partial<BandOptions>) => {
    const made = box(ctx, [10, 3, 0.2], {name, seed: 'plate', location: [5, 5, 5]})
    /* through the bottom and the top, with walls between them */
    const hole = (z: number) => [4.5, 1, z, 5.5, 1, z, 5.5, 2, z, 4.5, 2, z]
    const [low, high] = [0, 1].map((side) => cutHole(ctx, name, made.faceKeys()[side], hole(side * 0.2)).vertKeys())
    for (let i = 0; i < 4; i++) {
      const j = (i + 1) % 4
      cdcc.run(ctx, 'ubertopo.complex.addFace', {block: block(ctx, name), keys: [low[i], low[j], high[j], high[i]]})
    }
    near(volume(ctx, name), 5.8, 1e-9)
    const bands = cutBands(ctx, name, {along: [2, 0, 0], ...opts})
    assert.deepEqual(bands.reach, [0, 10])
    move(ctx, name, bend(4, 6, 0.2))
    sound(ctx, name)
    return bands
  }
  const bands = plate('Distances', {count: 16, from: 4, to: 6})
  assert.equal(bands.cuts, 17)
  near(volume(ctx, 'Distances') / 5.8, 1, 0.002)
  /* the end that was at x = 10 points up now */
  near(Math.max(...Array.from(topology(ctx, 'Distances').verts(), (v) => v.position()[2])), 0.1 + 4 / Math.PI + 4, 1e-9)

  /* the same cuts, given by points: what lies across the direction doesn't matter */
  plate('Points', {count: 16, from: [4, 1, 7], to: [6, -3, 0.2]})
  assert.equal(hash(ctx, 'Points'), hash(ctx, 'Distances'))
  plate('List', {at: Array.from({length: 17}, (_, i) => (i % 2 ? 6 - i / 8 : ([6 - i / 8, i, 0] as Point)))})
  near(volume(ctx, 'List') / 5.8, 1, 0.002)
})

test('a side that leans by a rounding step can be cut', () => {
  using session = open()
  const ctx = session.ctx
  /* a cut in one direction leaves corners like these beside round holes, and the cut in the other direction meets them */
  for (const x of [4 - 2 ** -51, 4, 4 + 2 ** -50]) {
    const name = `Leaning ${x}`
    const positions = new Float64Array([4, 0, 0, 8, 0, 0, 8, 4, 0, x, 4, 0])
    makeComplex(ctx, {positions, loops: new Uint32Array([0, 1, 2, 3]), loopSizes: new Uint32Array([4])}, {name})
    const bands = cutBands(ctx, name, {along: [0, 1, 0], at: [1, 3]})
    assert.equal(bands.cuts, 2, name)
    assert.equal(Array.from(topology(ctx, name).faces()).length, 3, name)
  }
})

test('a slanted direction takes the corners themselves', () => {
  using session = open()
  const ctx = session.ctx
  box(ctx, [4, 4, 1], {name: 'Slab'})
  /* along the diagonal the slab reaches from 0 to 4 times the root of 2 */
  const {reach, cuts, faces} = cutBands(ctx, 'Slab', {along: [3, 3, 0], count: 2, from: [1, 1, 0], to: [3, 3, 9]})
  near(reach[1], 4 * Math.SQRT2, 1e-12)
  assert.equal(cuts, 3)
  assert.deepEqual(new Set(faces), new Set(keysNow(ctx, 'Slab')))
  /* the middle cut goes through two corners */
  const across = Array.from(topology(ctx, 'Slab').verts(), (v) => v.position()).filter(([x, y]) => Math.abs(x + y - 4) < 1e-9)
  assert.equal(across.length, 4)
  sound(ctx, 'Slab')
})

test('some faces are cut, and the pieces again in another direction', () => {
  using session = open()
  const ctx = session.ctx
  const made = box(ctx, [8, 8, 1], {name: 'Roof'})
  const [bottom, top, front] = made.faceKeys()
  const first = cutBands(ctx, 'Roof', {along: [1, 0, 0], count: 4, faces: [top, bottom]})
  const pieces = first.pieces()
  assert.deepEqual([...pieces.keys()], [top, bottom])
  assert.deepEqual(first.faces, [...pieces.get(top)!, ...pieces.get(bottom)!])
  assert.deepEqual(first.faces, first.faceKeys())
  /* a face's pieces go from its lowest band to its highest */
  const least = (key: string) => {
    const face = [...topology(ctx, 'Roof').faces()].find((f) => f.key() === key)!
    return Math.min(...Array.from(face.verts(), (v) => v.position()[0]))
  }
  assert.deepEqual(pieces.get(top)!.map(least), [0, 2, 4, 6])
  /* the front was not cut */
  assert.ok(keysNow(ctx, 'Roof').includes(front))

  /* the front is crossed by no cut along y, and so it is in the list as it was */
  const second = cutBands(ctx, 'Roof', {along: [0, 1, 0], count: 4, faces: idsOf([...first.faces, front])})
  assert.equal(second.pieces().size, 8)
  assert.equal(second.faces.length, 33)
  assert.equal(second.faces.at(-1), front)
  assert.equal(second.vertKeys().length, 2 * 15)
  assert.equal(topology(ctx, 'Roof').count('face'), 32 + 4)

  /* the same call again changes nothing, so an undo takes back the call before it */
  const again = cutBands(ctx, 'Roof', {along: [0, 1, 0], count: 4, faces: second.faces})
  assert.deepEqual([again.version, again.cuts, again.faceKeys(), again.faces], [second.version, 3, [], second.faces])
  cdcc.undo(ctx)
  assert.equal(topology(ctx, 'Roof').count('face'), 8 + 4)
  /* and the redo stays */
  cutBands(ctx, 'Roof', {along: [1, 0, 0], count: 4, faces: first.faces})
  cdcc.redo(ctx)
  assert.equal(topology(ctx, 'Roof').count('face'), 32 + 4)

  /* a dome over all of it */
  const lift = (p: number) => Math.sin((p / 8) * Math.PI)
  move(ctx, 'Roof', ([x, y, z]) => [x, y, z + lift(x) * lift(y)])
  near(volume(ctx, 'Roof'), 64, 1e-9)
  sound(ctx, 'Roof')
})

test('triangulate: some faces and all, and triangles are left alone', () => {
  using session = open()
  const ctx = session.ctx
  const {faceKeys} = prism(ctx, {sides: 6, radius: 1, height: 2}, {name: 'Nut'})
  const before = volume(ctx, 'Nut')
  const side = faceKeys()[0]
  const some = triangulate(ctx, 'Nut', [side])
  const {faceIds, sourceIds} = some
  assert.deepEqual([...some.pieces()], [[side, some.faceKeys()]])
  assert.equal(faceIds.length, sourceIds.length)
  const all = triangulate(ctx, 'Nut', undefined, {expectVersion: some.version})
  assert.ok(!all.pieces().has(side))
  /* six sides of two triangles, and two ends of four */
  assert.equal(topology(ctx, 'Nut').count('face'), 12 + 8)
  near(volume(ctx, 'Nut'), before, 1e-12)
  cdcc.undo(ctx)
  assert.equal(topology(ctx, 'Nut').count('face'), 8 + 1)
  cdcc.redo(ctx)
  /* nothing is left to split, and that is no undo step */
  assert.deepEqual(triangulate(ctx, 'Nut').faceKeys(), [])
  assert.equal(topology(ctx, 'Nut').count('face'), 12 + 8)
  cdcc.undo(ctx)
  assert.equal(topology(ctx, 'Nut').count('face'), 8 + 1)
})

test('setPositions without split refuses a bend, and with it splits only what bends', () => {
  using session = open()
  const ctx = session.ctx
  const made = box(ctx, [2, 2, 2], {name: 'Box'})
  const corner = [made.vertKeys()[7]]
  assert.throws(() => setPositions(ctx, 'Box', corner, [2, 2, 3]), /NonPlanarFace at face [0-9a-f]{32}.*split/s)
  /* the corner stays in two of its three faces */
  const {pieces} = setPositions(ctx, 'Box', corner, [2, 2, 3], {split: true})
  assert.deepEqual([...pieces().keys()], [made.faceKeys()[1]])
  near(volume(ctx, 'Box'), 8 + 4 / 3, 0.7)
  /* nothing bends, so nothing is split */
  const up = setPositions(ctx, 'Box', corner, [2, 2, 2.5], {split: true})
  assert.deepEqual([up.pieces().size, up.faceKeys()], [0, []])
})

test('the pieces keep the values and the material of their face, and the document keeps the bent mesh', () => {
  using session = open()
  const ctx = session.ctx
  const made = box(ctx, [4, 1, 1], {name: 'Bar'})
  const [, top] = made.faceKeys()
  ensureColumn(ctx, 'Bar', 'faces', 'heat', 'f32', [0.5])
  setColumn(ctx, 'Bar', 'faces', 'heat', [top], Float32Array.from([7]))
  const {material} = cdcc.run(ctx, 'render.material.new', {name: 'brick'})
  cdcc.run(ctx, 'render.material.assign', {target: made.object, material})

  const bands = cutBands(ctx, 'Bar', {along: [1, 0, 0], count: 8})
  const triangles = move(ctx, 'Bar', ([x, y, z]) => [x, y, z + x * y * 0.1]).pieces()
  const hot = bands.pieces().get(top)!.flatMap((key) => triangles.get(key) ?? [key])
  assert.equal(hot.length, 16)
  const heat = (c: Context, elements: string[]) => new Set(readColumn(c, 'Bar', 'faces', 'heat', {elements}).values)
  assert.deepEqual(heat(ctx, hot), new Set([7]))
  assert.deepEqual(heat(ctx, keysNow(ctx, 'Bar').filter((key) => !hot.includes(key))), new Set([0.5]))

  const {bytes} = cdcc.saveLibrary(ctx)
  const host = fd.newEmptyDocument() as Host
  using loaded = new Session(host, fd.context(host) as Context)
  cdcc.loadLibrary(loaded.ctx, bytes)
  ok(fd.useFirstScene(host))
  assert.equal(hash(loaded.ctx, 'Bar'), hash(ctx, 'Bar'))
  assert.deepEqual(heat(loaded.ctx, hot), new Set([7]))
  assert.equal(cdcc.get(loaded.ctx, 'materials[0].name'), 'brick')
  /* and it can be cut again */
  assert.equal(cutBands(loaded.ctx, 'Bar', {along: [1, 0, 0], at: [0.25]}).cuts, 1)
  sound(loaded.ctx, 'Bar')
})

test('wrong calls say what to do, and change nothing', () => {
  using session = open()
  const ctx = session.ctx
  box(ctx, [1, 1, 4], {name: 'Post', location: [0, 0, 10]})
  const before = hash(ctx, 'Post')
  const up: Point = [0, 0, 1]
  const refused = (opts: BandOptions, message: RegExp) => assert.throws(() => cutBands(ctx, 'Post', opts), message)
  /* the object is at z = 10, but the mesh starts at 0 */
  refused({along: up, count: 4, from: 10, to: 14}, /`from` is 10, but along this direction the faces reach from 0 to 4/)
  refused({along: up, count: 4, to: [0, 0, 14]}, /`to` is 14, but/)
  refused({along: up, at: [[0, 0, 5]]}, /a place in `at` is 5, but/)
  refused({along: up, count: 4, at: [1]}, /`at` can't be combined/)
  refused({along: up}, /give `count`, the number of bands, or `at`/)
  refused({along: up, count: 4, faces: []}, /cutBands: the list of faces is empty\. Leave it out for every face/)
  refused({along: [0, 0, 0], count: 4, from: [0, 0, 1]}, /`along` has no length/)
  refused({along: up, at: [1, [0, 2] as unknown as Point]}, /cutBands: at\[1\] must be a distance along the direction, or a point \[x, y, z\]/)
  assert.throws(() => cutBands(ctx, 'Nobody', {along: up, count: 4}), /cutBands: there is no complex named "Nobody"/)
  assert.throws(() => triangulate(ctx, 'Post', []), /triangulate: the list of faces is empty/)
  assert.throws(() => triangulate(ctx, 'Nobody'), /triangulate: there is no complex named "Nobody"/)
  assert.equal(hash(ctx, 'Post'), before)
})
