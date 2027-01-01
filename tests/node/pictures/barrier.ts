/**
 * Pictures of a crash barrier along a road in a bend (../barrier_maker.ts). It isn't a test. To run it by hand, with
 * FORGEDCC_ADAPTER=hardware:
 *
 *   node tests/node/run.mjs --addon build/native-clang/source/forgedcc/RelWithDebInfo/forgedcc.node --suites pictures/barrier.ts
 *
 * It writes to the folder FORGEDCC_RENDER_OUT.
 */
import {join} from 'node:path'

import * as cdcc from 'coredcc-script'
import {pickKey, updateGenerated} from 'forgedcc-script'

import {LINE, makeBarrier, paintBarrier, RADIUS} from '../barrier_maker.ts'
import {viewFromAbove} from '../stand_plants.ts'
import {open} from '../support.ts'
import {camera, rendered, say, sunAndSky, type Look, type Vec} from './scene.ts'

const out = process.env.FORGEDCC_RENDER_OUT ?? process.env.FORGEDCC_OUT ?? '.'
const {ctx} = open()
paintBarrier(ctx, makeBarrier(ctx))
sunAndSky(ctx)
for (const {name, state, error} of updateGenerated(ctx)) if (state !== 'Ready') throw new Error(`${name}: ${error}`)

/** A place on the road or beside it: metres after the start of the bend, metres to the right of the line, and above the road. */
function at(along: number, aside: number, above: number): Vec {
  const start = LINE[1][0] - RADIUS * Math.tan(Math.PI / 6)
  const angle = Math.max(along, 0) / RADIUS
  const [x, y] = [start + Math.min(along, 0) + (RADIUS + aside) * Math.sin(angle), LINE[0][1] + RADIUS - (RADIUS + aside) * Math.cos(angle)]
  const hit = pickKey(ctx, viewFromAbove(x, y, 1, 33), 16.5, 16.5)
  if (!hit) throw new Error(`no ground at ${x} ${y}`)
  return [x, y, hit.pick.point[2] + above]
}
function picture(name: string, look: Look) {
  using s = camera(look, 1800, 1100)
  s.accumulate = 64
  s.environmentShadows = true
  s.sunShadowSplit = 'always'
  s.ao.on = true
  s.ao.radius = 0.6
  s.displayPath = join(out, `${name}.png`)
  using r = rendered(ctx, s)
  say(`${name}: ${r.totalMs.toFixed(0)} ms on ${r.adapter}`)
}
say(`${cdcc.get(ctx, 'generated["Beam"].faces.length')} faces of the beam`)
/* This camera shows a driver's view into the bend, from 1.2 m above the right lane */
picture('road-barrier-driver', {from: at(-6, 1.7, 1.2), to: at(24, 1.5, 0.7), fovY: 0.75})
picture('road-barrier-above', {from: at(28, 34, 50), to: at(28, -6, 0), fovY: 0.95})
picture('road-barrier-posts', {from: at(20, 7.5, 1.5), to: at(27, 4.6, 0.4), fovY: 0.7})
