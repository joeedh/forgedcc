/**
 * Pictures of a generated wood: the graph `stand` of UberTopo's plan 8, made in a document from its text. It isn't a test, and
 * needs an UberTopo that has the ops of plan 8 up to prune.spacing. To run it by hand, with FORGEDCC_ADAPTER=hardware:
 *
 *   node tests/node/run.mjs --addon build/native-clang/source/forgedcc/RelWithDebInfo/forgedcc.node --suites pictures/stand.ts
 *
 * - It writes to the folder FORGEDCC_RENDER_OUT.
 * - FORGEDCC_SHOTS names what is wanted, such as `tile,inside`: tile, above, low, inside, close and foot are pictures of the
 *   tile of 600 m, and large one of 2 km. `times` prints times and counts, and `edge` how far the trunks reach. The default
 *   is everything, which takes about 3 minutes.
 * - FORGEDCC_SMOKE_LIMIT is the number of seconds that run.mjs allows, if they aren't enough.
 *
 * The road is left out, because the mask that keeps plants off it isn't built. So are the other two masks and the record.
 */
import assert from 'node:assert/strict'
import {mkdirSync, readFileSync} from 'node:fs'
import {join} from 'node:path'

import * as cdcc from 'coredcc-script'
import type {Context, Ref} from 'coredcc-script'
import {elementPath, updateGenerated} from 'forgedcc-script'

import {makeGraphFromText} from '../graph_text.ts'
import {hostOf, open, renderer, settings, values, type RenderResult, type RenderSettings} from '../support.ts'

const root = process.env.FORGEDCC_ROOT ?? '.'
const out = process.env.FORGEDCC_RENDER_OUT ?? process.env.FORGEDCC_OUT ?? '.'
const wanted = process.env.FORGEDCC_SHOTS?.split(',')
const wants = (shot: string) => !wanted || wanted.includes(shot)
const say = (text: string) => console.log(text)
const readText = (name: string) => readFileSync(join(root, 'extern/UberTopo/source/ubertopo/tests/data/proc', name), 'utf8')

type Vec = [number, number, number]
const SPECIES = ['oak', 'pine', 'hazel'] as const
type Species = (typeof SPECIES)[number]
interface Tile {
  values: string
  /** Its side in metres, and its samples with a margin of 10 on each side. */
  side: number
  samples: number
}
const SMALL: Tile = {values: 'stand.values.txt', side: 600, samples: 141}
const LARGE: Tile = {values: 'stand.large.values.txt', side: 2000, samples: 421}

/* ---- The ground: large_height() of UberTopo's tests/support/proc_terrain_proof.h ---- */

function wave(at: number, period: number) {
  const t = (at % period) / period
  return 16 * t * t * (1 - t) * (1 - t)
}
const sample = (row: number, column: number) =>
  200 + 26 * wave(column + 60, 210) + 30 * wave(row + 100, 250) + 9 * wave(column + row, 113) + 4 * wave(2 * column + 900 - row, 97)

/** The ground's height between the samples, near enough to stand a camera on it. */
function groundAt(tile: Tile, x: number, y: number) {
  const [column, row] = [x, y].map((v) => (v + tile.side / 2) / 5 + 10)
  const [c, r] = [Math.floor(column), Math.floor(row)]
  const [u, v] = [column - c, row - r]
  return (1 - v) * ((1 - u) * sample(r, c) + u * sample(r, c + 1)) + v * ((1 - u) * sample(r + 1, c) + u * sample(r + 1, c + 1))
}

/* ---- The document ---- */

/** Replaces the only place in `text` that has `from`. */
function replaced(text: string, from: string, to: string) {
  assert.equal(text.split(from).length, 2, `'${from}' has to be there once`)
  return text.replace(from, () => to)
}

/** The texts without what isn't built, and with leaves of another name for each species. With `only`, plants of one species. */
function standTexts(tile: Tile, only?: Species) {
  let graph = readText('stand.graph.txt')
  let numbers = readText(tile.values)
  /* Only the noise takes plants away. */
  graph = replaced(graph, '    items = in 1\n    flags = 113 flags\n', `    items = in 1\n    flags = ${only ? 122 : 102} flags\n`)
  /* The ground's body without the road in it. */
  graph = replaced(graph, '    content = 42 body\n', '    content = 17 body\n')
  /* The groups `plant` and `species` get an input for the leaves' material. */
  graph = replaced(graph, '  in 3 connector "connectors"\n', '  in 3 connector "connectors"\n  in 4 string "leaves"\n')
  graph = replaced(graph, '    yes_text = value\n', '    yes_text = in 4\n')
  graph = replaced(graph, '  in 8 int "segments"\n', '  in 8 int "segments"\n  in 9 string "leaves"\n')
  graph = graph.replaceAll('    2 = in 8\n    3 = none\n', '    2 = in 8\n    3 = none\n    4 = in 9\n')
  SPECIES.forEach((name, i) => {
    const next = i < 2 ? `  node ${92 + i} group d2\n` : '  node 101 group d3\n    1 = 51 profile\n'
    graph = replaced(graph, `    8 = value\n${next}`, `    8 = value\n    9 = value\n${next}`)
    numbers = replaced(numbers, `value d9/${91 + i}.8 16\n`, `value d9/${91 + i}.8 16\nvalue d9/${91 + i}.9 "${name} leaves"\n`)
  })
  if (only) {
    const nodes = ['node 120 attr.get', '  param name "species"', '  items = in 1', 'node 121 column.is', '  a = 120 values', '  text = value']
    nodes.push('node 122 logic', '  param kind and', '  a = 102 flags', '  b = 121 flags', '')
    graph = replaced(graph, '  node 103 query.inside\n', nodes.map((n) => n && `  ${n}\n`).join('') + '  node 103 query.inside\n')
    numbers = replaced(numbers, 'value d4/101.size 60\n', `value d4/101.size 60\nvalue d4/121.text "${only}"\n`)
  }
  return {graph, values: numbers}
}

/** Two objects that show one graph: `Ground` its tile, and `Stand` its plants. */
function makeStand(ctx: Context, tile: Tile, only?: Species) {
  const heights = new Float64Array(tile.samples * tile.samples)
  for (let r = 0; r < tile.samples; r++) for (let c = 0; c < tile.samples; c++) heights[r * tile.samples + c] = sample(r, c)
  const bytes = new Uint8Array(heights.buffer)
  const {block} = cdcc.run(ctx, 'ubertopo.heights.new', {name: 'Hills', rows: tile.samples, columns: tile.samples, values: bytes}) as {block: Ref}
  const stand = cdcc.run(ctx, 'ubertopo.generated.new', {name: 'Stand'}) as {object: Ref; graph: Ref}
  const ground = cdcc.run(ctx, 'ubertopo.generated.new', {name: 'Ground'}) as {object: Ref}
  const names = {d1: 'plant', d2: 'species', d3: 'seedlings', d4: 'masks', d5: 'shapes', d6: 'placing'}
  const start = performance.now()
  const graph = makeGraphFromText(ctx, {
    ...standTexts(tile, only), outputs: ['tile', 'plants'], into: 'graphs["Stand"]', grids: {'d9/16.heights': block}, names,
  })
  const madeMs = performance.now() - start
  cdcc.set(ctx, 'generated["Ground"].graph', cdcc.get(ctx, 'graphs["Stand"]') as Ref)
  cdcc.set(ctx, 'generated["Ground"].output', 'tile')
  cdcc.set(ctx, 'generated["Stand"].output', 'plants')
  return {stand: stand.object, ground: ground.object, graph, madeMs}
}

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

/** Materials by the names that the graph gives its faces, a sun and a sky. */
function setTheScene(ctx: Context) {
  const paint = (name: string, baseColor: Vec, roughness: number) => cdcc.run(ctx, 'render.material.new', {name, baseColor, roughness}, {lastUsed: false})
  paint('grass', [0.13, 0.17, 0.055], 1)
  paint('earth', [0.16, 0.1, 0.06], 1)
  paint('bark', [0.13, 0.085, 0.055], 0.95)
  paint('oak leaves', [0.075, 0.16, 0.03], 0.85)
  paint('pine leaves', [0.025, 0.085, 0.045], 0.85)
  paint('hazel leaves', [0.2, 0.27, 0.05], 0.85)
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
function picture(ctx: Context, name: string, look: Look, width = 1800, height = 1200, bounced = false) {
  if (!wants(name)) return
  using s = camera(look, width, height)
  s.accumulate = 64
  s.environmentShadows = true
  s.sunShadowSplit = 'always'
  s.bouncedLight.on = bounced
  s.displayPath = join(out, `${name}.png`)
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

/** The foot of the oak on the steepest ground, from below it: whether a flat foot shows a gap there. */
function footLook(tile: Tile, plants: Plant[]): Look {
  const slopeAt = ([x, y]: [number, number]) =>
    [groundAt(tile, x + 2, y) - groundAt(tile, x - 2, y), groundAt(tile, x, y + 2) - groundAt(tile, x, y - 2)].map((d) => d / 4)
  const steepness = (p: Plant) => Math.hypot(...slopeAt(p.at))
  const {at, radius} = plants.filter((p) => p.species === 'oak').reduce((a, b) => (steepness(b) > steepness(a) ? b : a))
  const [sx, sy] = slopeAt(at)
  const slope = Math.hypot(sx, sy)
  say(`the steepest ground under an oak rises ${(100 * slope).toFixed(0)} %, and its crown has a radius of ${radius.toFixed(1)} m`)
  /* Below the oak and a little to the side of it. */
  const [ux, uy] = [-sx / slope, -sy / slope]
  const from = [at[0] + 2.4 * ux - 1.2 * uy, at[1] + 2.4 * uy + 1.2 * ux]
  return {from: [from[0], from[1], groundAt(tile, from[0], from[1]) + 0.35], to: [at[0], at[1], groundAt(tile, at[0], at[1]) + 0.1], fovY: 0.5, ev100: 12.6}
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

function withTile(tile: Tile, pictures: (ctx: Context, ground: Ref) => void) {
  say(`---- ${tile.side} m ----`)
  using session = open()
  const ctx = session.ctx
  const {graph, ground, madeMs} = makeStand(ctx, tile)
  setTheScene(ctx)
  say(`the graphs were made in ${madeMs.toFixed(0)} ms`)
  const first = update(ctx, 'the first update')
  say(`${first?.bodyCopies} plants are copies, and ${first?.kindsWithRooms} kinds are not. They have ${cdcc.get(ctx, 'generated["Stand"].faces.length')} faces`)
  if (wants('times')) {
    const limit = graph.at('d9/102.6')
    for (const above of [-0.19, -0.18, -0.17]) {
      cdcc.set(ctx, limit, above)
      update(ctx, `the noise above ${above}`)
    }
    cdcc.set(ctx, limit, -0.2)
    update(ctx, 'the noise above -0.2 again')
    timeRender(ctx, tile)
    countPlants(tile)
  }
  pictures(ctx, ground)
}

mkdirSync(out, {recursive: true})
if (['times', 'tile', 'above', 'low', 'inside', 'close', 'foot', 'edge'].some(wants)) {
  withTile(SMALL, (ctx, ground) => {
    picture(ctx, 'tile', slanted(SMALL))
    picture(ctx, 'above', {from: [0, -0.001, 900], to: [0, 0, 200], height: 630}, 1500, 1500)
    const [x, y] = [-40, -120]
    picture(ctx, 'low', {from: [x, y, groundAt(SMALL, x, y) + 30], to: [x + 45, y + 90, groundAt(SMALL, x + 45, y + 90)], fovY: 0.8})
    if (wants('edge')) {
      const plants = plantsIn(ctx, ground, 0, 0, 640)
      const farthest = (axis: number, sign: number) => Math.max(...plants.map((p) => sign * p.at[axis])).toFixed(2)
      say(`${plants.length} plants seen from below; their trunks reach ${farthest(0, -1)} m west, ${farthest(0, 1)} east, ${farthest(1, -1)} south, ${farthest(1, 1)} north`)
    }
    if (['inside', 'close', 'foot'].some(wants)) {
      const plants = plantsIn(ctx, ground, 0, 0, 300)
      picture(ctx, 'inside', insideLook(SMALL, plants, 0, 0, 300), 1800, 1200, true)
      picture(ctx, 'foot', footLook(SMALL, plants), 1500, 1000, true)
      picture(ctx, 'close', closeLook(SMALL, plants, 32), 1800, 1200, true)
    }
  })
}
if (['times', 'large'].some(wants)) withTile(LARGE, (ctx) => picture(ctx, 'large', slanted(LARGE)))
