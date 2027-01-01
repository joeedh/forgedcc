/**
 * An L-shaped house whose upper floor is set back and has a pitched roof (outlined_house_maker.ts). The test computes the expected
 * roof height itself. At a point, the height equals the pitch times half the side of the largest square that is centred on
 * the point and fits between the walls that carry roof slopes. This formula is valid only for outlines whose walls run
 * along the axes. UberTopo tests other outlines.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'
import {updateGenerated} from 'forgedcc-script'

import {paintBent} from './bent_maker.ts'
import {click} from './clicks.ts'
import {FLOOR, L_SHAPE, makeOutlinedHouse} from './outlined_house_maker.ts'
import type {Vec} from './stand_maker.ts'
import {faceOf, gpu, hostOf, open, rendered, renderer, settings, values, type RenderSettings} from './support.ts'

const UP: Vec = [0, 0, 1]
const [[west, south], [east], [, inner], [corner], [, north]] = L_SHAPE.map(([, x, y]) => [x, y])

function update(ctx: Context) {
  for (const run of updateGenerated(ctx)) assert.deepEqual([run.state, run.error], ['Ready', ''])
}
interface Roof {
  setback: number
  pitch: number
  kind: 'gable' | 'hip'
}
/** Returns the height of the house at (x, y), which is the height of either the roof or the terrace around the upper
 * floor. Returns undefined within 5 cm of a wall. */
function heightAt({setback, pitch, kind}: Roof, x: number, y: number): number | undefined {
  /** Returns how far the point is inside the walls of the upper floor (the ground floor's L moved in by `setback`).
   * The result is negative outside those walls. If `ends` is false, the walls at the east and north ends are ignored. */
  const inside = (ends: boolean) =>
    Math.min(x - west, y - south, Math.max(corner - x, inner - y), ...(ends ? [east - x, north - y] : [])) - setback
  const edge = inside(true)
  if (Math.abs(edge) < 0.05 || edge + setback < 0.05) return undefined
  return edge < 0 ? FLOOR : 2 * FLOOR + pitch * inside(kind === 'hip')
}
const near = (a: number, b: number, what: string, by = 1e-3) => assert.ok(Math.abs(a - b) < by, `${what}: ${a}, and not ${b}`)

/** Checks the slopes and gables by the members of their faces, and the heights by clicks. Gives the keys of the gables. */
function check(ctx: Context, roof: Roof) {
  const {setback, pitch, kind} = roof
  const faces = Array.from({length: Number(cdcc.get(ctx, 'generated["House"].faces.length'))}, (_, i) => {
    const [key, part, material, area, normal] = ['key', 'class', 'material', 'area', 'normal'].map((m) => cdcc.get(ctx, `generated["House"].faces[${i}].${m}`))
    return {key, part, material, area: area as number, normal: normal as number[]}
  })
  const steep = Math.hypot(1, pitch)
  const slopes = faces.filter((face) => face.material === 'tiles')
  assert.equal(slopes.length, kind === 'hip' ? 6 : 4)
  for (const {part, normal} of slopes) {
    assert.equal(part, 'roof')
    near(normal[2], 1 / steep, 'a slope')
  }
  const [wide, deep] = [inner - south - 2 * setback, corner - west - 2 * setback]
  const plan = (east - west - 2 * setback) * wide + deep * (north - inner)
  near(slopes.reduce((sum, {area}) => sum + area, 0), plan * steep, 'the area of the slopes', 0.02)

  /* A gable at the end of each wing: a triangle as wide as the wing, looking away from the house. */
  const gables = faces.filter((face) => face.part === 'gable').sort((a, b) => b.normal[0] - a.normal[0])
  const wanted: [number, Vec][] = kind === 'hip' ? [] : [[wide, [1, 0, 0]], [deep, [0, 1, 0]]]
  assert.equal(gables.length, wanted.length)
  wanted.forEach(([width, normal], i) => {
    gables[i].normal.forEach((v, k) => near(v, normal[k], 'the direction of a gable'))
    near(gables[i].area, (width * width * pitch) / 4, 'the area of a gable', 0.01)
  })

  let clicks = 0
  for (let x = west + 0.35; x < east; x += 0.7) {
    for (let y = south + 0.45; y < north; y += 0.7) {
      const z = heightAt(roof, x, y)
      if (z === undefined) continue
      const hit = click(ctx, [x, y, z], UP)
      assert.deepEqual([hit.class, hit.material], ['roof', z > FLOOR ? 'tiles' : 'bitumen'], `at ${x} ${y}`)
      near(hit.point[2], z, `the height at ${x} ${y}`, 5e-3)
      clicks++
    }
  }
  assert.ok(clicks > 100, `${clicks} clicks`)
  return gables.map(({key}) => key)
}

test('an L-shaped house gets slopes and gables where they belong, also after its upper floor moved, and tells why it can\'t', () => {
  using session = open()
  const ctx = session.ctx
  const {at} = makeOutlinedHouse(ctx)
  update(ctx)
  const roof: Roof = {setback: 1, pitch: 0.75, kind: 'gable'}
  const gables = check(ctx, roof)

  cdcc.set(ctx, at('distance'), 1.4)
  update(ctx)
  assert.deepEqual(check(ctx, {...roof, setback: 1.4}), gables, 'the gables keep their keys')
  cdcc.set(ctx, at('pitch'), 1.2)
  cdcc.set(ctx, at('kind'), 'hip')
  update(ctx)
  check(ctx, {setback: 1.4, pitch: 1.2, kind: 'hip'})
  for (let i = 0; i < 3; i++) cdcc.undo(ctx)
  update(ctx)
  assert.deepEqual(check(ctx, roof), gables, 'undone')

  /* The wider wing is 6 m wide, so 3 m from both sides leave nothing of it. */
  cdcc.set(ctx, at('distance'), 3)
  const [failed] = updateGenerated(ctx)
  assert.equal(failed.state, 'Failed')
  assert.match(failed.error, /profile\.inset.*at 3 m nothing is left of the outline/)
  cdcc.undo(ctx)
  update(ctx)
  assert.deepEqual(check(ctx, roof), gables, 'after the error')
})

test('render: the roof of an L-shaped house is as high as it should be in every pixel, and has no holes', {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  makeOutlinedHouse(ctx)
  paintBent(ctx)
  const roof: Roof = {setback: 1, pitch: 0.75, kind: 'gable'}
  {
    using s = settings(240, 240) as RenderSettings & {orthographic: boolean; orthoHeight: number}
    s.cameraFrom = 'settings'
    s.lookFrom(6, 5.5, 60, 6, 5.5, 0)
    s.orthographic = true
    s.orthoHeight = 12
    s.faces = s.depth = true
    using r = rendered(renderer()(hostOf(ctx), s))
    let slopes = 0
    for (let y = 0; y < r.height; y++) {
      for (let x = 0; x < r.width; x++) {
        if (!r.hit(x, y)) continue
        const [px, py, pz] = values(r.positionAt(x, y))
        const z = heightAt(roof, px, py)
        if (z === undefined) continue
        near(pz, z, `the height at ${px} ${py}`, 0.01)
        const {material} = faceOf(ctx, 'House', r.faceAt(x, y))
        assert.equal(material, z > FLOOR ? 'tiles' : 'bitumen')
        slopes += +(material === 'tiles')
      }
    }
    /* 54 m² with 400 pixels each, less the 5 cm along the walls. */
    assert.ok(slopes > 0.95 * 54 * 400, `${slopes} pixels of the slopes`)
  }
  for (const [x, y] of [[30, -20], [-15, 32]]) {
    using s = settings(200, 200)
    s.cameraFrom = 'settings'
    s.lookFrom(x, y, 22, 5, 5, 4)
    s.backFaces = 'marked'
    using r = rendered(renderer()(hostOf(ctx), s))
    assert.equal(r.backFacePixels, 0, 'the inside is seen')
  }
})
