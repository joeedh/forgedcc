/**
 * Pictures of shapes that a graph twists and bends (../bent_maker.ts), and of parts that follow them (../placed_maker.ts). It isn't a test. To run it by hand, with
 * FORGEDCC_ADAPTER=hardware:
 *
 *   node tests/node/run.mjs --addon build/native-clang/source/forgedcc/RelWithDebInfo/forgedcc.node --suites pictures/bent_shapes.ts
 *
 * It writes to the folder FORGEDCC_RENDER_OUT. FORGEDCC_PICTURES chooses some by their names, with commas between them.
 */
import {writeFileSync} from 'node:fs'
import {join} from 'node:path'

import * as cdcc from 'coredcc-script'
import type {Context, Ref} from 'coredcc-script'
import {box, shadeFlat, shadeSmooth, updateGenerated} from 'forgedcc-script'

import {block, finish, makeBar, makeObject, makeTerrace, makeTower, paintBent, painted, place, rectangle, turn} from '../bent_maker.ts'
import type {Output} from '../graph_maker.ts'
import {makeGarden, makePlacedTerrace, makePlacedTower, paintLamps} from '../placed_maker.ts'
import {png} from '../png.ts'
import {paint} from '../stand_maker.ts'
import {open, type RenderResult} from '../support.ts'
import {camera, rendered, say, sunAndSky, type Look} from './scene.ts'

const out = process.env.FORGEDCC_RENDER_OUT ?? process.env.FORGEDCC_OUT ?? '.'
const only = process.env.FORGEDCC_PICTURES?.split(',')

/** A document with a sun, a sky and a floor. */
function scene(floor: 'grass' | 'stone', size: number): Context {
  const {ctx} = open()
  paintBent(ctx)
  paint(ctx, 'grass', [0.13, 0.17, 0.055], 1)
  paint(ctx, 'stone', [0.5, 0.48, 0.44], 0.95)
  const object = box(ctx, [size, size, 0.2], {name: 'Floor', origin: [-size / 2, -size / 2, -0.21]}).object as Ref
  cdcc.run(ctx, 'render.material.assign', {target: object, material: cdcc.get(ctx, `materials["${floor}"]`) as Ref})
  /* The shadow maps then fit the shapes alone. */
  cdcc.run(ctx, 'render.object.setCastShadows', {object, castShadows: false})
  sunAndSky(ctx)
  return ctx
}

function draw(ctx: Context, look: Look, width: number, height: number, {ao = 1, inspect = false} = {}): RenderResult {
  using s = camera(look, width, height)
  if (inspect) s.usePreset('inspect')[Symbol.dispose]()
  else {
    s.accumulate = 64
    s.environmentShadows = true
    s.ao.on = true
    s.ao.radius = ao
  }
  s.faces = true
  return rendered(ctx, s)
}
/** Writes pictures of one height side by side. */
function save(name: string, pictures: RenderResult[]) {
  const [gap, height] = [8, pictures[0].height]
  const width = pictures.reduce((sum, r) => sum + r.width + gap, -gap)
  const rgb = new Uint8Array(width * height * 3).fill(255)
  let left = 0
  for (const r of pictures) {
    for (let y = 0; y < height; y++) {
      for (let x = 0; x < r.width; x++) {
        const color = r.colorAt(x, y)
        rgb.set([color & 255, (color >>> 8) & 255, (color >>> 16) & 255], 3 * (y * width + left + x))
      }
    }
    left += r.width + gap
  }
  writeFileSync(join(out, `${name}.png`), png(width, height, rgb))
  say(`${name}: ${pictures.map((r) => `${r.totalMs.toFixed(0)} ms`).join(', ')} on ${pictures[0].adapter}`)
  pictures.forEach((r) => r[Symbol.dispose]())
}
/** Runs the graphs, and stops at an error. */
function run(ctx: Context) {
  for (const r of updateGenerated(ctx)) {
    if (r.state !== 'Ready') throw new Error(`${r.name}: ${r.error}`)
    say(`  ${r.name}: graph ${r.runMs.toFixed(0)} ms, mesh ${r.meshMs.toFixed(0)} ms, ${cdcc.get(ctx, `generated["${r.name}"].faces.length`)} faces`)
  }
}

const all: Record<string, () => void> = {
  tower() {
    const ctx = scene('grass', 400)
    makeTower(ctx)
    run(ctx)
    save('twisted-tower', [draw(ctx, {from: [-26, -34, 14], to: [0, 0, 12], fovY: 0.75}, 1200, 1500)])
    save('twisted-tower-facade', [draw(ctx, {from: [-8, -17, 14], to: [0.5, 0, 13], fovY: 0.55}, 1600, 1200)])
    save('twisted-tower-inspect', [draw(ctx, {from: [-8, -17, 14], to: [0.5, 0, 13], fovY: 0.55}, 1600, 1200, {inspect: true})])
    save('twisted-tower-roof', [draw(ctx, {from: [-14, -16, 36], to: [0, 0, 22], fovY: 0.6}, 1600, 1200)])
  },
  terrace() {
    const ctx = scene('grass', 400)
    makeTerrace(ctx, {roof: true})
    run(ctx)
    save('curved-terrace', [draw(ctx, {from: [-2, -30, 13], to: [16.5, 9, 3.5], fovY: 0.6}, 1800, 1100)])
    save('curved-terrace-street', [draw(ctx, {from: [4, -14, 1.7], to: [11, 0, 5], fovY: 0.8}, 1600, 1200)])
    save('curved-terrace-windows', [draw(ctx, {from: [13, -7, 4], to: [16, 0, 4.2], fovY: 0.75}, 1600, 1200)])
    save('curved-terrace-garden', [draw(ctx, {from: [16, 36, 14], to: [16, 8, 3], fovY: 0.75}, 1800, 1100)])
    save('curved-terrace-inspect', [draw(ctx, {from: [6, -12, 1.7], to: [17, 0, 3.5], fovY: 0.75}, 1600, 1200, {inspect: true})])
  },
  balconies() {
    const ctx = scene('grass', 400)
    paintLamps(ctx)
    makePlacedTower(ctx, -60)
    run(ctx)
    save('tower-with-balconies', [draw(ctx, {from: [-26, -34, 14], to: [0, 0, 12], fovY: 0.75}, 1200, 1500)])
    save('tower-with-balconies-near', [draw(ctx, {from: [-15, -13, 13], to: [-2, -2, 13.5], fovY: 0.65}, 1600, 1200)])
  },
  street() {
    const ctx = scene('grass', 400)
    paintLamps(ctx)
    makePlacedTerrace(ctx, {roof: true})
    run(ctx)
    save('terrace-with-lamps', [draw(ctx, {from: [-4, -26, 11], to: [16, 7, 3], fovY: 0.65}, 1800, 1100)])
    save('terrace-with-lamps-near', [draw(ctx, {from: [2, -9, 2], to: [10, 0, 3], fovY: 0.75}, 1600, 1200)])
  },
  garden() {
    const ctx = scene('grass', 400)
    paintLamps(ctx)
    makeGarden(ctx)
    run(ctx)
    save('garden-wall-with-posts', [draw(ctx, {from: [-3, -7, 4.5], to: [12, -4, 0.2], fovY: 0.75}, 1800, 1100)])
  },
  leaning() {
    const ctx = scene('grass', 400)
    makeTower(ctx, {angle: 0, lean: 25, at: [-14, 0, 0]})
    makeTower(ctx, {name: 'Twisted', angle: 60, lean: 20, at: [14, 0, 0]})
    run(ctx)
    save('leaning-towers', [draw(ctx, {from: [0, -56, 14], to: [2, 0, 11], fovY: 0.7}, 1800, 1100)])
  },
  bars() {
    const ctx = scene('stone', 6)
    makeBar(ctx, 'Bar', rectangle(0.05, 0.05), 1, {op: 'twist', angle: 360, extent: 0.7, bands: 72, axis: {at: [0, 0, 0.15]}}, [-0.75, 0, 0])
    makeBar(ctx, 'Flat bar', rectangle(0.08, 0.02), 1, {op: 'twist', angle: 180, extent: 0.7, bands: 36, axis: {at: [0, 0, 0.15]}}, [-0.45, 0, 0])
    /* Beside its axis it goes round. */
    makeBar(ctx, 'Corkscrew', rectangle(0.03, 0.03, 0.07), 1, {op: 'twist', angle: 1080}, [-0.1, 0, 0])
    /* Bent upwards from a slanted line, it is a coil: each turn is beside the one before. */
    makeBar(ctx, 'Coil', rectangle(0.025, 0.025), 2.5, {op: 'bend', angle: 1440, axis: {x: [1, 0, 0], z: [0, 0.12, 1]}}, [0.3, 0, 0.25])
    makeObject(ctx, 'Lamp', (g) => {
      const pole = turn(g, block(g, rectangle(0.03, 0.03), 1, 1.15), {op: 'bend', angle: 160, extent: 0.4, bands: 32, axis: {at: [0, 0, 0.75]}})
      const head = finish(g, painted(g, block(g, rectangle(0.12, 0.09), 1, 0.06), 'frame', {}), 'solid')
      const foot = g.add('frame.make', 'frame', {at: [0.7, 0, 0]})
      const iron = finish(g, painted(g, pole.shape, 'iron', {}), 'solid')
      /* The head goes on from the pole at the frame `end`, which the pole's own frame moves. Its bottom, round the pole, is seen from above. */
      const over = place(g, head, g.add('frame.make', 'frame', {at: [0, 0, 0]}))
      const heads = g.add('place.move', 'items', {items: g.add('place.move', 'items', {items: over, by: pole.end}), by: foot})
      return {items: [place(g, iron, foot), heads], at: pole.at}
    })
    run(ctx)
    save('twisted-bars', [draw(ctx, {from: [-0.3, -2.6, 1.15], to: [0.02, 0, 0.5], fovY: 0.55}, 1800, 1100, {ao: 0.1})])
    save('twisted-bars-near', [draw(ctx, {from: [-0.75, -0.75, 0.75], to: [-0.45, 0, 0.5], fovY: 0.55}, 1600, 1200, {ao: 0.05})])
    save('coil-and-lamp', [draw(ctx, {from: [0.2, -1.1, 1.05], to: [0.5, 0, 0.6], fovY: 0.75}, 1600, 1200, {ao: 0.05})])
  },
  railing() {
    const ctx = scene('stone', 12)
    makeObject(ctx, 'Railing', (g) => {
      const baluster = turn(g, block(g, rectangle(0.025, 0.025), 1, 0.9), {op: 'twist', angle: 360, extent: 0.5, bands: 36, axis: {at: [0, 0, 0.2]}})
      const cork = turn(g, block(g, rectangle(0.018, 0.018, 0.03), 1, 0.9), {op: 'twist', angle: 900})
      const post = (shape: Output) => finish(g, painted(g, shape, 'iron', {}), 'solid')
      const items: Output[] = []
      const [bar, screw, rail] = [post(baluster.shape), post(cork.shape), finish(g, painted(g, block(g, rectangle(2.6, 0.06), 1, 0.05), 'wood', {}), 'solid')]
      for (let i = 0; i < 17; i++) items.push(place(g, i % 2 ? screw : bar, g.add('frame.make', 'frame', {at: [i * 0.15 - 1.2, 0, 0.05]})))
      items.push(...[0, 0.95].map((z) => place(g, rail, g.add('frame.make', 'frame', {at: [0, 0, z]}))))
      return {items, at: baluster.at}
    })
    run(ctx)
    save('railing', [draw(ctx, {from: [-1.1, -2.4, 1.35], to: [-0.05, 0, 0.45], fovY: 0.6}, 1800, 1100, {ao: 0.1})])
  },
  smooth() {
    const ctx = scene('stone', 6)
    const bar = makeBar(ctx, 'Bar', rectangle(0.3, 0.3), 1.5, {op: 'twist', angle: 180, bands: 18})
    run(ctx)
    const angles = (process.env.FORGEDCC_ANGLES ?? '0,25,45').split(',').map(Number)
    const each = (object: Ref, look: Look, width: number, height: number, inspect = false) =>
      angles.map((angle) => {
        if (angle) shadeSmooth(ctx, object, angle)
        else shadeFlat(ctx, object)
        return draw(ctx, look, width, height, {ao: 0.1, inspect})
      })
    const near: Look = {from: [-1.1, -1.9, 1.3], to: [0, 0, 0.72], fovY: 0.65}
    save('smooth-bar', each(bar.object, near, 700, 1100))
    save('smooth-bar-inspect', each(bar.object, near, 700, 1100, true))
  },
  smoothTower() {
    const ctx = scene('grass', 400)
    const {object} = makeTower(ctx)
    run(ctx)
    const look: Look = {from: [-10, -24, 15], to: [0.5, 0, 14], fovY: 0.65}
    save('smooth-tower', [0, 45].map((angle) => {
      if (angle) shadeSmooth(ctx, object, angle)
      return draw(ctx, look, 1000, 1100)
    }))
  },
  smoothTerrace() {
    const ctx = scene('grass', 400)
    const {object} = makeTerrace(ctx, {roof: true, angle: 90})
    run(ctx)
    const look: Look = {from: [-4, -20, 8], to: [10, 0, 4.2], fovY: 0.7}
    for (const inspect of [false, true]) {
      save(`smooth-terrace${inspect ? '-inspect' : ''}`, (process.env.FORGEDCC_ANGLES ?? '0,25,45').split(',').map(Number).map((angle) => {
        if (angle) shadeSmooth(ctx, object, angle)
        else shadeFlat(ctx, object)
        return draw(ctx, look, 1000, 900, {inspect})
      }))
    }
  },
}
for (const [name, picture] of Object.entries(all)) if (!only || only.includes(name)) picture()
