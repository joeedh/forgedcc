/**
 * Pictures and times of the fenced site: the graph `small_site` of UberTopo's plan 9, made in a document from its text
 * (../site_maker.ts). It isn't a test. To run it by hand, with FORGEDCC_ADAPTER=hardware:
 *
 *   node tests/node/run.mjs --addon build/native-clang/source/forgedcc/RelWithDebInfo/forgedcc.node --suites pictures/site.ts
 *
 * - It writes to the folder FORGEDCC_RENDER_OUT.
 * - FORGEDCC_SHOTS names what is wanted, such as `site,gate`: site (all of it, at an angle), gate, wide_gate (the same place
 *   with a drive of 9 m), office (the L-shaped building with a pitched roof),
 *   office_behind, office_above, masts (a picture for each of the four, in the order of the map) and times. The default is everything.
 */
import {mkdirSync, writeFileSync} from 'node:fs'
import {join} from 'node:path'

import * as cdcc from 'coredcc-script'
import type {Context, Writable} from 'coredcc-script'
import {updateGenerated} from 'forgedcc-script'

import {png} from '../png.ts'
import {hillsAt, makeSite, paintSite, VALUES, type Site} from '../site_maker.ts'
import {open, type RenderResult} from '../support.ts'
import {camera, measure, rendered, say, sunAndSky, type Look, type Vec} from './scene.ts'

const out = process.env.FORGEDCC_RENDER_OUT ?? process.env.FORGEDCC_OUT ?? '.'
const wanted = process.env.FORGEDCC_SHOTS?.split(',')
const wants = (shot: string) => !wanted || wanted.includes(shot)

function build(ctx: Context): Site {
  const made = makeSite(ctx)
  paintSite(ctx)
  sunAndSky(ctx)
  return made
}
const whole: Look = {from: [38, -96, 186], to: [9, 10, 104], fovY: 0.62}

/** 64 samples with soft shadows, ambient occlusion and bounced light. */
function draw(ctx: Context, look: Look, width: number, height: number, path = ''): RenderResult {
  using s = camera(look, width, height)
  s.accumulate = 64
  s.environmentShadows = true
  s.sunShadowSplit = 'always'
  s.ao.on = true
  /* The usual radius is 5% of the scene's diagonal, here about 14 m. That suits hills, and not houses. */
  s.ao.radius = 1.5
  s.bouncedLight.on = true
  s.displayPath = path
  return rendered(ctx, s)
}
function picture(ctx: Context, name: string, look: Look, width = 1800, height = 1200) {
  if (!wants(name)) return
  using r = draw(ctx, look, width, height, join(out, `${name}.png`))
  say(`${name}: ${r.totalMs.toFixed(0)} ms for 64 samples, bounced light ${r.gatherMs.toFixed(0)} of them, on ${r.adapter}`)
}

/** The cameras on their masts, all seen from the south and from a little above, so that right is east in each picture. */
function mastPictures({ctx, graph}: Site) {
  if (!wants('masts')) return
  const masts = cdcc.get(ctx, graph.at(VALUES.masts)) as unknown as {key: string; x: number; y: number}[]
  const [width, height, gap] = [900, 600, 8]
  const size = [2 * width + gap, 2 * height + gap]
  const rgb = new Uint8Array(size[0] * size[1] * 3).fill(255)
  for (const [i, key] of ['north_west', 'north_east', 'south_west', 'south_east'].entries()) {
    const {x, y} = masts.find((m) => m.key === key) as (typeof masts)[number]
    const top = hillsAt(x, y) + 8.2
    using r = draw(ctx, {from: [x, y - 2.6, top + 1.7], to: [x, y, top], fovY: 0.62}, width, height)
    const [left, up] = [(i % 2) * (width + gap), (i >> 1) * (height + gap)]
    for (let py = 0; py < height; py++) {
      for (let px = 0; px < width; px++) {
        const color = r.colorAt(px, py)
        rgb.set([color & 255, (color >>> 8) & 255, (color >>> 16) & 255], 3 * ((up + py) * size[0] + left + px))
      }
    }
  }
  writeFileSync(join(out, 'masts.png'), png(size[0], size[1], rgb))
}

function times() {
  const sessions: Disposable[] = []
  let site: Site | undefined
  const fresh = () => {
    sessions.pop()?.[Symbol.dispose]()
    const session = open()
    sessions.push(session)
    site = build(session.ctx)
    return session.ctx
  }
  /* The very first picture, with everything before it. */
  const start = performance.now()
  const first = fresh()
  const built = performance.now()
  updateGenerated(first)
  const updated = performance.now()
  using s = camera(whole, 1800, 1200)
  using r = rendered(first, s)
  const ms = (from: number, to: number) => (to - from).toFixed(0)
  say(`the first picture of the process: ${ms(start, built)} ms to make the document, ${ms(built, updated)} to update it, ${r.totalMs.toFixed(0)} to draw it (start ${r.startMs.toFixed(0)}, extract ${r.extractMs.toFixed(0)}, render ${r.renderMs.toFixed(0)}, compiling ${r.compileMs.toFixed(0)} of them)`)

  const six = () => 'six blocks:'
  measure('a new document', whole, fresh, six)
  const {ctx, graph} = site as unknown as Site
  const set = (value: keyof typeof VALUES, member: string, to: Writable) => {
    cdcc.set(ctx, graph.at(VALUES[value]) + member, to)
    return ctx
  }
  measure('the gate opened by one degree', whole, (run) => set('gate', '', 61 + run), six)
  measure('a camera turned', whole, (run) => set('pans', '[2].number', 10 + run), six)
  measure('the store moved by 0.5 m', whole, (run) => set('places', '[1].x', 30.5 + 0.5 * run), six)
  measure('the store moved back by undo', whole, () => (cdcc.undo(ctx), ctx), six)
  measure('nothing changed', whole, () => ctx, six)
  sessions.pop()?.[Symbol.dispose]()
}

mkdirSync(out, {recursive: true})
if (wants('times')) times()
if (['site', 'gate', 'wide_gate', 'office', 'office_behind', 'office_above', 'masts'].some(wants)) {
  using session = open()
  const site = build(session.ctx)
  updateGenerated(session.ctx)
  const at = (x: number, y: number, above: number): Vec => [x, y, hillsAt(x, y) + above]
  picture(session.ctx, 'site', whole)
  const gate: Look = {from: at(13.8, -21.5, 2.3), to: at(12.3, -8, 1.3), fovY: 0.75, ev100: 13.2}
  picture(session.ctx, 'gate', gate)
  picture(session.ctx, 'office', {from: [-1, 5, 122], to: [-10, 25, 113.5], fovY: 0.75})
  picture(session.ctx, 'office_behind', {from: [11, 45, 127], to: [-10, 25, 113], fovY: 0.62})
  picture(session.ctx, 'office_above', {from: [-10, 25, 400], to: [-10, 25.01, 100], height: 24})
  mastPictures(site)
  /* The last one, as it changes the site. */
  for (const [value, metres] of [['driveWidth', 9], ['treesFromDrive', 5], ['shrubsFromDrive', 5]] as const) {
    cdcc.set(session.ctx, site.graph.at(VALUES[value]), metres)
  }
  picture(session.ctx, 'wide_gate', gate)
}
