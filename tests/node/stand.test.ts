/**
 * A generated wood, small: the graph `stand` of UberTopo's plan 8 on 100 m of ground with a road, made from UberTopo's own
 * text (stand_maker.ts). It checks what only forgedcc can: plants of many sizes, drawn as copies, have the pictures, the
 * faces and the cut faces that they should have, and an edit leaves the plants alone that it doesn't concern.
 *
 * The cases share one document, because making it takes most of the time, and go from the first to the last.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import type {Context, Ref} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import {pickKey, updateGenerated} from 'forgedcc-script'

import {GraphMaker} from './graph_maker.ts'
import {groundAt, makeStand, paintStand, TINY} from './stand_maker.ts'
import {levelCut, measurePlant, outlines, tipsIn, viewFromAbove, type Plant} from './stand_plants.ts'
import {gpu, hostOf, ok, open, rendered, renderer, settings, values, type RenderResult, type RenderSettings} from './support.ts'

/** A plant has 81 faces: its foot, and five rings of 16. */
const FACES = 81
/** Points are on a grid of 2^-13 m. A point of a plant that was made in its size is less than this from where a copy has it. */
const OFF = 3e-4
/** The same for the depth of a pixel, where a steep face makes more of it. */
const DEPTH = 5e-3

interface Wood {
  ctx: Context
  stand: Ref
  ground: Ref
  graph: ReturnType<typeof makeStand>['graph']
  /** By the key of their copies. */
  plants: Map<string, Plant>
}
let made: Wood | undefined
/** The document, with each plant measured. */
function wood(): Wood {
  if (made) return made
  const {ctx} = open()
  const {stand, ground, graph} = makeStand(ctx, TINY)
  paintStand(ctx)
  const kinds = outlines(TINY)
  /* Finer than the others, because the tips of small hazels have to be seen. */
  using r = draw(ctx, (s) => s.hide(ground.text), 320)
  const plants = new Map(Array.from(tipsIn(r), ([copy, tip]) => [copy, measurePlant(ctx, kinds, copy, tip)]))
  return (made = {ctx, stand, ground, graph, plants})
}

type Change = (s: RenderSettings) => void
const PIXELS = 256
/** The whole tile from above, without perspective. */
function draw(ctx: Context, change: Change, pixels = PIXELS): RenderResult {
  using s = settings(pixels, pixels) as RenderSettings & {orthographic: boolean; orthoHeight: number; farClip: number}
  s.lookFrom(0, 0, 400, 0, 0, 0)
  s.cameraFrom = 'settings'
  s.orthographic = true
  s.orthoHeight = TINY.side
  s.farClip = 1000
  s.faces = s.depth = s.normals = true
  change(s)
  return rendered(renderer()(hostOf(ctx), s))
}
/** From the south, a little above the crowns. */
const slanted: Change = (s) => {
  const t = s as RenderSettings & {orthographic: boolean; orthoHeight: number}
  t.lookFrom(-60, -120, 330, 0, 0, 268)
  t.orthoHeight = 90
}
/** Whether one of the three channels differs by more than 3 of 255. */
const farApart = (a: number, b: number) => [0, 8, 16].some((k) => Math.abs(((a >>> k) & 255) - ((b >>> k) & 255)) > 3)
/** In how many pixels the color differs at all. */
function differing(a: RenderResult, b: RenderResult) {
  let n = 0
  for (let y = 0; y < a.height; y++) for (let x = 0; x < a.width; x++) n += +(a.colorAt(x, y) !== b.colorAt(x, y))
  return n
}
/** The members of the face that a render's `faceAt` gave. */
function faceOf(ctx: Context, block: string, ref: string) {
  const key = (/faces\["([^"]+)"\]/.exec(ref) as RegExpExecArray)[1]
  const path = `generated["${block}"].faces["${key}"]`
  const [part, material, area] = ['class', 'material', 'area'].map((name) => cdcc.get(ctx, `${path}.${name}`))
  return {placement: key.split('/')[0], path, part, material, area: area as number}
}
const areas = (r: RenderResult) => new Map(Array.from(r.cutAreas(), (line) => [line.slice(line.indexOf(' ') + 1), Number(line.split(' ')[0])]))

test('render: every plant of the wood is a copy, in its own size', {skip: gpu}, (t) => {
  const {ctx, plants} = wood()
  const list = [...plants.values()]
  assert.deepEqual(updateGenerated(ctx), [], 'nothing changed since the picture')
  using copies = fd.generatedCopies(ctx, (cdcc.get(ctx, 'generated["Stand"]') as Ref).text)
  assert.equal(JSON.parse(copies.value).bodyCopies, plants.size)
  assert.equal(cdcc.get(ctx, 'generated["Stand"].faces.length'), plants.size * FACES, 'no plant is in the mesh')
  assert.equal(new Set(list.map((p) => p.placement)).size, plants.size)
  const sizes = list.map((p) => p.size)
  assert.ok(sizes.every((s) => s > 0.7 - 1e-3 && s < 1.3 + 1e-3) && Math.max(...sizes) - Math.min(...sizes) > 0.5, sizes.join())
  /* Between the samples the ground is a little higher or lower than groundAt() says. */
  for (const p of list) assert.ok(Math.abs(p.at[2] - groundAt(TINY, p.at[0], p.at[1])) < 0.1, `${p.copy} isn't on the ground`)
  const count = (species: string) => list.filter((p) => p.species === species).length
  t.diagnostic(`${plants.size} plants: ${['oak', 'pine', 'hazel'].map((s) => `${s} ${count(s)}`).join(', ')}; sizes ${Math.min(...sizes).toFixed(3)} to ${Math.max(...sizes).toFixed(3)}`)
})

test('render: the face at a pixel is that of the right plant', {skip: gpu}, (t) => {
  const {ctx, plants} = wood()
  const [mesh, copies] = [false, true].map((on) => {
    ok(fd.listGeneratedBodies(ctx, on))
    return draw(ctx, () => {})
  })
  using a = mesh, b = copies
  const view = viewFromAbove(0, 0, TINY.side, PIXELS)
  let other = 0, picksOther = 0, seen = 0
  const picked = new Set<string>()
  for (let y = 0; y < PIXELS; y++) {
    for (let x = 0; x < PIXELS; x++) {
      const copy = b.instanceAt(x, y)
      assert.equal(a.instanceAt(x, y), '')
      other += +(a.faceAt(x, y) !== b.faceAt(x, y))
      if (!copy) continue
      seen++
      if (x % 4 || y % 4) continue
      const plant = plants.get(copy) as Plant
      const face = faceOf(ctx, 'Stand', b.faceAt(x, y))
      assert.equal(face.placement, plant.placement)
      assert.equal(face.material, face.part === 'crown' ? `${plant.species} leaves` : 'bark')
      const at = values(b.positionAt(x, y))
      const reach = Math.max(...plant.outline.map(([r]) => r)) * plant.size
      assert.ok(Math.hypot(at[0] - plant.at[0], at[1] - plant.at[1]) < reach + 0.01, `${copy} reaches too far`)
      const hit = pickKey(ctx, view, x + 0.5, y + 0.5)
      picked.add(copy)
      /* At the edge between two faces the picture and the pick can choose differently. */
      if (hit?.path !== face.path) picksOther++
    }
  }
  assert.ok(seen > 5000 && picked.size === plants.size, `${seen} pixels of ${picked.size} plants`)
  t.diagnostic(`${seen} pixels of plants. As copies ${other} have another face, and ${picksOther} of ${picked.size} plants' picks`)
  assert.ok(other < 40 && picksOther < 40)
})

test('render: another limit of the noise leaves the other plants as they are', {skip: gpu}, (t) => {
  const {ctx, graph, plants} = wood()
  using before = draw(ctx, slanted)
  cdcc.set(ctx, graph.at('d9/102.6'), -0.1)
  const run = updateGenerated(ctx).find((r) => r.name === 'Stand')
  assert.equal(run?.state, 'Ready')
  using after = draw(ctx, slanted)
  const left = new Set(tipsIn(after).keys())
  assert.ok([...left].every((copy) => plants.has(copy)), 'a stricter limit brings no plants')
  assert.ok(left.size > 10 && left.size < plants.size - 10, `${left.size} plants are left`)
  /* The faces that were there have the same keys and members, and look the same but for shadows of plants that went. */
  let shared = 0
  for (let y = 0; y < PIXELS; y++) {
    for (let x = 0; x < PIXELS; x++) {
      const copy = before.instanceAt(x, y)
      if (!left.has(copy)) continue
      shared++
      assert.equal(after.instanceAt(x, y), copy)
      assert.equal(after.faceAt(x, y), before.faceAt(x, y))
      assert.ok(Math.abs(after.depthAt(x, y) - before.depthAt(x, y)) < DEPTH)
    }
  }
  assert.ok(shared > 500, `${shared} pixels`)
  cdcc.undo(ctx)
  using back = draw(ctx, slanted)
  assert.ok(back.warningCount() === 0 && differing(before, back) === 0, 'undone, it is the first picture')
  t.diagnostic(`${plants.size} plants, then ${left.size}, with ${shared} pixels in both pictures; ${run?.opRuns} nodes ran`)
})

/** Each plant as an object of its own, by the key of its copy: one body with the size in its points, made by `body.realize`. */
function addObjects({ctx, graph, plants}: Wood): Map<string, Ref> {
  /* A group that takes the plant out of a square of 40 cm. */
  const one = GraphMaker.make(ctx, 'one plant')
  const [rows, x, y] = [one.addInput('plants', 'proc.coll'), one.addInput('x', 'float'), one.addInput('y', 'float')]
  let corners: ReturnType<GraphMaker['add']> | undefined
  for (const [key, right, up] of [['a', -0.2, -0.2], ['b', 0.2, -0.2], ['c', 0.2, 0.2], ['d', -0.2, 0.2]] as const) {
    const [cx, cy] = [one.add('math.add', 'value', {a: x, b: right}), one.add('math.add', 'value', {a: y, b: up})]
    corners = one.add('corner.add', 'items', {key, x: cx, y: cy, ...(corners && {before: corners})})
  }
  const area = one.add('profile.make', 'profile', {before: corners as NonNullable<typeof corners>})
  const row = one.add('filter', 'match', {items: rows, flags: one.add('query.inside', 'flags', {points: rows, area})})
  const body = one.add('body.realize', 'body', {parts: one.add('assembly.add', 'parts', {name: 'plant', items: row})})
  const prototype = one.add('proto.make.body', 'prototype', {content: body})
  const frame = one.add('frame.make', 'frame', {at: [0, 0, 0]})
  one.addOutput('plant', 'proc.coll', one.add('place.set', 'items', {prototype, frame}))

  return new Map(
    Array.from(plants.values(), (plant, i) => {
      const name = `Plant ${i}`
      const run = graph.root.addGroup(one, {plants: graph.output('plants'), x: plant.at[0], y: plant.at[1]})
      graph.root.addOutput(name, 'proc.coll', run.output('plant'))
      const {object} = cdcc.run(ctx, 'ubertopo.generated.new', {name}) as {object: Ref}
      cdcc.set(ctx, `generated["${name}"].graph`, cdcc.get(ctx, graph.root.path) as Ref)
      cdcc.set(ctx, `generated["${name}"].output`, name)
      return [plant.copy, object]
    })
  )
}

/** Where the picture of the copies differs from that of the objects. */
function compare({ctx, plants}: Wood, objects: Map<string, Ref>, copies: RenderResult, own: RenderResult) {
  const list = [...plants.values()]
  const plantOf = new Map(list.map((plant, i) => [(objects.get(plant.copy) as Ref).text, i]))
  let seen = 0, others = 0, colors = 0
  const faces = new Map<string, [number, string]>()
  for (let y = 0; y < PIXELS; y++) {
    for (let x = 0; x < PIXELS; x++) {
      const copy = copies.instanceAt(x, y)
      const i = plantOf.get(own.objectOf(own.idAt(x, y)))
      if (!copy && i === undefined) continue
      seen++
      const [face, ownFace] = [copies.faceAt(x, y), own.faceAt(x, y)]
      /* An edge is up to 0.3 mm beside the other one, so a few pixels there show the neighbour. */
      const same = i !== undefined && copy === list[i].copy && !face === !ownFace && copies.isCut(x, y) === own.isCut(x, y)
      if (!same || Math.abs(copies.depthAt(x, y) - own.depthAt(x, y)) > DEPTH) others++
      else {
        colors += +farApart(copies.colorAt(x, y), own.colorAt(x, y))
        if (face) faces.set(face, [i, ownFace])
      }
    }
  }
  /* A copy's face says of itself what the face of the object does, with the area that its size gives it. */
  let wrong = 0
  for (const [face, [i, ownFace]] of faces) {
    const [a, b] = [faceOf(ctx, 'Stand', face), faceOf(ctx, `Plant ${i}`, ownFace)]
    wrong += +(a.part !== b.part || a.material !== b.material || Math.abs(a.area - b.area) > 4 * OFF * Math.sqrt(a.area))
  }
  return {seen, others, colors, faces: faces.size, wrong}
}

test('render: the wood is the same as with an object for each plant, whole and cut', {skip: gpu}, (t) => {
  const all = wood()
  const {ctx, plants, stand} = all
  const objects = addObjects(all)
  assert.ok(updateGenerated(ctx).every((r) => r.state === 'Ready'))
  const area = (r: RenderResult, object: Ref) => areas(r).get(object.text) ?? 0
  const overlapping = (r: RenderResult) => Array.from(r.overlaps(), (line) => Number(line.split(' ')[0])).reduce((a, b) => a + b, 0)

  /* The low plane goes through the ground, trunks and hazels, and the high one through crowns. */
  for (const plane of [undefined, 264, 270]) {
    const change = (s: RenderSettings) => (plane === undefined ? slanted(s) : ok(s.cutAt('top', plane)))
    using own = draw(ctx, (s) => (change(s), s.hide(stand.text)))
    using copies = draw(ctx, (s) => (change(s), objects.forEach((object) => s.hide(object.text))))
    const what = plane === undefined ? 'whole' : `cut at ${plane} m`
    const {seen, others, colors, faces, wrong} = compare(all, objects, copies, own)
    t.diagnostic(`${what}: of ${seen} pixels ${others} show something else, and ${colors} have another color; ${faces} faces`)
    assert.ok(seen > 300 && faces > 80 && others < 40 && colors < 10 + seen / 100 && wrong === 0, `${what}: ${others} pixels, ${colors} colors and ${wrong} of ${faces} faces are others`)
    if (plane === undefined) continue

    /* The cut faces have the area that the outline of the prototype gives at that height, in the plant's size. */
    let expected = 0, count = 0
    for (const plant of plants.values()) {
      const should = levelCut(plant, plane), is = area(own, objects.get(plant.copy) as Ref)
      assert.ok(Math.abs(is - should) < 0.03, `${what}: ${plant.kind} of size ${plant.size} has ${is} m² and not ${should}`)
      expected += should
      count += +(should > 0)
    }
    const filled = area(copies, stand)
    t.diagnostic(`  ${count} plants fill ${filled} m², and ${expected.toFixed(3)} by their outlines and sizes`)
    assert.ok(count > 30 && Math.abs(filled - expected) < 0.02 + 1e-4 * expected, `${what}: ${filled} m² and not ${expected}`)
    /* What the ground and the plants both fill. */
    assert.ok(Math.abs(overlapping(copies) - overlapping(own)) < 0.01, `${what}: ${overlapping(copies)} ${overlapping(own)}`)
    assert.equal(overlapping(own) > 0.1, plane === 264)
  }
})
