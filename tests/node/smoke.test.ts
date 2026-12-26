/**
 * S3's smoke test (docs/plans/2026-12-01-s3-one-native-image.md): forgedcc.node in plain Node,
 * through coredcc's TS layer, editing an UberTopo complex by datapath with undo and redo; and C2's
 * renders of the document's scene.
 */
import assert from 'node:assert/strict'
import {copyFileSync, mkdtempSync, readFileSync, rmSync, statSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {Session, type Context} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'

import {
  addon,
  comparer,
  gpu,
  hostOf,
  ok,
  open,
  pngPixels,
  renderer,
  rendered,
  settings,
  shaders,
  sheetRenderer,
  values,
} from './support.ts'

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

  /* the live topology members (docs/plans/2026-12-22-script-geometry.md, stage 1) */
  assert.equal(cdcc.get(ctx, 'complexes["box"].edges.length'), 12)
  const face = cdcc.get(ctx, 'complexes["box"].faces[2].key') as string
  const verts = cdcc.get(ctx, `complexes["box"].faces["${face}"].vertKeys`) as string[]
  assert.equal(verts.length, 4)
  for (const v of verts) assert.equal((cdcc.get(ctx, `complexes["box"].verts["${v}"].edgeKeys`) as string[]).length, 3)
  const edge = cdcc.get(ctx, 'complexes["box"].edges[0].key') as string
  assert.equal((cdcc.get(ctx, `complexes["box"].edges["${edge}"].faceKeys`) as string[]).length, 2)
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
test('the GPU: Slang to WGSL, run on a WARP device in Node', {skip: shaders ? false : 'FORGEDCC_GPU is off'}, () => {
  const probe = (fd as unknown as Record<string, (dir: string) => string>).gpuProbe
  assert.equal(typeof probe, 'function', 'no forgedcc::gpuProbe binding')
  const report = probe(shaders as string)
  assert.ok(/\npassed\n$/.test(report), report)
  assert.match(report, /Microsoft Basic Render Driver \(vendor 0x1414/)
  assert.match(report, /forgedcc_dawn\.dll from .*forgedcc_dawn\.dll/)
})

/* C2 step 9 (docs/plans/2026-12-01-c2-offscreen-pbr.md): forgedcc::render under plain Node, on WARP unless
 * FORGEDCC_ADAPTER says otherwise. Its types are in support.ts. */
test('render: a box, framed, with its ids and files', {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  const host = (ctx as unknown as {__host: Host}).__host
  ok(fd.addBoxAt(host, 'box', 2, 100, -50, 20))
  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-render-'))
  using s = settings(256, 192)
  s.displayPath = join(dir, 'box.png')
  s.idPath = join(dir, 'box.ids')
  s.idPngPath = join(dir, 'box-ids.png')

  using first = rendered(renderer()(host, s))
  if (!process.env.FORGEDCC_ADAPTER) assert.match(first.adapter, /Microsoft Basic Render Driver/)
  assert.deepEqual(Array.from(first.ids()), [1])
  const [object] = cdcc.sceneObjects(ctx)
  assert.equal(first.objectOf(1), object?.text)
  assert.equal(first.idAt(128, 96), 1, 'the box is at the centre')
  for (const [x, y] of [[0, 0], [255, 0], [0, 191], [255, 191]]) assert.equal(first.idAt(x, y), 0, `background at ${x}, ${y}`)
  assert.equal(first.objectsDrawn, 1)
  assert.equal(first.meshesBuilt, 1)
  /* The sun's map draws the one box, as a group of its own (stage 4a). */
  assert.equal(first.shadowMaps, 1)
  assert.equal(first.castGroups, 1)
  assert.equal(first.castersDrawn, 1)
  assert.equal(first.shadowedLights, 0)
  const png = readFileSync(s.displayPath)
  assert.deepEqual(Array.from(png.subarray(0, 8)), [0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a])
  assert.equal(statSync(s.idPath).size, 256 * 192 * 4)
  assert.ok(statSync(s.idPngPath).size > 0)

  /* Nothing changed: no mesh made again, no bundle encoded, nothing written to the GPU. */
  using second = rendered(renderer()(host, s))
  assert.equal(second.meshesBuilt, 0)
  assert.equal(second.bundlesEncoded, 0)
  assert.equal(second.objectsWritten, 0)
  assert.equal(second.bytesUploaded, 0)
  assert.equal(second.idAt(128, 96), 1)
  /* For people to look at: FORGEDCC_RENDER_OUT names a directory to copy the pictures to. */
  const keep = process.env.FORGEDCC_RENDER_OUT
  if (keep) {
    copyFileSync(s.displayPath, join(keep, 'render-box.png'))
    copyFileSync(s.idPngPath, join(keep, 'render-box-ids.png'))
  }
  rmSync(dir, {recursive: true, force: true})
})

test('render: the object carries the complex frame origin', {skip: gpu}, () => {
  using session = open()
  const host = (session.ctx as unknown as {__host: Host}).__host
  /* The far box's corner is at (100, -50, 20); a box at the origin would cover the same pixels if the
   * origin were lost. */
  ok(fd.addBoxAt(host, 'far', 2, 100, -50, 20))
  ok(fd.addBox(host, 'near', 2))
  using s = settings(64, 64)
  s.depth = true
  s.lookFrom(101, -58, 26, 101, -49, 21)
  using r = rendered(renderer()(host, s))
  assert.equal(r.idAt(32, 32), 1, 'the far box is at the centre')
  /* Both are in one list, which is culled as a whole, so both are drawn; only the far one is in view. */
  assert.deepEqual(Array.from(r.ids()), [1, 2])
  /* The view runs along (0, 9, -5) / sqrt(106) from 8 in front of the face y = -50, so it meets the face at
   * 8 sqrt(106) / 9 (at z = 21.6, on the face). Pixel (32, 32) is half a pixel off that axis. */
  const depth = r.depthAt(32, 32)
  const expected = (8 * Math.sqrt(106)) / 9
  assert.ok(Math.abs(depth - expected) < 0.05, `depth ${depth}, expected ${expected}`)
})

/* C3 step 3 (docs/plans/2026-12-03-c3-neutral-blocks.md): materials of the kit `render`, made and assigned by
 * commands. A red material on one box, a metal on the other box's mesh; then an edit of the red's color sends
 * that one object's bytes to the GPU and nothing else. */
test('render: materials from commands; a color edit writes one object', {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  const host = (ctx as unknown as {__host: Host}).__host
  ok(fd.addBoxAt(host, 'a', 1, 0, 0, 0))
  ok(fd.addBoxAt(host, 'b', 1, 1.5, 0, 0))
  const red = cdcc.invoke(ctx, "render.material.new(name='Red' baseColor=(0.8, 0.05, 0.05))").material as cdcc.Ref
  const steel = cdcc.invoke(ctx, "render.material.new(name='Steel' metallic=1.0 roughness=0.25)").material as cdcc.Ref
  const a = cdcc.get(ctx, 'scene.objects[0]') as cdcc.Ref
  const meshB = cdcc.get(ctx, 'scene.objects[1].data') as cdcc.Ref
  assert.ok(a instanceof cdcc.Ref && meshB instanceof cdcc.Ref)
  cdcc.invoke(ctx, `render.material.assign(target='${a.text}' material='${red.text}')`)
  cdcc.invoke(ctx, `render.material.assign(target='${meshB.text}' material='${steel.text}')`)
  assert.equal(cdcc.get(ctx, 'materials.length'), 2)

  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-materials-'))
  using s = settings(256, 192)
  s.displayPath = join(dir, 'materials.png')
  using first = rendered(renderer()(host, s))
  assert.deepEqual(Array.from(first.ids()), [1, 2])
  using same = rendered(renderer()(host, s))
  assert.equal(same.objectsWritten, 0)

  cdcc.set(ctx, 'materials["Red"].baseColor', [0.1, 0.2, 0.9])
  using edited = rendered(renderer()(host, s))
  assert.equal(edited.objectsWritten, 1, 'only the object drawn with the edited material')
  assert.equal(edited.meshesBuilt, 0)
  const keep = process.env.FORGEDCC_RENDER_OUT
  if (keep) copyFileSync(s.displayPath, join(keep, 'render-materials.png'))
  rmSync(dir, {recursive: true, force: true})
})

/* docs/renderer/readable-data.md: compareRenders from a script. A color edit
 * changes no pixel's geometry, only its color; hiding a box changes its pixels and names only it. */
test('render: comparing two renders of one document', {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  const host = hostOf(ctx)
  ok(fd.addBoxAt(host, 'a', 1, 0, 0, 0))
  ok(fd.addBoxAt(host, 'b', 1, 3, 0, 0)) // apart, so that neither hides the other
  const red = cdcc.invoke(ctx, "render.material.new(name='Red' baseColor=(0.8, 0.05, 0.05))").material as cdcc.Ref
  const a = cdcc.get(ctx, 'scene.objects[0]') as cdcc.Ref
  cdcc.invoke(ctx, `render.material.assign(target='${a.text}' material='${red.text}')`)
  using s = settings(160, 120)
  s.depth = s.normals = true
  using first = rendered(renderer()(host, s))
  ok(s.useCameraOf(first))

  cdcc.set(ctx, 'materials["Red"].baseColor', [0.1, 0.2, 0.9])
  using recolored = rendered(renderer()(host, s))
  using color = comparer()(first, recolored)
  assert.ok(color.status.ok(), color.status.message())
  assert.ok(color.same && color.changedPixels === 0 && color.shadedPixels > 0 && color.left === -1)
  assert.deepEqual(Array.from(color.objects()), [])

  s.hide(first.objectOf(2))
  using hidden = rendered(renderer()(host, s))
  using d = comparer()(first, hidden)
  assert.ok(d.status.ok() && !d.same && d.changedPixels > 0 && d.left <= d.right && d.top <= d.bottom)
  assert.deepEqual(Array.from(d.objects()), [first.objectOf(2)])
  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-compare-'))
  ok(d.writePicture(join(dir, 'difference.png')))
  assert.ok(statSync(join(dir, 'difference.png')).size > 0)
  rmSync(dir, {recursive: true, force: true})

  s.depth = false
  using flat = rendered(renderer()(host, s))
  using refused = comparer()(first, flat)
  assert.equal(refused.status.message(), 'The second render has no depth. Set `depth = true`.')
})

/* C3 step 6 (docs/plans/2026-12-03-c3-neutral-blocks.md): a scene made with the kit's commands, from materials to
 * the camera, renders from its own lights and camera. */
test('render: a whole scene from commands draws from its own lights and camera', {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  const host = (ctx as unknown as {__host: Host}).__host
  ok(fd.addBoxAt(host, 'a', 1, 0, 0, 0))
  ok(fd.addBoxAt(host, 'b', 1, 1.5, 0, 0))
  const made = (invocation: string) => cdcc.invoke(ctx, invocation) as Record<string, cdcc.Ref>
  const red = made("render.material.new(name='Red' baseColor=(0.8, 0.05, 0.05))").material
  const steel = made("render.material.new(name='Steel' metallic=1.0 roughness=0.25)").material
  const a = cdcc.get(ctx, 'scene.objects[0]') as cdcc.Ref
  const b = cdcc.get(ctx, 'scene.objects[1]') as cdcc.Ref
  cdcc.invoke(ctx, `render.material.assign(target='${a.text}' material='${red.text}')`)
  cdcc.invoke(ctx, `render.material.assign(target='${b.text}' material='${steel.text}')`)
  const sun = made("render.light.newObject(name='Sun' kind='sun' location=(2.0, -3.0, 4.0))").object
  cdcc.invoke(ctx, `render.lookAt(object='${sun.text}' target=(0.0, 0.0, 0.0))`)
  made("render.light.newObject(name='Sky' kind='environment')")
  const cam = made("render.camera.newObject(name='Cam' location=(5.0, -6.0, 4.0))").object
  cdcc.invoke(ctx, `render.lookAt(object='${cam.text}' target=(1.25, 0.5, 0.5))`)
  assert.equal(cdcc.get(ctx, 'lights.length'), 2)
  assert.equal(cdcc.get(ctx, 'cameras["Cam"].exposure'), 15)

  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-scene-'))
  using s = settings(256, 192)
  s.displayPath = join(dir, 'scene.png')
  using r = rendered(renderer()(host, s))
  assert.equal(r.cameraFrom, 'scene')
  assert.equal(r.lightsFrom, 'scene')
  assert.deepEqual([r.lights, r.cameras, r.objectsDrawn], [2, 1, 2])
  const keep = process.env.FORGEDCC_RENDER_OUT
  if (keep) copyFileSync(s.displayPath, join(keep, 'render-scene.png'))
  rmSync(dir, {recursive: true, force: true})
})

/* docs/rendering/outputs.md, "A transparent background" and "The `.hdr` file". */
test('a transparent background and an .hdr file', {skip: shaders ? false : 'FORGEDCC_GPU is off'}, () => {
  using session = open()
  const ctx = session.ctx
  const host = (ctx as unknown as {__host: Host}).__host
  ok(fd.addBoxAt(host, 'a', 1, 0, 0, 0))
  cdcc.invoke(ctx, "render.light.newObject(name='Sky' kind='environment')")
  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-clear-'))
  using s = settings(64, 48)
  s.displayPath = join(dir, 'clear.png')
  s.ev100 = 10
  s.transparent = true
  using clear = rendered(renderer()(host, s))
  const png = pngPixels(readFileSync(s.displayPath))
  assert.deepEqual([png.width, png.height], [64, 48])
  let partly = 0
  for (let y = 0; y < 48; y++) {
    for (let x = 0; x < 64; x++) {
      assert.equal(png.at(x, y), clear.colorAt(x, y), `the file's pixel ${x}, ${y}`)
      const alpha = png.at(x, y) >>> 24
      partly += alpha > 0 && alpha < 255 ? 1 : 0
    }
  }
  assert.deepEqual([png.at(0, 0), png.at(32, 24) >>> 24], [0, 255])
  assert.ok(partly > 20, `${partly} pixels partly covered`)
  assert.equal(clear.hdrToNits, 0)

  s.transparent = false
  s.hdrPath = join(dir, 'sky.hdr')
  using opaque = rendered(renderer()(host, s))
  assert.ok(Math.abs(opaque.hdrToNits / (1.2 * 2 ** 10) - 1) < 1e-6)
  assert.equal(readFileSync(s.hdrPath).toString('latin1', 0, 10), '#?RADIANCE')
  assert.equal(pngPixels(readFileSync(s.displayPath)).at(0, 0) >>> 24, 255)
  rmSync(dir, {recursive: true, force: true})
})

/* C3 step 6: the kit's blocks and two boxes, saved and loaded into an empty document, keep their values and draw
 * the same picture. The boxes need UberTopo b54d580, from which a complex saves and loads. */
test("render: the kit's blocks and boxes saved and loaded draw the same", {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  const host = (ctx as unknown as {__host: Host}).__host
  ok(fd.addBoxAt(host, 'a', 1, 0, 0, 0))
  ok(fd.addBoxAt(host, 'b', 1, 1.5, 0, 0))
  const made = (invocation: string) => cdcc.invoke(ctx, invocation) as Record<string, cdcc.Ref>
  const red = made("render.material.new(name='Red' baseColor=(0.8, 0.05, 0.05))").material
  const steel = made("render.material.new(name='Steel' metallic=1.0 roughness=0.25)").material
  const a = cdcc.get(ctx, 'scene.objects[0]') as cdcc.Ref
  const meshB = cdcc.get(ctx, 'scene.objects[1].data') as cdcc.Ref
  cdcc.invoke(ctx, `render.material.assign(target='${a.text}' material='${red.text}')`)
  cdcc.invoke(ctx, `render.material.assign(target='${meshB.text}' material='${steel.text}')`)
  const sun = made("render.light.newObject(name='Sun' kind='sun' location=(2.0, -3.0, 4.0))").object
  cdcc.invoke(ctx, `render.lookAt(object='${sun.text}' target=(0.0, 0.0, 0.0))`)
  made("render.light.newObject(name='Sky' kind='environment')")
  cdcc.set(ctx, 'lights["Sky"].color', [0.4, 0.6, 1.0])
  const cam = made("render.camera.newObject(name='Cam' location=(5.0, -6.0, 4.0))").object
  cdcc.invoke(ctx, `render.lookAt(object='${cam.text}' target=(1.25, 0.5, 0.5))`)
  cdcc.set(ctx, 'cameras["Cam"].exposure', 13)

  using s = settings(64, 48)
  using before = rendered(renderer()(host, s))
  assert.equal(before.cameraFrom, 'scene')
  assert.equal(before.objectsDrawn, 2)

  const {bytes, report} = cdcc.saveLibrary(ctx)
  assert.equal(report.issues.total, 0)
  const empty = fd.newEmptyDocument() as Host
  using loaded = new Session(empty, fd.context(empty) as Context)
  cdcc.loadLibrary(loaded.ctx, bytes)
  ok(fd.useFirstScene(empty))
  const values = (c: Context) =>
    ['materials["Steel"].metallic', 'lights["Sun"].intensity', 'lights["Sky"].color', 'cameras["Cam"].exposure'].map(
      (path) => cdcc.get(c, path),
    )
  assert.deepEqual(values(loaded.ctx), values(ctx))
  using after = rendered(renderer()(empty, s))
  assert.equal(after.cameraFrom, 'scene')
  assert.equal(after.lightsFrom, 'scene')
  assert.equal(after.objectsDrawn, 2)
  let differing = 0
  let reddish = 0
  for (let y = 0; y < before.height; y++) {
    for (let x = 0; x < before.width; x++) {
      const c = before.colorAt(x, y)
      if (c !== after.colorAt(x, y)) differing++
      if ((c & 0xff) > 60 && (c & 0xff) > 2 * ((c >>> 16) & 0xff)) reddish++
    }
  }
  assert.equal(differing, 0, 'pixels that differ after the load')
  assert.ok(reddish > 20, `the red box is drawn red: ${reddish} reddish pixels`)
  const sky = before.colorAt(1, 1)
  assert.ok(((sky >>> 16) & 0xff) > 60 && ((sky >>> 16) & 0xff) > (sky & 0xff), `a blue sky, not black: ${sky.toString(16)}`)
})

/* Renderer pipeline, stage 2a (docs/rendering.md): what a script can read. The id colors and their legend, the
 * depth as a grey PNG, normals and positions by pixel, and the camera that was used, taken for a second render. */
test('render: readable data, and the same camera again', {skip: gpu}, () => {
  using session = open()
  const host = hostOf(session.ctx)
  ok(fd.addBoxAt(host, 'a', 1, 0, 0, 0))
  ok(fd.addBoxAt(host, 'b', 1, 2, 0, 0))
  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-readable-'))
  using s = settings(128, 96)
  s.depth = true
  s.normals = true
  s.idColorsPath = join(dir, 'ids.png')
  s.depthPngPath = join(dir, 'depth.png')
  using r = rendered(renderer()(host, s))

  /* The legend: each object in the picture, as its color, its id and its object. */
  const ids = Array.from(r.ids())
  assert.deepEqual(ids, [1, 2])
  assert.deepEqual(Array.from(r.legend()), ids.map((id) => `${r.idColor(id)} ${id} ${r.objectOf(id)}`))
  assert.equal(r.idColor(0), '#000000')
  assert.equal(r.idColor(1), '#1253f3')
  for (const path of [s.idColorsPath, s.depthPngPath]) {
    assert.deepEqual(Array.from(readFileSync(path).subarray(1, 4)), [0x50, 0x4e, 0x47], path)
  }

  /* A pixel of box a, and the background. */
  let at: [number, number] | undefined
  for (let i = 0; i < r.width * r.height && !at; i++) {
    if (r.idAt(i % r.width, Math.floor(i / r.width)) === 1) at = [i % r.width, Math.floor(i / r.width)]
  }
  assert.ok(at, 'box a is in the picture')
  const [x, y] = at
  assert.ok(r.hit(x, y) && !r.hit(0, 0))
  assert.ok(r.depthPngNear > 0 && r.depthPngNear <= r.depthAt(x, y) && r.depthAt(x, y) <= r.depthPngFar)
  {
    const [n, p, none] = [r.normalAt(x, y), r.positionAt(x, y), r.positionAt(0, 0)].map((v) => values(v))
    assert.ok(Math.abs(Math.hypot(...n) - 1) < 1e-3, `a unit normal: ${n}`)
    assert.ok(p.every((v) => v > -1e-3 && v < 1 + 1e-3), `on box a: ${p}`)
    assert.deepEqual(none, [0, 0, 0])
  }

  /* The camera that was used, taken by a second render: the same pixels. */
  {
    const [eye, up] = [r.cameraEye, r.cameraUp].map((v) => values(v))
    assert.equal(eye.length, 3)
    assert.ok(Math.abs(Math.hypot(...up) - 1) < 1e-9, `a unit up: ${up}`)
  }
  assert.ok(!r.orthographic && r.fovY === 0.8 && r.nearClip > 0 && r.farClip > r.nearClip && r.ev100 === 15)
  using again = settings(128, 96)
  ok(again.useCameraOf(r))
  assert.ok(!again.frameAll && again.cameraFrom === 'settings')
  using r2 = rendered(renderer()(host, again))
  let differing = 0
  for (let i = 0; i < r.width * r.height; i++) {
    const [px, py] = [i % r.width, Math.floor(i / r.width)]
    if (r.colorAt(px, py) !== r2.colorAt(px, py) || r.idAt(px, py) !== r2.idAt(px, py)) differing++
  }
  assert.equal(differing, 0, 'pixels that differ with the same camera')
  const keep = process.env.FORGEDCC_RENDER_OUT
  if (keep) {
    copyFileSync(s.idColorsPath, join(keep, 'render-id-colors.png'))
    copyFileSync(s.depthPngPath, join(keep, 'render-depth.png'))
  }
  rmSync(dir, {recursive: true, force: true})
})

test('render: a named view, hiding, back faces and a sheet', {skip: gpu}, () => {
  using session = open()
  const host = hostOf(session.ctx)
  ok(fd.addBoxAt(host, 'a', 1, 0, 0, 0))
  ok(fd.addBoxAt(host, 'b', 1, 2, 0, 0))
  using s = settings(96, 64)
  s.view = 'top'
  using top = rendered(renderer()(host, s))
  assert.ok(top.orthographic)
  assert.deepEqual(Array.from(top.ids()), [1, 2])
  /* From the top, +x is to the right: box a on the left. */
  const row = Math.floor(top.height / 2)
  assert.ok(top.idAt(Math.floor(top.width * 0.3), row) === 1 && top.idAt(Math.floor(top.width * 0.7), row) === 2)

  s.hide(top.objectOf(2))
  using hidden = rendered(renderer()(host, s))
  assert.deepEqual(Array.from(hidden.ids()), [1])
  s.showAll()
  s.frameOn = top.objectOf(2)
  s.backFaces = 'marked'
  using framed = rendered(renderer()(host, s))
  assert.equal(framed.idAt(Math.floor(framed.width / 2), row), 2)
  assert.equal(framed.backFacePixels, 0)

  s.frameOn = ''
  using sheet = rendered(sheetRenderer()(host, s, 'front, top'))
  assert.ok(sheet.width === 2 * 96 && sheet.height === 64)
  assert.ok(sheet.tileAt(10, 10) === 'front' && sheet.tileAt(96 + 10, 10) === 'top')
  using again = settings(96, 64)
  using refused = again.useCameraOf(sheet)
  assert.equal(refused.message(), 'This result is a sheet of 2 views. Render one view to use its camera.')

  /* Ambient occlusion from a script: the radius it used, and no warning with a brighter sky. */
  s.view = 'front'
  s.environmentIntensity = 2
  s.ao.on = true
  s.ao.strength = 0.5
  assert.ok(s.ao.on && s.ao.strength === 0.5 && s.ao.radius === 0)
  using occluded = rendered(renderer()(host, s))
  assert.ok(occluded.aoRadius > 0)
  for (let i = 0; i < occluded.warningCount(); i++) assert.ok(!/Ambient occlusion/.test(occluded.warning(i)))
  s.ao.strength = 2
  using strong = renderer()(host, s)
  assert.ok(!strong.status.ok() && /from 0 to 1/.test(strong.status.message()))
  s.ao.on = false

  /* Stage 3b: the inspect preset, a face under the middle, and a line setting out of range. */
  using inspect = settings(96, 64)
  inspect.frameOn = top.objectOf(1)
  using preset = inspect.usePreset('inspect')
  assert.ok(preset.ok() && inspect.outline.on && inspect.faces && inspect.toneMap === 'plain')
  using inspected = rendered(renderer()(host, inspect))
  assert.ok(Array.from(inspected.passes()).includes('lines') && inspected.lightsFrom === 'inspection')
  assert.match(inspected.faceAt(48, 32), /\.faces\["[0-9a-f]{32}"\] : ubertopo\.Face$/)
  assert.equal(inspected.instanceAt(48, 32), '', 'a box is no copy')
  using unknown = inspect.usePreset('bright')
  assert.equal(unknown.message(), 'There is no preset "bright": use "inspect" or "studio".')
  inspect.outline.width = 20
  using wide = renderer()(host, inspect)
  assert.ok(!wide.status.ok() && /outline.width is 20/.test(wide.status.message()))

  /* Stage 5: 8 samples averaged, with the ids of one, and too many refused. */
  inspect.outline.width = 1
  inspect.accumulate = 8
  using smooth = rendered(renderer()(host, inspect))
  assert.ok(smooth.samples === 8 && inspected.samples === 1 && Array.from(smooth.passes()).includes('average'))
  assert.equal(smooth.idAt(48, 32), inspected.idAt(48, 32))
  inspect.accumulate = 5000
  using tooMany = renderer()(host, inspect)
  assert.ok(!tooMany.status.ok() && /accumulate is 5000/.test(tooMany.status.message()))

  /* The cut view: both boxes cut at y = 0.5, each face 1 × 1, and a wrong color source. */
  using cutting = settings(96, 64)
  cutting.view = 'front'
  using placed = cutting.cutAt('front', 0.5)
  assert.ok(placed.ok() && cutting.cut.on && cutting.cut.colorFrom === 'settings')
  assert.deepEqual(values(cutting.cut.normal), [0, -1, 0])
  using cut = rendered(renderer()(host, cutting))
  assert.deepEqual(Array.from(cut.cutAreas()), [1, 2].map((id) => `1 ${cut.objectOf(id)}`))
  assert.ok(cut.isCut(24, 32) && !cut.isCut(48, 32) && cut.idAt(24, 32) === 1 && cut.overlaps().length === 0)
  using notThere = cutting.cutAt('iso', 0)
  assert.match(notThere.message(), /front, back, left, right, top or bottom/)
  cutting.cut.colorFrom = 'mine'
  using colorless = renderer()(host, cutting)
  assert.ok(!colorless.status.ok() && /cut\.colorFrom is "mine"/.test(colorless.status.message()))

  s.view = 'side'
  using wrong = renderer()(host, s)
  assert.ok(!wrong.status.ok() && /front, back, left, right, top, bottom or iso/.test(wrong.status.message()))
})
