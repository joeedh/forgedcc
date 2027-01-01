/**
 * A house by script (docs/plans/2026-12-22-script-geometry.md, stage 6): a box, a second storey by `extrude`, windows
 * and a door by `cutHole`, and a chimney by `prism`. Keys stay the same where they should, a hole that crosses its
 * wall's outline is refused naming the wall, undo takes the edits back one by one, and the house renders, its holes
 * showing, when the GPU is there.
 */
import assert from 'node:assert/strict'
import {copyFileSync, mkdtempSync, rmSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'
import {addFace, box, cutHole, extrude, prism, topology} from 'forgedcc-script'

import {gpu, hostOf, open, renderer, rendered, settings} from './support.ts'

/* box's faces, in order: the bottom, the top, then the walls at y = 0, y = max, x = 0, x = max */
const [TOP, FRONT] = [1, 2]

type At = (p: [number, number, number]) => boolean

/** The key of the one face of `name` whose corners are all @p at, and its loop count. */
const faceAt = (ctx: Context, name: string, at: At) => {
  const found = [...topology(ctx, name).faces()].filter((f) => [...f.verts()].every((v) => at(v.position())))
  assert.equal(found.length, 1, `one face at ${at}`)
  return {key: found[0].key(), loops: [...found[0].loops()].length}
}
const top = (z: number): At => (p) => p[2] === z
const lowerFront: At = (p) => p[1] === 0 && p[2] <= 3
const upperFront: At = (p) => p[1] === 0 && p[2] >= 3

/** A rectangle in the plane y = 0, from (x0, z0) to (x1, z1), counter-clockwise from the front. */
const opening = (x0: number, z0: number, x1: number, z1: number) =>
  Float64Array.from([x0, 0, z0, x1, 0, z0, x1, 0, z1, x0, 0, z1])

/** The shell: a box 6 by 4 by 3, a storey on it, and a chimney. Returns its keys. */
const shell = (ctx: Context) => {
  const house = box(ctx, [6, 4, 3], {name: 'House'})
  const faces = house.faceKeys()
  const storey = extrude(ctx, 'House', [faces[TOP]], [0, 0, 3])
  const upper = faceAt(ctx, 'House', upperFront).key
  /* the storey's front is a side of the extrude, a new face */
  assert.ok(storey.sideKeys().includes(upper) && upper !== faces[FRONT])
  const chimney = prism(ctx, {sides: 8, radius: 0.3, height: 1.5}, {name: 'Chimney', origin: [4.5, 3, 6]})
  return {house, faces, storey, upper, chimney}
}

/** Cuts three openings in the front wall of each floor. The lower floor gets two windows and a door, and the upper floor
 * gets three windows. */
const openings = (ctx: Context, built: ReturnType<typeof shell>) => {
  for (const [x0, z0, x1, z1] of [[0.8, 1, 1.8, 2], [2.6, 0.2, 3.4, 2.2], [4.2, 1, 5.2, 2]]) {
    cutHole(ctx, 'House', built.faces[FRONT], opening(x0, z0, x1, z1))
  }
  for (const x0 of [0.8, 2.5, 4.2]) cutHole(ctx, 'House', built.upper, opening(x0, 4, x0 + 1, 5))
  return built
}
const build = (ctx: Context) => openings(ctx, shell(ctx))

test('house: a box, a storey by extrude, openings by cutHole, a chimney by prism', () => {
  using session = open()
  const ctx = session.ctx
  const {faces, storey, upper} = build(ctx)
  const t = topology(ctx, 'House')
  /* 6 faces of the box and 4 sides of the storey; 4 corners for each of the 6 holes */
  assert.equal(t.count('face'), 10)
  assert.equal(t.count('vert'), 12 + 6 * 4)
  assert.deepEqual(faceAt(ctx, 'House', lowerFront), {key: faces[FRONT], loops: 4}, 'the front keeps its key')
  assert.deepEqual(faceAt(ctx, 'House', upperFront), {key: upper, loops: 4})
  assert.equal(faceAt(ctx, 'House', top(0)).loops, 1)
  /* the top moved up and kept its key */
  assert.equal(faceAt(ctx, 'House', top(6)).key, faces[TOP])
  assert.equal(storey.vertKeys().length, 4)
  assert.ok(upper)
  assert.equal(topology(ctx, 'Chimney').count('face'), 10)
  assert.deepEqual(cdcc.get(ctx, 'complexes["Chimney"].origin'), [4.5, 3, 6])
})

test('house: the same script gives the same keys; a crossing hole is refused, naming the wall', () => {
  using first = open()
  using second = open()
  const a = build(first.ctx)
  const b = build(second.ctx)
  assert.deepEqual(b.faces, a.faces)
  assert.deepEqual(b.storey.vertKeys(), a.storey.vertKeys())
  assert.deepEqual(b.storey.sideKeys(), a.storey.sideKeys())
  const ctx = first.ctx
  const verts = topology(ctx, 'House').count('vert')
  assert.throws(
    () => cutHole(ctx, 'House', a.faces[FRONT], opening(5.5, 1, 6.5, 2)),
    (e: unknown) => {
      assert.ok(e instanceof cdcc.ScriptError)
      assert.match(e.message, new RegExp(`ubertopo\\.complex\\.cutHole: Invalid \\(LoopIntersection\\) at face ${a.faces[FRONT]}`))
      return true
    },
  )
  /* nothing changed, but the version moved: the rollback wrote the columns back */
  assert.equal(topology(ctx, 'House').count('vert'), verts)
  assert.equal(faceAt(ctx, 'House', lowerFront).loops, 4)
  const version = Number(cdcc.get(ctx, 'complexes["House"].version'))
  assert.throws(() => extrude(ctx, 'House', [a.faces[TOP]], [0, 0, 1], {expectVersion: version - 1}), /the complex moved on/)
})

test('house: a window is an open loop, and addFace closes it with a pane', () => {
  using session = open()
  const ctx = session.ctx
  const faces = box(ctx, [4, 3, 3], {name: 'Room'}).faceKeys()
  cutHole(ctx, 'Room', faces[FRONT], opening(1, 1, 2, 2))
  const check = () => cdcc.run(ctx, 'ubertopo.complex.validate', {block: cdcc.get(ctx, 'complexes["Room"]') as cdcc.Ref}) as {
    valid: boolean
    openEdgeCount: number
    openLoops: {vertKeys: string[]}[]
  }
  const found = check()
  assert.deepEqual([found.valid, Number(found.openEdgeCount), found.openLoops.length], [true, 4, 1])
  const corners = found.openLoops[0].vertKeys
  assert.throws(() => addFace(ctx, 'Room', corners, {loopSizes: [3]}), /add up to the 4 corners given/)
  const pane = addFace(ctx, 'Room', corners)
  assert.equal(pane.turned, false)
  assert.ok([...topology(ctx, 'Room').faces()].some((f) => f.key() === pane.faceKey))
  assert.equal(Number(check().openEdgeCount), 0)
  assert.throws(() => addFace(ctx, 'Room', corners), new RegExp(`RadialTie at face ${pane.faceKey}`))
  cdcc.undo(ctx)
  assert.equal(topology(ctx, 'Room').count('face'), 6)
  assert.throws(() => addFace(ctx, 'Room', [...corners].reverse(), {expectVersion: 1}), /the complex moved on/)
})

test('house: undo takes the edits back one at a time', () => {
  using session = open()
  const ctx = session.ctx
  const {faces} = build(ctx)
  for (let i = 0; i < 6; i++) cdcc.undo(ctx) /* the six openings */
  assert.equal(topology(ctx, 'House').count('vert'), 12, 'the box and the storey: 8 corners and 4 copies')
  assert.equal(cdcc.get(ctx, 'complexes.length'), 2)
  cdcc.undo(ctx) /* the chimney */
  assert.equal(cdcc.get(ctx, 'complexes.length'), 1)
  cdcc.undo(ctx) /* the storey */
  assert.equal(topology(ctx, 'House').count('face'), 6)
  assert.equal(faceAt(ctx, 'House', top(3)).key, faces[TOP])
  for (let i = 0; i < 2; i++) cdcc.redo(ctx)
  assert.equal(faceAt(ctx, 'House', top(6)).key, faces[TOP])
  assert.equal(cdcc.get(ctx, 'complexes.length'), 2)
  assert.equal(faceAt(ctx, 'House', upperFront).loops, 1, 'the openings are still undone')
})

test('render: the house, its openings showing', {skip: gpu}, (t) => {
  using session = open()
  const ctx = session.ctx
  const host = hostOf(ctx)
  const made = (invocation: string) => cdcc.invoke(ctx, invocation) as Record<string, cdcc.Ref>
  const material = (name: string, color: number[]) =>
    made(`render.material.new(name='${name}' baseColor=(${color.map((c) => c.toFixed(3)).join(', ')}))`).material
  const paint = (object: cdcc.Ref | undefined, m: cdcc.Ref) => {
    assert.ok(object)
    cdcc.invoke(ctx, `render.material.assign(target='${object.text}' material='${m.text}')`)
  }
  const ground = box(ctx, [30, 30, 1], {name: 'Ground', origin: [-12, -12, -1]})
  const plaster = material('Plaster', [0.75, 0.7, 0.6])
  paint(ground.object, material('Ground', [0.28, 0.32, 0.22]))
  const sun = made("render.light.newObject(name='Sun' kind='sun' location=(-4.0, -9.0, 10.0))").object
  cdcc.invoke(ctx, `render.lookAt(object='${sun.text}' target=(3.0, 2.0, 0.0))`)
  made("render.light.newObject(name='Sky' kind='environment')")
  const cam = made("render.camera.newObject(name='Cam' location=(-3.5, -9.5, 5.0))").object
  cdcc.invoke(ctx, `render.lookAt(object='${cam.text}' target=(3.0, 2.0, 3.0))`)

  /* the shell first, then the openings: they must change the picture */
  const built = shell(ctx)
  paint(built.house.object, plaster)
  paint(built.chimney.object, material('Brick', [0.5, 0.2, 0.15]))
  using s = settings(640, 480)
  s.cameraFrom = 'scene'
  s.ids = false
  using before = rendered(renderer()(host, s))
  openings(ctx, built)
  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-house-'))
  s.displayPath = join(dir, 'house.png')
  using after = rendered(renderer()(host, s))
  let changed = 0
  for (let y = 0; y < after.height; y++) for (let x = 0; x < after.width; x++) changed += +(after.colorAt(x, y) !== before.colorAt(x, y))
  assert.ok(changed > 2000, `the openings change ${changed} pixels`)
  const keep = process.env.FORGEDCC_RENDER_OUT
  if (keep) copyFileSync(s.displayPath, join(keep, 'render-house.png'))
  t.diagnostic(`${changed} pixels changed; ${after.totalMs.toFixed(1)} ms; adapter ${after.adapter}`)
  rmSync(dir, {recursive: true, force: true})
})

