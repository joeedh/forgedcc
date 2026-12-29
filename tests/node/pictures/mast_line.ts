/**
 * Pictures of wires between copied masts: UberTopo's graph `mast_line_merged` (../mast_line_maker.ts) on ground that goes
 * through the feet of the masts. It isn't a test. To run it by hand, with FORGEDCC_ADAPTER=hardware:
 *
 *   node tests/node/run.mjs --addon build/native-clang/source/forgedcc/RelWithDebInfo/forgedcc.node --suites pictures/mast_line.ts
 *
 * It writes to the folder FORGEDCC_RENDER_OUT: `line.png`, all of it, and `turned.png`, a tower before and after its arms turned.
 */
import {writeFileSync} from 'node:fs'
import {join} from 'node:path'

import * as cdcc from 'coredcc-script'
import type {Context, Ref} from 'coredcc-script'
import {makeComplex, shadeSmooth, updateGenerated} from 'forgedcc-script'

import {LINE, makeMastLine, VALUES} from '../mast_line_maker.ts'
import {png} from '../png.ts'
import {paint} from '../stand_maker.ts'
import {open, type RenderResult} from '../support.ts'
import {camera, rendered, say, sunAndSky, type Look} from './scene.ts'

const out = process.env.FORGEDCC_RENDER_OUT ?? process.env.FORGEDCC_OUT ?? '.'

/** The height of each mast's foot. */
const FEET = [0, 0.5, 1, 3, 0.5, -2, -1, 0]
/** Ground through the feet: their mean, in which near ones count more. */
function groundAt(x: number, y: number): number {
  let [sum, all] = [0, 0]
  LINE.forEach((mast, i) => {
    const weight = 1 / ((x - mast.x) ** 2 + (y - mast.y) ** 2 + 0.01)
    sum += weight * FEET[i]
    all += weight
  })
  return sum / all + 0.03
}
function makeGround(ctx: Context) {
  const [columns, rows, step] = [180, 150, 2.5]
  const positions: number[] = []
  const loops: number[] = []
  for (let r = 0; r <= rows; r++) {
    for (let c = 0; c <= columns; c++) {
      const [x, y] = [c * step - 130, r * step - 130]
      positions.push(x, y, groundAt(x, y))
      const at = r * (columns + 1) + c
      if (r < rows && c < columns) loops.push(at, at + 1, at + columns + 2, at, at + columns + 2, at + columns + 1)
    }
  }
  const object = makeComplex(ctx, {positions, loops, loopSizes: Array(loops.length / 3).fill(3)}, {name: 'Field'}).object as Ref
  shadeSmooth(ctx, object)
  return object
}

function draw(ctx: Context, look: Look, width: number, height: number, path = ''): RenderResult {
  using s = camera(look, width, height)
  s.accumulate = 64
  s.environmentShadows = true
  s.sunShadowSplit = 'always'
  s.ao.on = true
  s.ao.radius = 1
  s.displayPath = path
  return rendered(ctx, s)
}

const {ctx, graph, objects} = makeMastLine(open().ctx, 0.02)
const ground = makeGround(ctx)
paint(ctx, 'grass', [0.13, 0.17, 0.055], 1)
paint(ctx, 'steel', [0.42, 0.44, 0.46], 0.5)
paint(ctx, 'tower steel', [0.5, 0.2, 0.05], 0.6)
for (const [object, name] of [[ground, 'grass'], [objects.Masts, 'steel'], [objects.Towers, 'tower steel']] as const) {
  cdcc.run(ctx, 'render.material.assign', {target: object, material: cdcc.get(ctx, `materials["${name}"]`) as Ref})
}
sunAndSky(ctx)
updateGenerated(ctx)
{
  using r = draw(ctx, {from: [46, -30, 13], to: [111, 24, 5.5], fovY: 0.5}, 1800, 1100, join(out, 'line.png'))
  say(`line: ${r.totalMs.toFixed(0)} ms on ${r.adapter}`)
}

/* The tower at c from the south-west, side by side. */
const [width, height, gap] = [900, 900, 8]
const rgb = new Uint8Array((2 * width + gap) * height * 3).fill(255)
for (const [i, angle] of [90, 50].entries()) {
  cdcc.set(ctx, `${graph.at(VALUES.pans)}[3].number`, angle)
  updateGenerated(ctx)
  using r = draw(ctx, {from: [96, 9.5, 17], to: [105, 20, 12], fovY: 0.5}, width, height)
  for (let y = 0; y < height; y++) {
    for (let x = 0; x < width; x++) {
      const color = r.colorAt(x, y)
      rgb.set([color & 255, (color >>> 8) & 255, (color >>> 16) & 255], 3 * (y * (2 * width + gap) + i * (width + gap) + x))
    }
  }
}
writeFileSync(join(out, 'turned.png'), png(2 * width + gap, height, rgb))
