/**
 * Pictures of the graph `lake_and_river` of UberTopo's plan 11, made in a document from its text (../lake_maker.ts). It isn't
 * a test. To run it by hand, with FORGEDCC_ADAPTER=hardware:
 *
 *   node tests/node/run.mjs --addon build/native-clang/source/forgedcc/RelWithDebInfo/forgedcc.node --suites pictures/lake.ts
 *
 * - It writes to the folder FORGEDCC_RENDER_OUT.
 * - FORGEDCC_SHOTS names what is wanted, such as `valley,dam`. The default is everything.
 */
import {mkdirSync} from 'node:fs'
import {join} from 'node:path'

import type {Context} from 'coredcc-script'
import {updateGenerated} from 'forgedcc-script'

import {makeLake, paintLake} from '../lake_maker.ts'
import {open} from '../support.ts'
import {camera, rendered, say, sunAndSky, type Look} from './scene.ts'

const out = process.env.FORGEDCC_RENDER_OUT ?? process.env.FORGEDCC_OUT ?? '.'
const wanted = process.env.FORGEDCC_SHOTS?.split(',')

const SHOTS: Record<string, Look> = {
  valley: {from: [190, -260, 150], to: [0, -10, 40], fovY: 0.75},
  above: {from: [0, 0, 400], to: [0, 0.01, 40], height: 400},
  mouth: {from: [62, -78, 55], to: [5, -15, 39], fovY: 0.75},
  dam: {from: [-55, -20, 53], to: [-100, 18, 42], fovY: 0.75},
  shore: {from: [100, -85, 44.5], to: [85, -30, 39.5], fovY: 0.8},
  river: {from: [-196, 20, 66], to: [-125, 24, 42], fovY: 0.8},
}

/** 64 samples with soft shadows, ambient occlusion and bounced light. */
function picture(ctx: Context, name: string, look: Look) {
  if (wanted && !wanted.includes(name)) return
  using s = camera(look, 1800, name === 'above' ? 1800 : 1200)
  s.accumulate = 64
  s.environmentShadows = true
  s.sunShadowSplit = 'always'
  s.ao.on = true
  s.ao.radius = 1.5
  s.bouncedLight.on = true
  s.displayPath = join(out, `${name}.png`)
  using r = rendered(ctx, s)
  say(`${name}: ${r.totalMs.toFixed(0)} ms for 64 samples, bounced light ${r.gatherMs.toFixed(0)} of them, on ${r.adapter}`)
}

mkdirSync(out, {recursive: true})
{
  using session = open()
  makeLake(session.ctx)
  paintLake(session.ctx)
  sunAndSky(session.ctx)
  const start = performance.now()
  for (const r of updateGenerated(session.ctx)) say(`${r.name}: ${r.state} ${r.error}`)
  say(`updated in ${(performance.now() - start).toFixed(0)} ms`)
  for (const [name, look] of Object.entries(SHOTS)) picture(session.ctx, name, look)
}
