/**
 * Pictures of a generated wood: the graph `stand` of UberTopo's plan 8, made in a document from its text. It isn't a test, and
 * needs an UberTopo that has the ops of plan 8. To run it by hand, with FORGEDCC_ADAPTER=hardware:
 *
 *   node tests/node/run.mjs --addon build/native-clang/source/forgedcc/RelWithDebInfo/forgedcc.node --suites pictures/stand.ts
 *
 * - It writes to the folder FORGEDCC_RENDER_OUT.
 * - FORGEDCC_SHOTS names what is wanted, such as `tile,inside`: tile, above, low, inside, close, oak, foot, along (above the road),
 *   driver (on it), line (the power line's course, with posts that only this script makes) and moved (as above, after the
 *   road was moved) are pictures of the tile of 600 m, and large one of 2 km. `times` prints times and counts, and `edge`
 *   how far the trunks reach. `cut` and `cutnear` show the wood cut across the road by an upright plane, and `areas` compares
 *   the cut faces with what the prototypes and sizes give. The default is everything.
 * - FORGEDCC_SMOKE_LIMIT is the number of seconds that run.mjs allows. Its usual 300 aren't enough for everything.
 */
import assert from 'node:assert/strict'
import {mkdirSync} from 'node:fs'
import {join} from 'node:path'

import * as cdcc from 'coredcc-script'
import type {Context, Ref, Writable} from 'coredcc-script'
import {box, elementPath, updateGenerated, type GeneratedUpdate} from 'forgedcc-script'

import {groundAt, LARGE, makeStand, paintStand, SMALL, SPECIES, type Species, type Tile, type Vec} from '../stand_maker.ts'
import {measurePlant, outlines, tipsIn, uprightCut} from '../stand_plants.ts'
import {hostOf, ok, open, renderer, settings, values, type RenderResult, type RenderSettings} from '../support.ts'

const out = process.env.FORGEDCC_RENDER_OUT ?? process.env.FORGEDCC_OUT ?? '.'
const wanted = process.env.FORGEDCC_SHOTS?.split(',')
const wants = (shot: string) => !wanted || wanted.includes(shot)
const say = (text: string) => console.log(text)
/** Runs what has changed, and gives the update of the plants. */
function update(ctx: Context, what: string) {
  const start = performance.now()
  const runs = updateGenerated(ctx)
  const all = performance.now() - start
  for (const r of runs) assert.equal(r.state, 'Ready', r.error)
  const parts = runs.map((r) => {
    const [read, run, mesh] = [r.translateMs, r.runMs, r.meshMs].map((ms) => ms.toFixed(0))
    return `${r.name}: ${r.opRuns} nodes, read ${read}, run ${run}, mesh ${mesh} ms, ${r.bodyCopies} copies`
  })
  say(`${what}: ${all.toFixed(0)} ms (${parts.join('; ')})`)
  return runs.find((r) => r.name === 'Stand')
}

/** Materials, a sun and a sky. */
function setTheScene(ctx: Context) {
  paintStand(ctx)
  const {object: sun} = cdcc.run(ctx, 'render.light.newObject', {name: 'Sun', kind: 'sun', location: [-60, -80, 85]}, {lastUsed: false}) as {object: Ref}
  cdcc.invoke(ctx, `render.lookAt(object='${sun.text}' target=(0.0, 0.0, 0.0))`)
  cdcc.set(ctx, 'lights["Sun"].angle', 0.0093)
  cdcc.run(ctx, 'render.light.newObject', {name: 'Sky', kind: 'environment'}, {lastUsed: false})
  cdcc.set(ctx, 'lights["Sky"].color', [0.6, 0.78, 1])
  cdcc.set(ctx, 'lights["Sky"].luminance', 9000)
}

/* ---- Pictures ---- */

type Camera = RenderSettings & {orthographic: boolean; orthoHeight: number; fovY: number; nearClip: number; farClip: number}
interface Look {
  from: Vec
  to: Vec
  fovY?: number
  /** Metres from the picture's top to its bottom, for a view without perspective. */
  height?: number
  /** The exposure. A lower number is brighter. */
  ev100?: number
}
function camera(look: Look, width: number, height: number) {
  const s = settings(width, height) as Camera
  s.lookFrom(...look.from, ...look.to)
  s.cameraFrom = 'settings'
  s.ev100 = look.ev100 ?? 13.6
  s.orthographic = look.height !== undefined
  s.orthoHeight = look.height ?? 10
  s.fovY = look.fovY ?? 0.8
  s.farClip = 6000
  s.nearClip = look.height || look.from[2] > 400 ? 5 : 0.1
  return s
}
function rendered(ctx: Context, s: RenderSettings) {
  const r = renderer()(hostOf(ctx), s)
  assert.ok(r.status.ok(), r.status.message())
  for (let i = 0; i < r.warningCount(); i++) say(`  warning: ${r.warning(i)}`)
  return r
}
function picture(ctx: Context, name: string, look: Look, width = 1800, height = 1200, bounced = false, change = (_: RenderSettings) => {}) {
  if (!wants(name)) return
  using s = camera(look, width, height)
  s.accumulate = 64
  s.environmentShadows = true
  s.sunShadowSplit = 'always'
  s.bouncedLight.on = bounced
  s.displayPath = join(out, `${name}.png`)
  change(s)
  using r = rendered(ctx, s)
  const at = (p: Vec) => p.map((v) => v.toFixed(1)).join(' ')
  say(`${name}: ${r.totalMs.toFixed(0)} ms for 64 samples, bounced light ${r.gatherMs.toFixed(0)} of them, on ${r.adapter}`)
  say(`  from ${at(look.from)} to ${at(look.to)}, ${r.sunShadowMaps} sun maps`)
}
/** The time of a single frame of the whole tile, after one that compiled its shaders and uploaded the meshes. */
function timeRender(ctx: Context, tile: Tile) {
  using s = camera(slanted(tile), 1800, 1200)
  using first = rendered(ctx, s)
  using again = rendered(ctx, s)
  say(`one frame of 1800 x 1200: the first ${first.totalMs.toFixed(0)} ms (compiling ${first.compileMs.toFixed(0)}), the next ${again.totalMs.toFixed(1)} ms`)
}

const slanted = (tile: Tile): Look => ({from: [-0.7 * tile.side, -1.3 * tile.side, 200 + 0.95 * tile.side], to: [0, -0.07 * tile.side, 205], fovY: 0.62})

/* ---- What stands where, for the cameras that need to know ---- */

interface Plant {
  species: Species
  at: [number, number]
  /** Of its crown. */
  radius: number
}
/** The plants in a square around (x, y), seen from below without the ground, where no crown hides a trunk. */
function plantsIn(ctx: Context, ground: Ref, x: number, y: number, size: number): Plant[] {
  const pixels = 4 * size
  using s = camera({from: [x, y - 0.001, 0], to: [x, y, 600], height: size}, pixels, pixels)
  s.hide(ground.text)
  s.faces = true
  s.depth = true
  using r: RenderResult = rendered(ctx, s)
  /* The foot is the lowest part of a plant, and flat. The first pixel that is found is at the edge of the crown. */
  const seen = new Map<string, {face: string; foot: number[][]; box: number[]}>()
  for (let py = 0; py < pixels; py++) {
    for (let px = 0; px < pixels; px++) {
      const copy = r.instanceAt(px, py)
      if (!copy) continue
      const at = values(r.positionAt(px, py))
      const plant = seen.get(copy) ?? {face: r.faceAt(px, py), foot: [at], box: [at[0], at[1], at[0], at[1]]}
      seen.set(copy, plant)
      const {box, foot} = plant
      plant.box = [Math.min(box[0], at[0]), Math.min(box[1], at[1]), Math.max(box[2], at[0]), Math.max(box[3], at[1])]
      if (at[2] < foot[0][2] - 0.01) plant.foot = [at]
      else if (at[2] < foot[0][2] + 0.01) foot.push(at)
    }
  }
  return [...seen.values()].map(({face, foot, box}) => ({
    species: (cdcc.get(ctx, `${elementPath(ctx, face)}.material`) as string).split(' ')[0] as Species,
    at: [0, 1].map((i) => foot.reduce((sum, p) => sum + p[i], 0) / foot.length) as [number, number],
    radius: Math.max(box[2] - box[0], box[3] - box[1]) / 2,
  }))
}
const distance = (a: number[], b: number[]) => Math.hypot(a[0] - b[0], a[1] - b[1])
/** How far `p` is from the segment between `a` and `b`. */
function fromSegment(p: number[], a: number[], b: number[]) {
  const [dx, dy] = [b[0] - a[0], b[1] - a[1]]
  const t = Math.min(1, Math.max(0, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / (dx * dx + dy * dy)))
  return distance(p, [a[0] + t * dx, a[1] + t * dy])
}

/** Near an oak with a pine and a hazel beside it, from the south, where nothing stands between them and the camera. */
function closeLook(tile: Tile, plants: Plant[], far: number): Look {
  let best: {score: number; look: Look} | undefined
  const near = (to: Plant, species: Species) =>
    plants.filter((p) => p.species === species && p !== to).sort((a, b) => distance(a.at, to.at) - distance(b.at, to.at))[0]
  for (const oak of plants.filter((p) => p.species === 'oak')) {
    const group = [oak, near(oak, 'pine'), near(oak, 'hazel')]
    if (group.includes(undefined as unknown as Plant)) continue
    const middle = [0, 1].map((i) => group.reduce((sum, p) => sum + p.at[i], 0) / 3)
    const spread = Math.max(...group.map((p) => distance(p.at, middle)))
    for (let degrees = 200; degrees < 330; degrees += 10) {
      const angle = (degrees * Math.PI) / 180
      const from = [middle[0] + far * Math.cos(angle), middle[1] + far * Math.sin(angle)]
      const others = plants.filter((p) => !group.includes(p))
      const free = Math.min(...others.map((p) => fromSegment(p.at, from, middle) - p.radius))
      /* The three beside each other in the picture, and not one behind another. */
      const across = group.map((p) => (p.at[0] - middle[0]) * -Math.sin(angle) + (p.at[1] - middle[1]) * Math.cos(angle)).sort((a, b) => a - b)
      const score = Math.min(free, 5) - 0.5 * spread + Math.min(across[1] - across[0], across[2] - across[1], 5)
      if (best && best.score >= score) continue
      const look: Look = {
        from: [from[0], from[1], groundAt(tile, from[0], from[1]) + 5], to: [middle[0], middle[1], groundAt(tile, middle[0], middle[1]) + 6.5], fovY: 0.8,
      }
      best = {score, look}
    }
  }
  assert.ok(best, 'no oak with a pine and a hazel')
  return best.look
}

/** The trunk of an oak from 9 m away, at the height of a person's eyes, where the least stands in between. */
function oakLook(tile: Tile, plants: Plant[]): Look {
  let best: {free: number; look: Look} | undefined
  for (const oak of plants.filter((p) => p.species === 'oak')) {
    for (let degrees = 190; degrees < 300; degrees += 10) {
      const [cos, sin] = [Math.cos, Math.sin].map((f) => f((degrees * Math.PI) / 180))
      const from = [oak.at[0] + 9 * cos, oak.at[1] + 9 * sin]
      const free = Math.min(...plants.filter((p) => p !== oak).map((p) => fromSegment(p.at, from, oak.at) - p.radius))
      if (best && best.free >= free) continue
      const [here, there] = [groundAt(tile, from[0], from[1]), groundAt(tile, oak.at[0], oak.at[1])]
      best = {free, look: {from: [from[0], from[1], here + 1.7], to: [oak.at[0], oak.at[1], there + 2.6], fovY: 0.8, ev100: 12.6}}
    }
  }
  assert.ok(best, 'no oak')
  return best.look
}

/** At the height of a person's eyes, in the open spot with the most plants within 40 m, along the freest view away from the sun. */
function insideLook(tile: Tile, plants: Plant[], x: number, y: number, size: number): Look {
  let best: {score: number; at: number[]} | undefined
  for (let px = x - size / 2 + 45; px < x + size / 2 - 45; px += 2) {
    for (let py = y - size / 2 + 45; py < y + size / 2 - 45; py += 2) {
      const free = Math.min(...plants.map((p) => distance(p.at, [px, py]) - p.radius))
      const score = plants.filter((p) => distance(p.at, [px, py]) < 40).length + 5 * Math.min(free, 3)
      if (free > 1.5 && (!best || score > best.score)) best = {score, at: [px, py]}
    }
  }
  assert.ok(best, 'no open spot')
  const {at} = best
  /* With the sun behind the camera, which is in the south-west. */
  const views = Array.from({length: 13}, (_, i) => {
    const angle = ((i * 10 - 7) * Math.PI) / 180
    const ahead = [at[0] + 22 * Math.cos(angle), at[1] + 22 * Math.sin(angle)]
    return {ahead, free: Math.min(...plants.map((p) => fromSegment(p.at, at, ahead) - 0.5 * p.radius))}
  })
  const {ahead} = views.reduce((a, b) => (b.free > a.free ? b : a))
  return {from: [at[0], at[1], groundAt(tile, at[0], at[1]) + 1.7], to: [ahead[0], ahead[1], groundAt(tile, ahead[0], ahead[1]) + 3.5], fovY: 0.95, ev100: 12.6}
}

/** The foot of the oak on the steepest ground that falls towards the sun, from below it: whether a gap shows there. */
function footLook(tile: Tile, plants: Plant[]): Look {
  const slopeAt = ([x, y]: [number, number]) =>
    [groundAt(tile, x + 2, y) - groundAt(tile, x - 2, y), groundAt(tile, x, y + 2) - groundAt(tile, x, y - 2)].map((d) => d / 4)
  const steepness = (p: Plant) => Math.hypot(...slopeAt(p.at))
  const toSun = (p: Plant) => {
    const [dx, dy] = slopeAt(p.at)
    return (0.6 * dx + 0.8 * dy) / steepness(p) > 0.7
  }
  const {at, radius} = plants.filter((p) => p.species === 'oak' && toSun(p)).reduce((a, b) => (steepness(b) > steepness(a) ? b : a))
  const [sx, sy] = slopeAt(at)
  const slope = Math.hypot(sx, sy)
  say(`the steepest ground that falls towards the sun under an oak rises ${(100 * slope).toFixed(0)} %, and its crown has a radius of ${radius.toFixed(1)} m`)
  /* Below the oak and a little to the side of it. */
  const [ux, uy] = [-sx / slope, -sy / slope]
  const from = [at[0] + 2.4 * ux - 1.2 * uy, at[1] + 2.4 * uy + 1.2 * ux]
  return {from: [from[0], from[1], groundAt(tile, from[0], from[1]) + 0.35], to: [at[0], at[1], groundAt(tile, at[0], at[1]) + 0.1], fovY: 0.5, ev100: 12.6}
}

/* ---- The road, as it is drawn ---- */

/** Places in the middle of the road, one every 4 m along x, found from above without the plants. */
function roadPlaces(ctx: Context, stand: Ref, tile: Tile): Vec[] {
  const pixels = 2400
  using s = camera({from: [0, -0.001, 900], to: [0, 0, 200], height: tile.side}, pixels, pixels)
  s.hide(stand.text)
  s.faces = true
  s.depth = true
  using r = rendered(ctx, s)
  const materials = new Map<string, string>()
  const materialAt = (px: number, py: number) => {
    const face = r.faceAt(px, py)
    if (!face) return ''
    if (!materials.has(face)) materials.set(face, cdcc.get(ctx, `${elementPath(ctx, face)}.material`) as string)
    return materials.get(face)
  }
  const places: Vec[] = []
  const step = Math.round((4 * pixels) / tile.side)
  for (let px = 2 * step; px < pixels - 2 * step; px += step) {
    const lanes: number[] = []
    for (let py = 0; py < pixels; py++) if (materialAt(px, py) === 'asphalt') lanes.push(py)
    if (lanes.length > 0) places.push(values(r.positionAt(px, lanes[lanes.length >> 1])) as Vec)
  }
  assert.ok(places.length > 20, 'no road')
  return places
}
/** A camera `above` metres over the road, `beside` metres to the right of its middle, that looks `ahead` metres along it. */
function alongRoad(places: Vec[], x: number, above: number, beside: number, ahead: number): Look {
  const from = places.findIndex((p) => p[0] >= x)
  const to = places.findIndex((p, i) => i > from && distance(p, places[from]) >= ahead)
  assert.ok(from >= 0 && to >= 0, 'the road ends too soon')
  const [here, next, target] = [places[from], places[from + 2], places[to]]
  const length = distance(next, here)
  const right = [(next[1] - here[1]) / length, -(next[0] - here[0]) / length]
  return {from: [here[0] + beside * right[0], here[1] + beside * right[1], here[2] + above], to: [target[0], target[1], target[2] + Math.min(above, 1.2)]}
}
/** Puts the third point of the road's line `by` metres along y from where `bends` has it. */
function moveRoad(ctx: Context, points: string, bends: Record<string, number | string>[], by: number) {
  cdcc.set(ctx, points, bends.map((b, i) => (i === 2 ? {...b, y: (b.y as number) + by} : b)) as unknown as Writable)
}

/* ---- The cut ---- */

/** The upright plane across the road that goes through the most plants near it: its x, and the road there. */
function cutPlace(places: Vec[], plants: Plant[]) {
  let best: {score: number; x: number; road: Vec} | undefined
  for (const road of places) {
    for (let x = road[0] - 2; x < road[0] + 2; x += 0.25) {
      const near = plants.filter((p) => Math.abs(p.at[1] - road[1]) < 32 && Math.abs(p.at[0] - x) < 0.4 * p.radius)
      const kinds = new Set(near.map((p) => p.species)).size
      const score = near.length + 2 * kinds + near.filter((p) => Math.abs(p.at[0] - x) < 0.15).length
      if (Math.abs(x) < 220 && (!best || score > best.score)) best = {score, x, road}
    }
  }
  assert.ok(best, 'nowhere to cut')
  return best
}
/** What is cut near the road, against what the outlines, the sizes and the ground's samples give. */
function compareCut(ctx: Context, tile: Tile, ground: Ref, look: Look, change: (s: RenderSettings) => void, x: number, road: Vec) {
  const [width, height] = [3000, 1500]
  using top = camera({from: [x, road[1] - 0.001, 900], to: [x, road[1], 200], height: 190}, 1200, 1200)
  top.hide(ground.text)
  top.faces = top.depth = true
  using above = rendered(ctx, top)
  using s = camera(look, width, height)
  s.faces = s.depth = true
  change(s)
  using r = rendered(ctx, s)
  const metres = (look.height as number) / height
  const cut = new Map<string, number>()
  const inBoth = new Map<string, number>()
  let farthest = 0, farthestAt = 0, columns = 0
  for (let px = 0; px < width; px++) {
    let surface: number[] | undefined
    for (let py = 0; py < height; py++) {
      if (!r.isCut(px, py)) continue
      const copy = r.instanceAt(px, py)
      if (copy) cut.set(copy, (cut.get(copy) ?? 0) + metres * metres)
      if (r.objectOf(r.idAt(px, py)) === ground.text) {
        /* Under a trunk that is cut the ground's edge can't be seen. */
        if (!surface && r.instanceAt(px, py - 1)) break
        surface ??= values(r.positionAt(px, py))
      }
      if (px === 0 || px === width - 1) inBoth.set(copy, 1)
    }
    /* Beside the road and its slopes the ground is as its samples say. */
    if (!surface || Math.abs(surface[1] - road[1]) < 20) continue
    columns++
    const off = Math.abs(surface[2] - groundAt(tile, surface[0], surface[1]))
    if (off > farthest) [farthest, farthestAt] = [off, surface[1]]
  }
  say(`the ground's cut face ends at most ${farthest.toFixed(2)} m from its samples, at y ${farthestAt.toFixed(1)}, in ${columns} columns of pixels`)
  const kinds = outlines(tile)
  for (const [copy, tip] of tipsIn(above)) {
    if (!cut.has(copy) || inBoth.has(copy)) continue
    try {
      const plant = measurePlant(ctx, kinds, copy, tip)
      const should = uprightCut(plant, x)
      say(`  ${plant.kind}, size ${plant.size.toFixed(3)}, ${(x - plant.at[0]).toFixed(2)} m beside its axis, at y ${plant.at[1].toFixed(1)}: ${(cut.get(copy) as number).toFixed(2)} m² of pixels, ${should.toFixed(2)} by its outline`)
    } catch (e) {
      say(`  a plant that another one hides from above: ${(e as Error).message.split('\n')[0]}`)
    }
  }
}
function drawCut(ctx: Context, tile: Tile, stand: Ref, ground: Ref) {
  const {x, road} = cutPlace(roadPlaces(ctx, stand, tile), plantsIn(ctx, ground, 0, 0, 500))
  say(`the cut is at x = ${x.toFixed(2)}, where the road is at y = ${road[1].toFixed(1)} and ${road[2].toFixed(1)} m high`)
  const cutIn = (colorFrom: string) => (s: RenderSettings) => {
    ok(s.cutAt('left', x))
    s.cut.colorFrom = colorFrom
    s.outline.on = colorFrom === 'object'
  }
  const [y, z] = [road[1], road[2]]
  const near: Look = {from: [x - 300, y, z + 9], to: [x, y, z + 9], height: 36}
  picture(ctx, 'cut', {from: [x - 95, y - 75, z + 62], to: [x, y + 4, z + 2], fovY: 0.75}, 2000, 1200, false, cutIn('settings'))
  picture(ctx, 'cutnear', near, 2400, 1200, false, cutIn('object'))
  if (wants('areas')) compareCut(ctx, tile, ground, {...near, height: 90}, cutIn('settings'), x, road)
}

/* ---- What it does ---- */

/** Each plant is a closed mesh of 16 sides with five rings of points and the tip: twice its 81 points less four. */
const TRIANGLES = 158

function countPlants(tile: Tile) {
  const counts = SPECIES.map((species) => {
    using session = open()
    makeStand(session.ctx, tile, species)
    return updateGenerated(session.ctx).find((r) => r.name === 'Stand')?.bodyCopies ?? 0
  })
  const all = counts.reduce((a, b) => a + b)
  say(`${tile.side} m: ${SPECIES.map((s, i) => `${s} ${counts[i]}`).join(', ')}, together ${all}; ${all * TRIANGLES} triangles of plants`)
}

/** The middle of several runs, each after `change`: what the blocks' updates take, and then a frame that draws the result. */
function measure(tile: Tile, what: string, change: (run: number) => Context) {
  const all: Record<string, number>[] = []
  for (let run = 0; run < 5; run++) {
    const ctx = change(run)
    const start = performance.now()
    const runs = updateGenerated(ctx)
    const row: Record<string, number> = {all: performance.now() - start}
    const add = (r: GeneratedUpdate) => {
      assert.equal(r.state, 'Ready', r.error)
      Object.assign(row, {[`${r.name} read`]: r.translateMs, [`${r.name} graph`]: r.runMs, [`${r.name} mesh`]: r.meshMs, [`${r.name} nodes`]: r.opRuns})
    }
    runs.forEach(add)
    row.rest = row.all - runs.reduce((sum, r) => sum + r.translateMs + r.runMs + r.meshMs, 0)
    using s = camera(slanted(tile), 1800, 1200)
    using r = rendered(ctx, s)
    Object.assign(row, {'frame: extract': r.extractMs, 'frame: render': r.renderMs - r.compileMs})
    all.push(row)
  }
  const middle = (key: string) => all.map((row) => row[key] ?? 0).sort((a, b) => a - b)[2].toFixed(0)
  say(`${what}: ${Object.keys(all[4]).map((key) => `${key} ${middle(key)}`).join(', ')}`)
}

function times(tile: Tile) {
  const sessions: Disposable[] = []
  let made: {ctx: Context; graph: {at(place: string): string}} | undefined
  measure(tile, 'the first update', () => {
    sessions.pop()?.[Symbol.dispose]()
    const session = open()
    sessions.push(session)
    made = {ctx: session.ctx, graph: makeStand(session.ctx, tile).graph}
    setTheScene(session.ctx)
    return session.ctx
  })
  const {ctx, graph} = made as NonNullable<typeof made>
  const set = (place: string, value: Writable) => {
    cdcc.set(ctx, graph.at(place), value)
    return ctx
  }
  measure(tile, 'another limit of the noise', (run) => set('d9/102.6', -0.199 + 0.001 * run))
  set('d9/102.6', -0.2)
  measure(tile, 'another shape of the oaks', (run) => set('d9/91.8', 17 + run))
  set('d9/91.8', 16)
  updateGenerated(ctx)
  const points = graph.at('d9/21.points')
  const bends = cdcc.get(ctx, points) as unknown as Record<string, number | string>[]
  measure(tile, 'the road moved', (run) => (moveRoad(ctx, points, bends, 5 * (run + 1)), ctx))
  moveRoad(ctx, points, bends, 0)
  updateGenerated(ctx)
  measure(tile, 'layers of another thickness in the record', (run) => set('d9/104.3', 1.1 + 0.1 * run))
  sessions.pop()?.[Symbol.dispose]()
}

interface Scene {
  ctx: Context
  ground: Ref
  stand: Ref
  /** Moves a point of the road by so many metres along y. */
  moveRoad(by: number): void
}
function withTile(tile: Tile, pictures: (scene: Scene) => void) {
  say(`---- ${tile.side} m ----`)
  if (wants('times')) times(tile)
  using session = open()
  const ctx = session.ctx
  const {graph, ground, stand, madeMs} = makeStand(ctx, tile)
  setTheScene(ctx)
  say(`the graphs were made in ${madeMs.toFixed(0)} ms`)
  const first = update(ctx, 'the first update')
  const faces = (name: string) => cdcc.get(ctx, `generated["${name}"].faces.length`)
  say(`${first?.bodyCopies} plants are copies, and ${first?.kindsWithRooms} kinds are not. They have ${faces('Stand')} faces, the ground ${faces('Ground')}`)
  if (wants('times')) {
    timeRender(ctx, tile)
    countPlants(tile)
  }
  const points = graph.at('d9/21.points')
  const bends = cdcc.get(ctx, points) as unknown as Record<string, number | string>[]
  pictures({ctx, ground, stand, moveRoad: (by) => moveRoad(ctx, points, bends, by)})
}

/** Posts of 14 m along the power line, only to show its course. The graph has no power line, only the ground kept free for it. */
function helperPosts(ctx: Context, tile: Tile) {
  const material = cdcc.run(ctx, 'render.material.new', {name: 'helper', baseColor: [0.9, 0.16, 0.02], roughness: 0.7}, {lastUsed: false}).material as Ref
  const [a, b] = tile.line
  const count = 14
  for (let i = 0; i <= count; i++) {
    const [x, y] = [0, 1].map((k) => a[k] + ((b[k] - a[k]) * i) / count)
    const {object} = box(ctx, [0.6, 0.6, 14.5], {name: `Helper post ${i + 1}`, location: [x - 0.3, y - 0.3, groundAt(tile, x, y) - 0.5]})
    cdcc.run(ctx, 'render.material.assign', {target: object as Ref, material})
  }
}

mkdirSync(out, {recursive: true})
if (['times', 'tile', 'above', 'low', 'inside', 'close', 'oak', 'cut', 'cutnear', 'areas', 'foot', 'edge', 'along', 'driver', 'line', 'moved'].some(wants)) {
  withTile(SMALL, ({ctx, ground, stand, moveRoad}) => {
    const above: Look = {from: [0, -0.001, 900], to: [0, 0, 200], height: 630}
    picture(ctx, 'tile', slanted(SMALL))
    picture(ctx, 'above', above, 1500, 1500)
    const [x, y] = [-40, -120]
    picture(ctx, 'low', {from: [x, y, groundAt(SMALL, x, y) + 30], to: [x + 45, y + 90, groundAt(SMALL, x + 45, y + 90)], fovY: 0.8})
    if (['along', 'driver'].some(wants)) {
      const road = roadPlaces(ctx, stand, SMALL)
      picture(ctx, 'along', {...alongRoad(road, -200, 25, 0, 110), fovY: 0.85})
      picture(ctx, 'driver', {...alongRoad(road, -15, 1.2, 1.75, 45), fovY: 0.75, ev100: 13.2}, 1800, 1200, true)
    }
    if (wants('edge')) {
      const plants = plantsIn(ctx, ground, 0, 0, 640)
      const farthest = (axis: number, sign: number) => Math.max(...plants.map((p) => sign * p.at[axis])).toFixed(2)
      say(`${plants.length} plants seen from below; their trunks reach ${farthest(0, -1)} m west, ${farthest(0, 1)} east, ${farthest(1, -1)} south, ${farthest(1, 1)} north`)
    }
    if (wants('foot')) picture(ctx, 'foot', footLook(SMALL, plantsIn(ctx, ground, 0, 0, 600)), 1500, 1000, true)
    if (['cut', 'cutnear', 'areas'].some(wants)) drawCut(ctx, SMALL, stand, ground)
    if (['inside', 'close', 'oak'].some(wants)) {
      const plants = plantsIn(ctx, ground, 0, 0, 300)
      picture(ctx, 'inside', insideLook(SMALL, plants, 0, 0, 300), 1800, 1200, true)
      picture(ctx, 'close', closeLook(SMALL, plants, 32), 1800, 1200, true)
      picture(ctx, 'oak', oakLook(SMALL, plants), 1800, 1200, true)
    }
    if (wants('moved')) {
      moveRoad(30)
      update(ctx, 'the road moved by 30 m')
      picture(ctx, 'moved', above, 1500, 1500)
      moveRoad(0)
      update(ctx, 'the road moved back')
    }
    if (wants('line')) {
      helperPosts(ctx, SMALL)
      const [a, b] = SMALL.line
      const [dx, dy] = [b[0] - a[0], b[1] - a[1]].map((d) => d / distance(a, b))
      const from = [a[0] - 100 * dx - 40 * dy, a[1] - 100 * dy + 40 * dx]
      picture(ctx, 'line', {from: [from[0], from[1], 345], to: [a[0] + 170 * dx + 20 * dy, a[1] + 170 * dy - 20 * dx, 215], fovY: 0.7})
    }
  })
}
if (['times', 'large'].some(wants)) withTile(LARGE, ({ctx}) => picture(ctx, 'large', slanted(LARGE)))
