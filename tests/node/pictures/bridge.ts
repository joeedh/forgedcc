/**
 * Pictures of UberTopo's graph `bridge_and_culvert`, made in a document from its text (../bridge_maker.ts). It isn't a test.
 * To run it by hand, with FORGEDCC_ADAPTER=hardware:
 *
 *   node tests/node/run.mjs --addon build/native-clang/source/forgedcc/RelWithDebInfo/forgedcc.node --suites pictures/bridge.ts
 *
 * - It writes to the folder FORGEDCC_RENDER_OUT.
 * - FORGEDCC_SHOTS names what is wanted, such as `whole,culvert`: whole, bridge, culvert (the head wall on the south side),
 *   along (a cut along the brook, through the tunnel), across (a cut along the road) and times. The default is everything.
 */
import {mkdirSync} from 'node:fs'
import {join} from 'node:path'

import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'
import {updateGenerated} from 'forgedcc-script'

import {makeBridges, paintBridges, VALUES} from '../bridge_maker.ts'
import {ok, open} from '../support.ts'
import {camera, measure, rendered, say, sunAndSky, type Look} from './scene.ts'

const out = process.env.FORGEDCC_RENDER_OUT ?? process.env.FORGEDCC_OUT ?? '.'
const wanted = process.env.FORGEDCC_SHOTS?.split(',')
const wants = (shot: string) => !wanted || wanted.includes(shot)

interface Shot extends Look {
  cut?: [side: string, at: number]
}
const SHOTS: Record<string, Shot> = {
  whole: {from: [30, -125, 130], to: [-2, -3, 57], fovY: 0.62},
  bridge: {from: [-27, -24, 66], to: [-48, 2, 58.5], fovY: 0.75},
  culvert: {from: [47, -16, 62.5], to: [40, 1, 58.5], fovY: 0.7},
  along: {from: [70, -12, 66], to: [41, 4, 58], fovY: 0.55, cut: ['right', 40.9]},
  across: {from: [44, -24, 64], to: [41, 4, 58], fovY: 0.55, cut: ['front', 4]},
}

/** 64 samples with soft shadows, ambient occlusion and bounced light. */
function picture(ctx: Context, name: string, shot: Shot) {
  if (!wants(name)) return
  using s = camera(shot, 1800, 1200)
  s.accumulate = 64
  s.environmentShadows = true
  s.sunShadowSplit = 'always'
  s.ao.on = true
  s.ao.radius = 1
  s.bouncedLight.on = true
  s.displayPath = join(out, `${name}.png`)
  if (shot.cut) {
    ok(s.cutAt(...shot.cut))
    s.cut.colorFrom = 'object'
  }
  using r = rendered(ctx, s)
  say(`${name}: ${r.totalMs.toFixed(0)} ms for 64 samples, bounced light ${r.gatherMs.toFixed(0)} of them, on ${r.adapter}`)
  for (const line of [...Array.from(r.cutAreas()), ...Array.from(r.overlaps())]) say(`  ${line}`)
}

mkdirSync(out, {recursive: true})
{
  using session = open()
  const {ctx, graph} = makeBridges(session.ctx)
  paintBridges(ctx)
  sunAndSky(ctx)
  const start = performance.now()
  for (const r of updateGenerated(ctx)) say(`${r.name}: ${r.state} ${r.error}`)
  say(`updated in ${(performance.now() - start).toFixed(0)} ms`)
  for (const [name, shot] of Object.entries(SHOTS)) picture(ctx, name, shot)
  if (wants('times')) {
    const shift = (place: string, axis: string) => (run: number) => {
      const path = `${graph.at(place)}[1].${axis}`
      /* Always to a new place: the results of the last ones are kept. */
      cdcc.set(ctx, path, (cdcc.get(ctx, path) as number) + 0.25 * (run % 2 ? -1 : 1) * (run + 1))
      return ctx
    }
    measure('the brook moves', SHOTS.whole, shift(VALUES.brook, 'x'))
    measure('the road moves', SHOTS.whole, shift(VALUES.road, 'y'))
  }
}
