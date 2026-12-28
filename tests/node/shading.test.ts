/**
 * Averaged normals by script (docs/rendering/smooth-shading.md): `shadeSmooth` and `shadeFlat`, their undo steps, what they
 * refuse, saving, and pictures: the normals of a ball, a second render, a comparison after a small edit, and the cut view.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {Session, type Context, type Ref} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'
import {box, cutBands, setPositions, shadeFlat, shadeSmooth, topology} from 'forgedcc-script'

import {comparer, gpu, hostOf, ok, open, rendered, renderer, settings, values, type RenderResult, type RenderSettings} from './support.ts'

const objectOf = (ctx: Context, name: string) => cdcc.get(ctx, `scene.objects[${JSON.stringify(name)}]`) as Ref

/** A ball with the radius 1 about the origin, made of a box cut 8 times in each direction. */
function ball(ctx: Context) {
  box(ctx, [2, 2, 2], {name: 'Ball'})
  for (const along of [[1, 0, 0], [0, 1, 0], [0, 0, 1]] as [number, number, number][]) cutBands(ctx, 'Ball', {along, count: 8})
  const corners = [...topology(ctx, 'Ball').verts()]
  const to = corners.flatMap((v) => {
    const p = v.position().map((x) => x - 1)
    return p.map((x) => x / Math.hypot(...p))
  })
  setPositions(ctx, 'Ball', corners.map((v) => v.key()), to, {split: true})
}

function draw(ctx: Context, change?: (s: RenderSettings) => void): RenderResult {
  using s = settings(160, 160)
  s.normals = s.depth = true
  s.lookFrom(2.4, -2.4, 1.6, 0, 0, 0)
  change?.(s)
  return rendered(renderer()(hostOf(ctx), s))
}

/** How many pixels changed in shape or normal, and how many only in color. */
function changes(a: RenderResult, b: RenderResult) {
  using d = comparer()(a, b)
  assert.ok(d.status.ok(), d.status.message())
  return [d.changedPixels, d.shadedPixels]
}

test('shadeSmooth and shadeFlat: undo steps, and what is refused', () => {
  using session = open()
  const {ctx} = session
  box(ctx, [1, 1, 1], {name: 'Box "A"'})
  const steps = () => cdcc.historyState(ctx).undoId
  const before = steps()
  shadeSmooth(ctx, 'Box "A"')
  const once = steps()
  assert.notEqual(once, before)
  shadeSmooth(ctx, objectOf(ctx, 'Box "A"'), 25)
  assert.equal(steps(), once, 'the same angle is no step')
  shadeSmooth(ctx, 'Box "A"', 40)
  shadeFlat(ctx, 'Box "A"')
  const flat = steps()
  assert.ok(flat > once)
  shadeFlat(ctx, 'Box "A"')
  assert.equal(steps(), flat, 'flat already')
  for (let i = 0; i < 3; i++) cdcc.undo(ctx)
  assert.equal(steps(), before)

  assert.throws(() => shadeSmooth(ctx, 'Nothing'), /no such item/)
  assert.throws(() => shadeSmooth(ctx, 'Box "A"', 200), /200: give degrees/)
  assert.throws(() => shadeSmooth(ctx, cdcc.get(ctx, 'complexes[0]') as Ref), /isn't an object/)
  assert.equal(steps(), before)
})

test('render: averaged normals of a ball', {skip: gpu}, () => {
  using session = open()
  const {ctx} = session
  ball(ctx)
  /* How far the normals are off the exact ones, in degrees, on average. */
  const off = (r: RenderResult) => {
    let [sum, n] = [0, 0]
    for (let y = 0; y < r.height; y += 2) {
      for (let x = 0; x < r.width; x += 2) {
        if (!r.hit(x, y)) continue
        const [p, q] = [values(r.positionAt(x, y)), values(r.normalAt(x, y))]
        assert.ok(Math.abs(Math.hypot(...q) - 1) < 1e-6, 'normalAt has the length 1')
        const cosine = p.reduce((s, v, i) => s + v * q[i], 0) / Math.hypot(...p)
        sum += Math.acos(Math.min(1, cosine))
        n++
      }
    }
    assert.ok(n > 1000, `${n} pixels`)
    return ((sum / n) * 180) / Math.PI
  }
  using flat = draw(ctx)
  assert.ok(off(flat) > 3, String(off(flat)))

  shadeSmooth(ctx, 'Ball')
  using soft = draw(ctx)
  assert.equal(soft.meshesBuilt, 1)
  assert.ok(off(soft) < 0.9, String(off(soft)))
  using again = draw(ctx)
  assert.deepEqual([again.meshesBuilt, ...changes(soft, again)], [0, 0, 0], 'nothing is averaged again')

  cdcc.undo(ctx)
  using undone = draw(ctx)
  assert.deepEqual(changes(flat, undone), [0, 0])
  cdcc.redo(ctx)
  using redone = draw(ctx)
  assert.deepEqual(changes(soft, redone), [0, 0])

  /* saved and loaded */
  const {bytes} = cdcc.saveLibrary(ctx)
  const host = fd.newEmptyDocument() as Host
  using loaded = new Session(host, fd.context(host) as Context)
  cdcc.loadLibrary(loaded.ctx, bytes)
  ok(fd.useFirstScene(host))
  using fromFile = draw(loaded.ctx)
  assert.deepEqual(changes(soft, fromFile), [0, 0])

  /* The cut is the same with averaged normals. */
  const cut = (s: RenderSettings) => ok(s.cutAt('front', 0))
  using softCut = draw(ctx, cut)
  shadeFlat(ctx, 'Ball')
  using flatCut = draw(ctx, cut)
  assert.deepEqual(Array.from(softCut.cutAreas()), Array.from(flatCut.cutAreas()))
  let [inside, other] = [0, 0]
  for (let y = 0; y < softCut.height; y++) {
    for (let x = 0; x < softCut.width; x++) {
      if (softCut.isCut(x, y) !== flatCut.isCut(x, y)) other++
      else if (softCut.isCut(x, y)) inside++
    }
  }
  assert.ok(inside > 1000 && other === 0, `${inside} ${other}`)
})

test('render: a small edit of a ball with averaged normals changes only pixels around it', {skip: gpu}, () => {
  using session = open()
  const {ctx} = session
  ball(ctx)
  /* The vertex nearest the camera, moved out a little: how many pixels change, and how wide their box is. */
  const edited = () => {
    using before = draw(ctx)
    const nearest = [...topology(ctx, 'Ball').verts()]
      .map((v) => ({key: v.key(), at: v.position()}))
      .sort((a, b) => 2.4 * (b.at[0] - b.at[1]) + 1.6 * b.at[2] - 2.4 * (a.at[0] - a.at[1]) - 1.6 * a.at[2])[0]
    setPositions(ctx, 'Ball', [nearest.key], nearest.at.map((x) => x * 1.02), {split: true})
    using after = draw(ctx)
    using d = comparer()(before, after)
    cdcc.undo(ctx)
    return {pixels: d.changedPixels, wide: d.right - d.left}
  }
  const flat = edited()
  shadeSmooth(ctx, 'Ball')
  const soft = edited()
  /* The faces around the edited ones change too, as they share the edited corners' normals. No others do. */
  assert.ok(flat.pixels > 50 && soft.pixels > flat.pixels, JSON.stringify({flat, soft}))
  assert.ok(soft.wide < 3 * flat.wide, JSON.stringify({flat, soft}))
})
