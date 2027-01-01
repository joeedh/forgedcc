/**
 * Repeated detailed bodies of a generated object, which are drawn as copies of one mesh
 * (docs/renderer/copies.md, "Bodies of a generated block"): the pictures, faces, cuts and comparisons are the same as when the
 * bodies are in the object's own mesh. `forgedcc::listGeneratedBodies` switches between the two.
 */
import assert from 'node:assert/strict'
import {mkdtempSync, rmSync, writeFileSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import {box, elementPath, pickKey, updateGenerated} from 'forgedcc-script'

import {png} from './png.ts'
import {makePosts, type Posts} from './posts.ts'
import {comparer, gpu, hostOf, ok, open, renderer, settings, sheetRenderer, type RenderResult, type RenderSettings} from './support.ts'

const material = (ctx: Context, name: string) => cdcc.run(ctx, 'render.material.new', {name})

/** 12 posts through a floor of 0.4 m, with a material each. */
function scene(ctx: Context, count = 12): Posts {
  material(ctx, 'steel')
  const posts = makePosts(ctx, 'Posts', count)
  const floor = box(ctx, [20, 8, 0.4], {name: 'Floor', origin: [-1.5, -3, 0.4]})
  const {material: wood} = material(ctx, 'floor') as {material: cdcc.Ref}
  cdcc.run(ctx, 'render.material.assign', {target: floor.object as cdcc.Ref, material: wood})
  return posts
}
type Change = (s: RenderSettings) => void
const cut: Change = (s) => ok(s.cutAt('top', 1.1))
/** Through the floor too, where the posts and the floor overlap. */
const lowCut: Change = (s) => ok(s.cutAt('top', 0.6))

/** The scene from a camera that doesn't depend on what is in it. */
function draw(ctx: Context, change: Change = () => {}): RenderResult {
  using s = settings(300, 200)
  s.faces = s.normals = s.depth = true
  s.lookFrom(-3, -7, 5, 8, 1.4, 0.8)
  change(s)
  const r = renderer()(hostOf(ctx), s)
  assert.ok(r.status.ok(), r.status.message())
  assert.deepEqual(Array.from({length: r.warningCount()}, (_, i) => r.warning(i)), [])
  return r
}
/** With the bodies in the mesh, and as copies. */
function bothWays<T>(ctx: Context, make: () => T): [T, T] {
  return [false, true].map((on) => {
    ok(fd.listGeneratedBodies(ctx, on))
    return make()
  }) as [T, T]
}
/** In how many pixels of two pictures `of` differs. */
function differing(a: RenderResult, b: RenderResult, of: (r: RenderResult, x: number, y: number) => unknown): number {
  let n = 0
  for (let y = 0; y < a.height; y++) for (let x = 0; x < a.width; x++) n += +(of(a, x, y) !== of(b, x, y))
  return n
}
const colorsDiffer = (a: RenderResult, b: RenderResult) => differing(a, b, (r, x, y) => r.colorAt(x, y))
/** The pixels with a copy, and how many of them name no face. */
function copiesIn(r: RenderResult) {
  let copies = 0, unnamed = 0
  for (let y = 0; y < r.height; y++) {
    for (let x = 0; x < r.width; x++) {
      if (r.instanceAt(x, y) === '') continue
      copies++
      unnamed += +(r.faceAt(x, y) === '' && !r.isCut(x, y))
    }
  }
  return {copies, unnamed}
}

test('bodies: which kinds are copies', () => {
  using session = open()
  const ctx = session.ctx
  const posts = makePosts(ctx, 'Posts', 8)
  const hollow = makePosts(ctx, 'Hollow', 9, 'empty')
  const counts = () => Object.fromEntries(updateGenerated(ctx).map((r) => [r.name, [r.bodyCopies, r.kindsWithRooms]]))
  ok(fd.listGeneratedBodies(ctx, true))
  assert.deepEqual(counts(), {Posts: [8, 0], Hollow: [0, 1]})
  cdcc.set(ctx, posts.count, 7)
  cdcc.set(ctx, hollow.count, 7)
  assert.deepEqual(counts(), {Posts: [0, 0], Hollow: [0, 0]}, 'fewer than 8 stay in the mesh')
  cdcc.set(ctx, posts.count, 9)
  assert.deepEqual(counts(), {Posts: [9, 0]})
  ok(fd.listGeneratedBodies(ctx, false))
  assert.equal(counts().Posts[0], 0)
})

test('bodies: a picked face has the same key', () => {
  using session = open()
  const ctx = session.ctx
  makePosts(ctx, 'Posts', 12)
  /* From above, 20 m in 400 pixels. */
  const top: cdcc.ViewSpec = {
    viewport: [0, 0, 400, 400],
    view: [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -9, -2, -60, 1],
    proj: [0.1, 0, 0, 0, 0, 0.1, 0, 0, 0, 0, -0.01, 0, 0, 0, 0, 1],
    ortho: true,
  }
  const [mesh, copies] = bothWays(ctx, () => {
    const found: (string | undefined)[] = []
    for (let y = 100; y < 300; y += 3) for (let x = 0; x < 400; x += 3) found.push(pickKey(ctx, top, x, y)?.path)
    return found
  })
  assert.ok(new Set(mesh).size > 40, `${new Set(mesh).size} different faces`)
  assert.deepEqual(copies, mesh)
})

test('render: the faces of bodies that are copies', {skip: gpu}, (t) => {
  using session = open()
  const ctx = session.ctx
  const posts = scene(ctx)
  const face = (r: RenderResult, x: number, y: number) => r.faceAt(x, y)
  const seen: number[] = []
  const check = (what: string, change?: Change) => {
    const [mesh, copies] = bothWays(ctx, () => draw(ctx, change))
    using a = mesh, b = copies
    const {copies: pixels, unnamed} = copiesIn(b)
    assert.deepEqual([copiesIn(a).copies, unnamed, differing(a, b, face)], [0, 0, 0], what)
    assert.ok(pixels > 100, `${what}: ${pixels} pixels of copies`)
    assert.ok(colorsDiffer(a, b) < 20, `${what}: ${colorsDiffer(a, b)} colors`)
    seen.push(pixels)
  }
  check('12 posts')
  check('12 posts, cut', cut)
  /* Numbers belong to one version of the block: after a change they are others. */
  cdcc.set(ctx, posts.sides, 27)
  check('27 sides')
  cdcc.set(ctx, posts.count, 9)
  check('9 posts')
  cdcc.set(ctx, posts.count, 12)
  check('12 again, cut lower', lowCut)
  /* Check that the face path taken from a pixel has the class and material of the post drawn there. */
  ok(fd.listGeneratedBodies(ctx, true))
  using r = draw(ctx)
  const paths = new Set<string>()
  for (let y = 0; y < r.height; y += 4) for (let x = 0; x < r.width; x += 4) if (r.instanceAt(x, y)) paths.add(elementPath(ctx, r.faceAt(x, y)) as string)
  const classes = new Set([...paths].map((path) => cdcc.get(ctx, `${path}.class`)))
  assert.deepEqual([...classes].sort(), ['post', 'top'])
  assert.ok([...paths].every((path) => path.startsWith('generated["Posts"].faces["') && cdcc.get(ctx, `${path}.material`) === 'steel'))
  t.diagnostic(`pixels of copies: ${seen.join(', ')}; ${paths.size} faces`)
})

test('render: a sheet names the faces of bodies in each view', {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  scene(ctx)
  const [mesh, copies] = bothWays(ctx, () => {
    using s = settings(160, 120)
    s.faces = true
    /* The bounds of listed bodies are larger, so the views would be framed differently. */
    s.frameOn = (cdcc.get(ctx, 'scene.objects["Floor"]') as cdcc.Ref).text
    const r = sheetRenderer()(hostOf(ctx), s, 'front, top, iso')
    assert.ok(r.status.ok(), r.status.message())
    return r
  })
  using a = mesh, b = copies
  assert.equal(differing(a, b, (r, x, y) => r.faceAt(x, y)), 0)
  for (const view of ['front', 'top', 'iso']) {
    let n = 0
    for (let y = 0; y < b.height; y += 2) for (let x = 0; x < b.width; x += 2) n += +(b.tileAt(x, y) === view && b.instanceAt(x, y) !== '')
    assert.ok(n > 20, `${view}: ${n}`)
  }
})

/* 7 posts are in the mesh and 8 are copies. Only the pixels of the new post change, as they do without copies. */
test('render: a kind of bodies that becomes copies', {skip: gpu}, (t) => {
  using session = open()
  const ctx = session.ctx
  const posts = scene(ctx, 7)
  const said: string[] = []
  for (const [what, change] of [['whole', undefined], ['cut', cut], ['cut lower', lowCut]] as const) {
    const [mesh, copies] = bothWays(ctx, () => {
      cdcc.set(ctx, posts.count, 7)
      using seven = draw(ctx, change)
      assert.equal(copiesIn(seven).copies, 0)
      cdcc.set(ctx, posts.count, 8)
      using eight = draw(ctx, change)
      using d = comparer()(seven, eight)
      assert.ok(d.status.ok(), d.status.message())
      const last = copiesIn(eight).copies
      return {changed: d.changedPixels, bounds: [d.left, d.top, d.right, d.bottom], faces: Array.from(d.faces()), last}
    })
    assert.ok(mesh.last === 0 && copies.last > 50, `${what}: ${copies.last} pixels of copies`)
    assert.ok(copies.changed > 3 && copies.changed < copies.last / 2, `${what}: ${copies.changed} of ${copies.last}`)
    assert.deepEqual({...copies, last: 0}, mesh, what)
    said.push(`${what}: ${copies.changed} pixels, ${copies.faces.length} faces`)
  }
  t.diagnostic(said.join('; '))
})

/** Gives the material a network with patterns in the object's space: an image from three sides, and bumps from a noise. */
function addPatterns(ctx: Context, name: string) {
  cdcc.run(ctx, 'render.material.newNetwork', {material: cdcc.get(ctx, `materials["${name}"]`) as cdcc.Ref})
  const net = `materials["${name}"].network`
  const count = cdcc.get(ctx, `${net}.nodes.length`) as number
  const type = (i: number) => cdcc.get(ctx, `${net}.nodes[${i}].type`)
  const shader = Array.from({length: count}, (_, i) => i).find((i) => type(i) === 'render.shader.principled')
  const principled = Number(cdcc.get(ctx, `${net}.nodes[${shader}].id`))
  const [image, noise, bump] = ['imageTexture', 'noise', 'bump'].map((node, i) =>
    cdcc.addGraphNode(ctx, net, `render.shader.${node}`, -600 + 200 * i, 0)
  )
  const {image: file} = cdcc.run(ctx, 'render.image.open', {path: 'stripes.png'}) as {image: cdcc.Ref}
  cdcc.set(ctx, `${net}.nodes[#${image}].params.image`, file)
  cdcc.set(ctx, `${net}.nodes[#${noise}].inputs.scale`, 6)
  cdcc.set(ctx, `${net}.nodes[#${bump}].inputs.distance`, 0.03)
  cdcc.addGraphLink(ctx, net, image, 'color', principled, 'baseColor')
  cdcc.addGraphLink(ctx, net, noise, 'factor', bump, 'height')
  cdcc.addGraphLink(ctx, net, bump, 'normal', principled, 'normal')
  assert.deepEqual(cdcc.graphDiagnostics(ctx, net), [])
}

test('render: patterns run through bodies as they do in the mesh', {skip: gpu}, (t) => {
  using session = open()
  const ctx = session.ctx
  const folder = mkdtempSync(join(tmpdir(), 'forgedcc-bodies-'))
  try {
    /* Stripes that differ across and along, so that each side of the image is told apart. */
    const size = 64, rgb = new Uint8Array(size * size * 3)
    for (let i = 0; i < size * size; i++) {
      const x = i % size, y = Math.floor(i / size)
      rgb.set([(x >> 3) & 1 ? 220 : 60, (y >> 4) & 1 ? 200 : 40, x * 3], i * 3)
    }
    writeFileSync(join(folder, 'stripes.png'), png(size, size, rgb))
    scene(ctx)
    addPatterns(ctx, 'steel')
    /* The object turned, scaled and moved: its own space isn't the world's. */
    const object = 'scene.objects["Posts"]'
    cdcc.set(ctx, `${object}.transform.location`, [0.3, -0.2, 0.1])
    cdcc.set(ctx, `${object}.transform.scale`, [0.9, 1.1, 1])
    const far = (r: RenderResult, s: RenderResult, x: number, y: number) =>
      [0, 8, 16].some((k) => Math.abs(((r.colorAt(x, y) >>> k) & 255) - ((s.colorAt(x, y) >>> k) & 255)) > 6)
    for (const [what, change] of [['whole', undefined], ['cut', cut]] as const) {
      const [mesh, copies] = bothWays(ctx, () => draw(ctx, (s) => ((s.imageFolder = folder), change?.(s))))
      using a = mesh, b = copies
      let bodies = 0, other = 0
      for (let y = 0; y < b.height; y++) {
        for (let x = 0; x < b.width; x++) {
          if (b.instanceAt(x, y) === '') continue
          bodies++
          other += +far(a, b, x, y)
        }
      }
      t.diagnostic(`${what}: ${other} of ${bodies} pixels of posts have another color`)
      assert.ok(bodies > 300 && other < bodies / 50, `${what}: ${other} of ${bodies}`)
    }
  } finally {
    rmSync(folder, {recursive: true, force: true})
  }
})
