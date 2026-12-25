/**
 * Subsurface scattering by script (stage 3 of docs/plans/2026-12-21-subsurface-scattering.md): a block of wax under a
 * sun, half of its top in the shadow of a slab. With `scatter.on` the light reaches into the shadow and the passes
 * `scatter_light` and `scatter_blur` run; without a material that scatters they don't, and `scatterObjects` is 0. The
 * preset "studio" turns scattering on, with the base color after the blur by default. A Subsurface Scale too small to
 * show at this distance gives a warning. FORGEDCC_RENDER_OUT keeps the pictures before and after.
 */
import assert from 'node:assert/strict'
import {copyFileSync, mkdtempSync, rmSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'

import {gpu, hostOf, ok, open, renderer, rendered, settings, type RenderResult} from './support.ts'
import * as fd from 'coredcc-gen/forgedcc/functions'

/* The mean brightness of a row of pixels from @p x0 to @p x1, 0 to 255 a channel, summed. */
const brightness = (r: RenderResult, y: number, x0: number, x1: number) => {
  let sum = 0
  for (let x = x0; x < x1; x++) {
    const c = r.colorAt(x, y)
    sum += (c & 0xff) + ((c >> 8) & 0xff) + ((c >> 16) & 0xff)
  }
  return sum / (x1 - x0)
}

test('render: a block of wax scatters light into a shadow', {skip: gpu}, (t) => {
  using session = open()
  const ctx = session.ctx
  const host = hostOf(ctx)
  const made = (invocation: string) => cdcc.invoke(ctx, invocation) as Record<string, cdcc.Ref>
  const assign = (object: number, material: cdcc.Ref) => {
    const o = cdcc.get(ctx, `scene.objects[${object}]`) as cdcc.Ref
    cdcc.invoke(ctx, `render.material.assign(target='${o.text}' material='${material.text}')`)
  }

  /* The wax: a block of 2 on a floor, and a block high above it, out of view, that shades the half where x > 1. */
  ok(fd.addBoxAt(host, 'Floor', 12, -5, -5, -12))
  ok(fd.addBoxAt(host, 'Wax', 2, 0, 0, 0))
  ok(fd.addBoxAt(host, 'Slab', 2, 1, -0.5, 6))
  const wax = made(
    "render.material.new(name='Wax' baseColor=(0.9, 0.72, 0.5) roughness=0.6 subsurface=1.0 subsurfaceScale=1.0)",
  ).material
  const grey = made("render.material.new(name='Grey' baseColor=(0.5, 0.5, 0.5))").material
  assign(0, grey)
  assign(1, wax)
  assign(2, grey)
  const sun = made("render.light.newObject(name='Sun' kind='sun' location=(1.0, 1.0, 9.0))").object
  cdcc.invoke(ctx, `render.lookAt(object='${sun.text}' target=(1.0, 1.0, 0.0))`)
  made("render.light.newObject(name='Sky' kind='environment')")
  const cam = made("render.camera.newObject(name='Cam' location=(1.0, -3.0, 6.5))").object
  cdcc.invoke(ctx, `render.lookAt(object='${cam.text}' target=(1.0, 1.0, 2.0))`)

  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-scatter-'))
  t.after(() => rmSync(dir, {recursive: true, force: true}))
  using s = settings(384, 384)
  s.cameraFrom = 'scene'
  s.ids = true
  assert.deepEqual([s.scatter.on, s.scatter.colorAfter], [false, true], 'off by default, the color after the blur')

  s.displayPath = join(dir, 'off.png')
  using off = rendered(renderer()(host, s))
  assert.equal(off.scatterObjects, 0)
  assert.ok(!Array.from(off.passes()).includes('scatter_blur'))

  s.scatter.on = true
  s.displayPath = join(dir, 'on.png')
  using on = rendered(renderer()(host, s))
  assert.equal(on.scatterObjects, 1, 'the wax alone')
  assert.ok(Array.from(on.passes()).includes('scatter_light') && Array.from(on.passes()).includes('scatter_blur'))

  /* Along a row across the top's shadow edge: find where the wax is lit, then the shade next to it. */
  const waxText = (cdcc.get(ctx, 'scene.objects[1]') as cdcc.Ref).text
  const waxId = Array.from(on.ids()).find((id) => on.objectOf(id) === waxText)
  assert.ok(waxId !== undefined, `${waxText} among ${Array.from(on.ids()).map((id) => on.objectOf(id))}`)
  /* A row across the wax's top: a quarter of the way down the rows it shows in. */
  const rows = Array.from({length: on.height}, (_, y) => y).filter((y) => {
    for (let x = 0; x < on.width; x++) if (on.idAt(x, y) === waxId) return true
    return false
  })
  const y = rows[Math.round(rows.length * 0.25)]
  const cols = Array.from({length: on.width}, (_, x) => x).filter((x) => on.idAt(x, y) === waxId)
  assert.ok(cols.length > 40, `the wax spans the row (${cols.length} pixels)`)
  const levels = cols.map((x) => brightness(off, y, x, x + 1))
  const lit = Math.max(...levels)
  const edge = cols.findIndex((_, i) => i > 0 && levels[i] < 0.6 * lit && levels[i - 1] >= 0.6 * lit)
  assert.ok(edge > 4 && edge < cols.length - 8, `a shadow's edge across the wax (at ${edge} of ${cols.length})`)
  const shade = [cols[edge + 2], cols[edge + 6]] as const
  const before = brightness(off, y, shade[0], shade[1]), after = brightness(on, y, shade[0], shade[1])
  t.diagnostic(`next to the edge: ${before.toFixed(1)} off, ${after.toFixed(1)} on; lit ${lit.toFixed(1)}`)
  assert.ok(after > before + 4, 'the light reaches into the shadow')

  /* Nothing scatters: the passes don't run. */
  cdcc.set(ctx, 'materials["Wax"].subsurface', 0.0)
  using none = rendered(renderer()(host, s))
  assert.equal(none.scatterObjects, 0)
  assert.ok(!Array.from(none.passes()).includes('scatter_blur'))

  /* Far too small to show: a warning names the fix. */
  cdcc.set(ctx, 'materials["Wax"].subsurface', 1.0)
  cdcc.set(ctx, 'materials["Wax"].subsurfaceScale', 0.0001)
  using small = renderer()(host, s)
  assert.ok(small.status.ok(), small.status.message())
  const warnings = Array.from({length: small.warningCount()}, (_, i) => small.warning(i))
  assert.equal(warnings.length, 1, JSON.stringify(warnings))
  assert.match(warnings[0], /half a pixel.*Subsurface Scale/)

  /* The preset turns it on, and bounced light. */
  using studio = settings(64, 64)
  ok(studio.usePreset('studio'))
  assert.deepEqual([studio.scatter.on, studio.bouncedLight.on, studio.bouncedLight.rays], [true, true, 32])

  const keep = process.env.FORGEDCC_RENDER_OUT
  if (keep) {
    copyFileSync(join(dir, 'off.png'), join(keep, 'render-scatter-off.png'))
    copyFileSync(join(dir, 'on.png'), join(keep, 'render-scatter-on.png'))
  }
  t.diagnostic(`off ${off.totalMs.toFixed(1)} ms, on ${on.totalMs.toFixed(1)} ms; adapter ${on.adapter}`)
})
