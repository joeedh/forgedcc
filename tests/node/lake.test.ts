/**
 * A tile with a lake, an island, a river, a road on a dam and trees: the graph `lake_and_river` of UberTopo's plan 11, made from
 * UberTopo's own text (lake_maker.ts). It checks what a user sees: water covers exactly the ground that is lower than its
 * surface, the road stays above it, trees keep away from both, and a script can change the lake's level.
 *
 * The cases share one document, and each leaves it as it was.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {elementPath, pickKey, updateGenerated} from 'forgedcc-script'

import {makeLake, paintLake, PARTS, VALUES, type Lake, type Part} from './lake_maker.ts'
import {viewFromAbove} from './stand_plants.ts'
import {gpu, hostOf, open, rendered, renderer, settings, values, type RenderResult, type RenderSettings} from './support.ts'

/** The lake's level in UberTopo's text. */
const LEVEL = 39.5
/** The side of the tile in metres. The pictures from above have a pixel for each square metre. */
const SIDE = 400

let made: Lake | undefined
function lake(): Lake {
  if (made) return made
  made = makeLake(open().ctx)
  paintLake(made.ctx)
  update()
  return made
}
function update() {
  const runs = updateGenerated((made as Lake).ctx)
  assert.deepEqual(runs.map((r) => [r.name, r.state, r.error]).sort(), Object.keys(PARTS).map((name) => [name, 'Ready', '']).sort())
}
const setLevel = (level: number) => cdcc.set(lake().ctx, lake().graph.at(VALUES.level), level)

/** What a click from above shows at a place. */
function clickOn(x: number, y: number) {
  const hit = pickKey(lake().ctx, viewFromAbove(x, y, 1, 33), 16.5, 16.5)
  assert.ok(hit, `nothing at ${x} ${y}`)
  return {block: hit.generated, material: cdcc.get(lake().ctx, `${hit.path}.material`), z: hit.pick.point[2]}
}
const near = (a: number, b: number, what: string, by: number) => assert.ok(Math.abs(a - b) < by, `${what}: ${a}, and not ${b}`)

interface Pixel {
  path: string
  block: string
  material: string
  placement: string
}
/** The tile from above without the objects `hidden`. */
function fromAbove(...hidden: Part[]) {
  const {ctx, objects} = lake()
  using s = settings(SIDE, SIDE) as RenderSettings & {orthographic: boolean; orthoHeight: number; farClip: number}
  s.cameraFrom = 'settings'
  s.lookFrom(0, 0, 400, 0, 0, 0)
  s.orthographic = true
  s.orthoHeight = SIDE
  s.farClip = 1000
  s.faces = s.depth = true
  for (const name of hidden) s.hide(objects[name].text)
  const r: RenderResult = rendered(renderer()(hostOf(ctx), s))
  const faces = new Map<string, Pixel>()
  return {
    [Symbol.dispose]: () => r[Symbol.dispose](),
    height: (x: number, y: number) => values(r.positionAt(x, y))[2],
    at(x: number, y: number): Pixel {
      const ref = r.faceAt(x, y)
      assert.notEqual(ref, '', `a hole at ${x} ${y}`)
      let face = faces.get(ref)
      if (!face) {
        const path = elementPath(ctx, ref) as string
        const [material, placement] = ['material', 'placement'].map((m) => cdcc.get(ctx, `${path}.${m}`) as string)
        face = {path, block: (/^generated\["(\w+)"\]/.exec(path) as RegExpExecArray)[1], material, placement}
        faces.set(ref, face)
      }
      return face
    },
  }
}
function eachPixel(use: (x: number, y: number) => void) {
  for (let y = 0; y < SIDE; y++) for (let x = 0; x < SIDE; x++) use(x, y)
}

test('lake: a click gives the water at its level, which a script can change', () => {
  const {ctx} = lake()
  assert.deepEqual(clickOn(50, -30), {block: 'Water', material: 'water', z: LEVEL})
  assert.deepEqual([clickOn(20, 0).block, clickOn(20, 0).material], ['Ground', 'grass'], 'the island')
  const river = clickOn(-150, 45)
  assert.equal(river.block, 'Water')
  near(river.z, 42.67, 'the river', 0.05)

  setLevel(40)
  update()
  assert.deepEqual(clickOn(50, -30), {block: 'Water', material: 'water', z: 40})
  near(clickOn(-150, 45).z, river.z, 'the river far from the lake', 0.02)
  cdcc.undo(ctx)
  update()
  assert.equal(clickOn(50, -30).z, LEVEL)
})

test('lake: a level at which the lake runs out is an error that names the highest one', () => {
  const {ctx} = lake()
  setLevel(43)
  for (const run of updateGenerated(ctx)) {
    assert.equal(run.state, 'Failed')
    assert.match(run.error, /water\.lake: the lake "lake".*runs out over the edge.*up to a level of 41\.99 m/)
  }
  cdcc.undo(ctx)
  update()
  assert.equal(clickOn(50, -30).z, LEVEL)
})

test('render: water covers what lies lower than its surface and nothing else, and the road stays above it', {skip: gpu}, () => {
  const {ctx} = lake()
  const count = (seen: ReturnType<typeof fromAbove>) => {
    let pixels = 0
    eachPixel((x, y) => (pixels += +(seen.at(x, y).block === 'Water')))
    return pixels
  }
  let before = 0
  {
    using seen = fromAbove('Trees')
    using dry = fromAbove('Trees', 'Water')
    let deepest = 0
    const roadRows = new Set<number>()
    eachPixel((x, y) => {
      const {block, material} = seen.at(x, y)
      const depth = seen.height(x, y) - dry.height(x, y)
      if (block === 'Water') {
        assert.ok(depth > 0, `water below the ground at ${x} ${y}`)
        deepest = Math.max(deepest, depth)
        /* The river comes from the west. East of x = 40 m there is only the lake. */
        if (x >= SIDE / 2 + 40) near(seen.height(x, y), LEVEL, `the lake at ${x} ${y}`, 1e-3)
      } else {
        near(depth, 0, `the ground at ${x} ${y}`, 1e-3)
      }
      if (material !== 'asphalt') return
      roadRows.add(y)
      for (let i = Math.max(0, x - 12); i < Math.min(SIDE, x + 13); i++) {
        if (seen.at(i, y).block !== 'Water') continue
        assert.ok(seen.height(x, y) - seen.height(i, y) > 0.5, `the road at ${x} ${y} is too low`)
      }
    })
    near(deepest, 2.8, 'the deepest place', 0.05)
    assert.equal(roadRows.size, SIDE, 'the road goes on from south to north')
    before = count(seen)
    /* 6,575 m² of the lake, and the river, 10 m wide */
    near(before, 8490, 'the area of the water', 100)
  }
  setLevel(40)
  update()
  {
    using higher = fromAbove('Trees')
    assert.ok(count(higher) > before + 500)
  }
  cdcc.undo(ctx)
  update()
})

test('render: every tree stands on grass, away from the water and the road', {skip: gpu}, () => {
  using all = fromAbove()
  using bare = fromAbove('Trees')
  /* The highest pixel of each tree is above its trunk. */
  const tops = new Map<string, [number, number, number]>()
  eachPixel((x, y) => {
    const {block, placement} = all.at(x, y)
    if (block !== 'Trees') return
    const z = all.height(x, y)
    if (z > (tops.get(placement)?.[2] ?? 0)) tops.set(placement, [x, y, z])
  })
  assert.equal(tops.size, 294)
  for (const [x, y] of tops.values()) {
    /* The graph keeps them 4 m away. A pixel's middle can be 0.7 m from the trunk, and as much from the shore. */
    for (let b = Math.max(0, y - 2); b <= Math.min(SIDE - 1, y + 2); b++) {
      for (let a = Math.max(0, x - 2); a <= Math.min(SIDE - 1, x + 2); a++) {
        if (Math.hypot(a - x, b - y) <= 2) assert.equal(bare.at(a, b).material, 'grass', `beside the tree at ${x} ${y}`)
      }
    }
  }
})

test('render: from the side no inside of the ground or the water is seen', {skip: gpu}, () => {
  for (const [x, y] of [[260, -300], [-280, 260]]) {
    using s = settings(300, 300) as RenderSettings & {farClip: number}
    s.cameraFrom = 'settings'
    s.lookFrom(x, y, 200, 0, 0, 40)
    s.farClip = 2000
    s.backFaces = 'marked'
    using r = rendered(renderer()(hostOf(lake().ctx), s))
    assert.equal(r.backFacePixels, 0)
  }
})
