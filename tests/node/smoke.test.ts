/**
 * S3's smoke test (docs/plans/2026-12-01-s3-one-native-image.md): forgedcc.node in plain Node,
 * through coredcc's TS layer, editing an UberTopo complex by datapath with undo and redo.
 */
import assert from 'node:assert/strict'
import {createRequire} from 'node:module'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {Session, type Context} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'

const addonPath = process.env.FORGEDCC_ADDON as string
const addon = createRequire(import.meta.url)(addonPath) as {kind: string; bindingKeys(): string[]}
cdcc.load(addon)

const open = () => {
  const host = fd.newDocument() as Host
  return new Session(host, fd.context(host) as Context)
}
const ok = (st: {ok(): boolean; message(): string} & Disposable) => {
  try {
    assert.ok(st.ok(), st.message())
  } finally {
    st[Symbol.dispose]()
  }
}

test('one image: coredcc and forgedcc bindings in one addon', () => {
  assert.equal(addon.kind, 'napi')
  const keys = addon.bindingKeys()
  for (const k of ['coredcc::Context', 'coredcc::undo', 'forgedcc::Host', 'forgedcc::addBox']) {
    assert.ok(keys.some((key) => key === k || key.startsWith(`${k}[`)), `no binding ${k}`)
  }
})

test('a box: read it, set a face weight, undo and redo', () => {
  using session = open()
  const ctx = session.ctx
  const host = (ctx as unknown as {__host: Host}).__host
  ok(fd.addBox(host, 'box', 2))

  assert.equal(cdcc.get(ctx, 'complexes.length'), 1)
  assert.equal(cdcc.get(ctx, 'complexes["box"].faces.length'), 6)
  assert.equal(cdcc.get(ctx, 'complexes["box"].verts.length'), 8)
  const weight = 'complexes["box"].faces[2].weight'
  assert.equal(cdcc.get(ctx, weight), 0)

  cdcc.set(ctx, weight, 0.5)
  assert.equal(cdcc.get(ctx, weight), 0.5)
  assert.ok(cdcc.canUndo(ctx))
  cdcc.undo(ctx)
  assert.equal(cdcc.get(ctx, weight), 0)
  assert.ok(cdcc.canRedo(ctx))
  cdcc.redo(ctx)
  assert.equal(cdcc.get(ctx, weight), 0.5)
})

test('a box: a corner is where the size says', () => {
  using session = open()
  const ctx = session.ctx
  ok(fd.addBox((ctx as unknown as {__host: Host}).__host, 'b', 2))
  const corners = Array.from({length: 8}, (_, i) => cdcc.get(ctx, `complexes["b"].verts[${i}].co`) as number[])
  const max = corners.reduce((m, c) => Math.max(m, ...c), -Infinity)
  const min = corners.reduce((m, c) => Math.min(m, ...c), Infinity)
  assert.equal(max, 2)
  assert.equal(min, 0)
})

/* S2 (docs/plans/2026-12-01-s2-slang-wgsl-dawn.md): Dawn and Slang in the same image, under plain
 * Node. Bound only when forgedcc is built with FORGEDCC_GPU, which sets FORGEDCC_S2_SHADERS. */
const shaders = process.env.FORGEDCC_S2_SHADERS
test('the GPU: Slang to WGSL, run on a WARP device in Node', {skip: shaders ? false : 'FORGEDCC_GPU is off'}, () => {
  const probe = (fd as unknown as Record<string, (dir: string) => string>).gpuProbe
  assert.equal(typeof probe, 'function', 'no forgedcc::gpuProbe binding')
  const report = probe(shaders as string)
  assert.ok(/\npassed\n$/.test(report), report)
  assert.match(report, /Microsoft Basic Render Driver \(vendor 0x1414/)
  assert.match(report, /forgedcc_dawn\.dll from .*forgedcc_dawn\.dll/)
})
