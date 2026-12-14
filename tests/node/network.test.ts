/**
 * C4 N6 (docs/plans/2026-12-13-c4-shading-networks.md): a shading network made by a script, through
 * coredcc's TS graph API, and drawn. A value edit compiles nothing; a structural edit compiles one
 * program, whose time is reported (t.diagnostic), not checked.
 */
import assert from 'node:assert/strict'
import {copyFileSync, mkdtempSync, rmSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'

import {gpu, hostOf, ok, open, renderer, rendered, settings, type RenderResult} from './support.ts'
import * as fd from 'coredcc-gen/forgedcc/functions'

/* The pixels of @p a and @p b that differ, and the distinct colors in @p a. */
const compare = (a: RenderResult, b: RenderResult) => {
  let differing = 0
  const colors = new Set<number>()
  for (let y = 0; y < a.height; y++) {
    for (let x = 0; x < a.width; x++) {
      const c = a.colorAt(x, y)
      colors.add(c)
      if (c !== b.colorAt(x, y)) differing++
    }
  }
  return {differing, colors: colors.size}
}

test('render: a shading network made by a script; a value edit compiles nothing, a link one program', {skip: gpu}, (t) => {
  using session = open()
  const ctx = session.ctx
  const host = hostOf(ctx)
  ok(fd.addBoxAt(host, 'a', 1, 0, 0, 0))
  ok(fd.addBoxAt(host, 'b', 1, 1.5, 0, 0))
  const made = (invocation: string) => cdcc.invoke(ctx, invocation) as Record<string, cdcc.Ref>
  const material = made("render.material.new(name='Marble')").material
  for (const i of [0, 1]) {
    const object = cdcc.get(ctx, `scene.objects[${i}]`) as cdcc.Ref
    cdcc.invoke(ctx, `render.material.assign(target='${object.text}' material='${material.text}')`)
  }
  const sun = made("render.light.newObject(name='Sun' kind='sun' location=(2.0, -3.0, 4.0))").object
  cdcc.invoke(ctx, `render.lookAt(object='${sun.text}' target=(0.0, 0.0, 0.0))`)
  made("render.light.newObject(name='Sky' kind='environment')")
  const cam = made("render.camera.newObject(name='Cam' location=(5.0, -6.0, 4.0))").object
  cdcc.invoke(ctx, `render.lookAt(object='${cam.text}' target=(1.25, 0.5, 0.5))`)

  /* newNetwork makes an Output and a Principled node; the script adds Noise into a Color Ramp into Base Color. */
  made(`render.material.newNetwork(material='${material.text}')`)
  const net = 'materials["Marble"].network'
  const count = cdcc.get(ctx, `${net}.nodes.length`) as number
  const nodes = Array.from({length: count}, (_, i) => ({
    id: Number(cdcc.get(ctx, `${net}.nodes[${i}].id`)),
    type: cdcc.get(ctx, `${net}.nodes[${i}].type`) as string,
  }))
  const principled = nodes.find((n) => n.type === 'render.shader.principled')?.id
  assert.ok(principled !== undefined, `no Principled node in ${JSON.stringify(nodes)}`)
  const noise = cdcc.addGraphNode(ctx, net, 'render.shader.noise', -600, 0)
  const ramp = cdcc.addGraphNode(ctx, net, 'render.shader.colorRamp', -300, 0)
  cdcc.addGraphLink(ctx, net, noise, 'factor', ramp, 'factor')
  cdcc.addGraphLink(ctx, net, ramp, 'color', principled, 'baseColor')
  const at = (node: number) => `${net}.nodes[#${node}]`
  cdcc.set(ctx, `${at(noise)}.inputs.scale`, 3)
  cdcc.set(ctx, `${at(ramp)}.params.stops[0].color`, [0.05, 0.08, 0.3])
  cdcc.set(ctx, `${at(ramp)}.params.stops[1].color`, [0.9, 0.85, 0.8])
  assert.deepEqual(cdcc.graphDiagnostics(ctx, net), [])

  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-network-'))
  using s = settings(256, 192)
  s.displayPath = join(dir, 'network.png')
  using first = rendered(renderer()(host, s))
  assert.equal(first.programsCompiled, 1, 'the network compiled once')
  assert.equal(first.networksCompiled, 1)
  assert.deepEqual([first.programsFailed, first.programsPending], [0, 0])
  const keep = process.env.FORGEDCC_RENDER_OUT
  if (keep) copyFileSync(s.displayPath, join(keep, 'render-network.png'))
  using same = rendered(renderer()(host, s))
  assert.equal(same.programsCompiled, 0)
  assert.deepEqual([same.networksKept, same.networksRefilled, same.networksCompiled], [1, 0, 0], 'neither flattened nor compiled')
  assert.equal(compare(first, same).differing, 0)
  /* The noise draws more than the two stops' colors and their shading. */
  assert.ok(compare(first, first).colors > 200, `${compare(first, first).colors} colors`)

  /* Values: the noise's scale and a stop's color are read from the values buffer. */
  cdcc.set(ctx, `${at(noise)}.inputs.scale`, 8)
  cdcc.set(ctx, `${at(ramp)}.params.stops[1].color`, [0.9, 0.3, 0.1])
  using valued = rendered(renderer()(host, s))
  assert.equal(valued.programsCompiled, 0, 'a value edit compiles nothing')
  assert.deepEqual([valued.networksRefilled, valued.networksCompiled], [1, 0], 'and makes no text')
  assert.ok(compare(first, valued).differing > 1000, 'the value edit shows')

  /* Structure: a link from the noise to Roughness is a new program. */
  const link = cdcc.addGraphLink(ctx, net, noise, 'factor', principled, 'roughness')
  using linked = rendered(renderer()(host, s))
  assert.equal(linked.programsCompiled, 1, 'a structural edit compiles one program')
  assert.equal(linked.networksCompiled, 1)
  assert.deepEqual([linked.programsFailed, linked.programsPending], [0, 0])
  t.diagnostic(
    `first render ${first.totalMs.toFixed(1)} ms (compile ${first.compileMs.toFixed(1)}); unchanged ` +
      `${same.totalMs.toFixed(1)} ms (extract ${same.extractMs.toFixed(2)}); value edit ${valued.totalMs.toFixed(1)} ` +
      `ms (extract ${valued.extractMs.toFixed(2)}); structural edit ` +
      `${linked.totalMs.toFixed(1)} ms (compile ${linked.compileMs.toFixed(1)}, renderer ` +
      `${linked.renderMs.toFixed(1)}); adapter ${first.adapter}`,
  )

  /* With the link removed, the earlier program is still kept: no compile, and the picture before the link. */
  cdcc.removeGraphLink(ctx, net, link)
  using unlinked = rendered(renderer()(host, s))
  assert.equal(unlinked.programsCompiled, 0)
  assert.equal(compare(valued, unlinked).differing, 0)
  rmSync(dir, {recursive: true, force: true})
})
