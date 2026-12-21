/**
 * C4b stage 3 (docs/plans/2026-12-20-c4b-image-textures.md): an image texture by script. A brick house made of cubes, its
 * material a network whose Image Texture node reads a PNG this test writes, by a path relative to the settings'
 * imageFolder. Without the folder it is magenta with a warning; with it the image is uploaded once, and an unchanged
 * render uploads nothing. Pointing the node at another image compiles nothing.
 */
import assert from 'node:assert/strict'
import {copyFileSync, mkdtempSync, rmSync, writeFileSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'
import {test} from 'node:test'
import {crc32, deflateSync} from 'node:zlib'

import * as cdcc from 'coredcc-script'

import {gpu, hostOf, ok, open, renderer, rendered, settings, type RenderResult} from './support.ts'
import * as fd from 'coredcc-gen/forgedcc/functions'

/** An 8-bit RGB PNG of @p rgb, rows from the top. */
const png = (width: number, height: number, rgb: Uint8Array) => {
  const chunk = (type: string, data: Buffer) => {
    const out = Buffer.alloc(12 + data.length)
    out.writeUInt32BE(data.length, 0)
    out.write(type, 4, 'latin1')
    data.copy(out, 8)
    out.writeUInt32BE(crc32(out.subarray(4, 8 + data.length)), 8 + data.length)
    return out
  }
  const head = Buffer.alloc(13)
  head.writeUInt32BE(width, 0)
  head.writeUInt32BE(height, 4)
  head.set([8, 2, 0, 0, 0], 8)
  const raw = Buffer.alloc((width * 3 + 1) * height)
  for (let y = 0; y < height; y++) raw.set(rgb.subarray(y * width * 3, (y + 1) * width * 3), y * (width * 3 + 1) + 1)
  const signature = Buffer.from([137, 80, 78, 71, 13, 10, 26, 10])
  return Buffer.concat([signature, chunk('IHDR', head), chunk('IDAT', deflateSync(raw)), chunk('IEND', Buffer.alloc(0))])
}

/* A small hash of integers, 0 to 1. */
const hash = (...v: number[]) => {
  let h = 2166136261
  for (const x of v) h = Math.imul(h ^ (x | 0), 16777619)
  return ((h >>> 0) % 10007) / 10006
}

/**
 * One unit of brick wall: 8 courses of bricks 64 pixels long, each course moved half a brick, with mortar between. It
 * repeats both ways. @p tint scales the bricks' red, so a second image differs.
 */
const bricks = (tint = 1) => {
  const size = 256
  const course = size / 8
  const length = 64
  const mortar = 3
  const rgb = new Uint8Array(size * size * 3)
  for (let y = 0; y < size; y++) {
    const row = Math.floor(y / course)
    for (let x = 0; x < size; x++) {
      const along = (x + (row % 2) * (length / 2)) % size
      const brick = Math.floor(along / length)
      const inMortar = y % course < mortar || along % length < mortar
      const grain = hash(x, y) * 0.12 - 0.06
      const shade = hash(row, brick) * 0.35 + 0.8 + grain
      const c = inMortar ? [188, 182, 170].map((v) => v * (1 + grain)) : [158 * tint, 62, 44].map((v) => v * shade)
      rgb.set(c.map((v) => Math.max(0, Math.min(255, Math.round(v)))), (y * size + x) * 3)
    }
  }
  return png(size, size, rgb)
}

/**
 * Gives @p materialName a network: Geometry's world Position and Normal into a Box image, into Base Color. Returns the
 * image node's path.
 */
const imageNetwork = (ctx: cdcc.Context, material: cdcc.Ref, materialName: string) => {
  cdcc.invoke(ctx, `render.material.newNetwork(material='${material.text}')`)
  const net = `materials["${materialName}"].network`
  const count = cdcc.get(ctx, `${net}.nodes.length`) as number
  const types = Array.from({length: count}, (_, i) => ({
    id: Number(cdcc.get(ctx, `${net}.nodes[${i}].id`)),
    type: cdcc.get(ctx, `${net}.nodes[${i}].type`) as string,
  }))
  const principled = types.find((n) => n.type === 'render.shader.principled')!.id
  const geometry = cdcc.addGraphNode(ctx, net, 'render.shader.geometry', -600, 0)
  const image = cdcc.addGraphNode(ctx, net, 'render.shader.imageTexture', -300, 0)
  cdcc.addGraphLink(ctx, net, geometry, 'position', image, 'vector')
  cdcc.addGraphLink(ctx, net, geometry, 'normal', image, 'normal')
  cdcc.addGraphLink(ctx, net, image, 'color', principled, 'baseColor')
  assert.deepEqual(cdcc.graphDiagnostics(ctx, net), [])
  return `${net}.nodes[#${image}]`
}

/* How many pixels differ between two renders. */
const differing = (a: RenderResult, b: RenderResult) => {
  let n = 0
  for (let y = 0; y < a.height; y++) for (let x = 0; x < a.width; x++) if (a.colorAt(x, y) !== b.colorAt(x, y)) n++
  return n
}

test('render: a brick house by script, its image by a path relative to imageFolder', {skip: gpu}, (t) => {
  using session = open()
  const ctx = session.ctx
  const host = hostOf(ctx)
  const made = (invocation: string) => cdcc.invoke(ctx, invocation) as Record<string, cdcc.Ref>
  const material = (name: string, color: number[]) => {
    const m = made(`render.material.new(name='${name}' baseColor=(${color.map((c) => c.toFixed(3)).join(', ')}))`)
    return m.material
  }
  let objects = 0
  const box = (name: string, size: number, x: number, y: number, z: number, to: cdcc.Ref) => {
    ok(fd.addBoxAt(host, name, size, x, y, z))
    const object = cdcc.get(ctx, `scene.objects[${objects++}]`) as cdcc.Ref
    cdcc.invoke(ctx, `render.material.assign(target='${object.text}' material='${to.text}')`)
  }

  /* The house: walls of unit cubes, 4 by 3 and 2 high, then a door, windows and a chimney. */
  const brick = material('Brick', [0.5, 0.2, 0.15])
  const glass = material('Glass', [0.05, 0.08, 0.12])
  const wood = material('Wood', [0.25, 0.14, 0.08])
  const ground = material('Ground', [0.28, 0.32, 0.22])
  box('Ground', 24, -10, -10, -24, ground)
  for (let z = 0; z < 2; z++) {
    for (let y = 0; y < 3; y++) for (let x = 0; x < 4; x++) box(`Wall ${x} ${y} ${z}`, 1, x, y, z, brick)
  }
  box('Door', 0.45, 1.775, -0.4, 0, wood)
  box('Door top', 0.45, 1.775, -0.4, 0.45, wood)
  for (const [x, z] of [[0.3, 0.45], [3.3, 0.45], [0.3, 1.35], [1.8, 1.35], [3.3, 1.35]]) {
    box(`Window ${x} ${z}`, 0.4, x, -0.37, z, glass)
  }
  box('Chimney', 0.5, 2.9, 1.9, 2, brick)
  box('Chimney top', 0.5, 2.9, 1.9, 2.5, brick)

  const sun = made("render.light.newObject(name='Sun' kind='sun' location=(-3.0, -5.0, 6.0))").object
  cdcc.invoke(ctx, `render.lookAt(object='${sun.text}' target=(2.0, 1.5, 0.0))`)
  made("render.light.newObject(name='Sky' kind='environment')")
  const cam = made("render.camera.newObject(name='Cam' location=(-2.6, -5.2, 3.4))").object
  cdcc.invoke(ctx, `render.lookAt(object='${cam.text}' target=(2.0, 1.5, 0.9))`)

  const at = imageNetwork(ctx, brick, 'Brick')
  cdcc.set(ctx, `${at}.params.blend`, 0.1)

  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-image-'))
  writeFileSync(join(dir, 'bricks.png'), bricks())
  writeFileSync(join(dir, 'red bricks.png'), bricks(1.5))
  const opened = made("render.image.open(path='bricks.png' name='Bricks' colorSpace='srgb')").image
  cdcc.set(ctx, `${at}.params.image`, opened)

  using s = settings(768, 512)
  s.cameraFrom = 'scene'
  s.ids = false

  /* No folder: the relative path is refused, with a warning, and the bricks are magenta. */
  using lost = renderer()(host, s)
  assert.ok(lost.status.ok(), lost.status.message())
  const warnings = Array.from({length: lost.warningCount()}, (_, i) => lost.warning(i))
  assert.equal(warnings.length, 1, JSON.stringify(warnings))
  assert.match(warnings[0], /bricks\.png.*no image folder was given/)
  assert.equal(lost.imagesUploaded, 0)

  s.imageFolder = dir
  s.displayPath = join(dir, 'house.png')
  using first = rendered(renderer()(host, s))
  assert.equal(first.imagesUploaded, 1)
  assert.deepEqual([first.programsFailed, first.programsPending], [0, 0])
  assert.ok(differing(lost, first) > 20000, 'the bricks replace the magenta')
  const keep = process.env.FORGEDCC_RENDER_OUT
  if (keep) copyFileSync(s.displayPath, join(keep, 'render-bricks.png'))

  using same = rendered(renderer()(host, s))
  assert.deepEqual([same.imagesUploaded, same.programsCompiled, same.bytesUploaded], [0, 0, 0])
  assert.equal(differing(first, same), 0)

  /* Another image: the node's values change, its program doesn't. */
  const red = made("render.image.open(path='red bricks.png' name='Red Bricks' colorSpace='srgb')").image
  cdcc.set(ctx, `${at}.params.image`, red)
  using redder = rendered(renderer()(host, s))
  assert.equal(redder.imagesUploaded, 1)
  assert.equal(redder.programsCompiled, 0)
  assert.deepEqual([redder.networksRefilled, redder.networksCompiled], [1, 0])
  assert.ok(differing(first, redder) > 20000, 'the redder bricks show')
  t.diagnostic(
    `first ${first.totalMs.toFixed(1)} ms (compile ${first.compileMs.toFixed(1)}); unchanged ${same.totalMs.toFixed(1)} ` +
      `ms; another image ${redder.totalMs.toFixed(1)} ms; adapter ${first.adapter}`,
  )
  rmSync(dir, {recursive: true, force: true})
})

/**
 * Two documents on one renderer. The first's texture is let go of while the second renders, and then the file they share
 * changes through the second. The first then draws the new file, with no error: its old group named a texture that is
 * gone, and textures are known by generations that are never reused.
 */
test('render: two documents share an image file; one is let go of, then changed, by the other', {skip: gpu}, () => {
  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-image-'))
  writeFileSync(join(dir, 'bricks.png'), bricks())
  writeFileSync(join(dir, 'other.png'), bricks(0.5))
  const document = (session: ReturnType<typeof open>, file: string) => {
    const ctx = session.ctx
    const host = hostOf(ctx)
    ok(fd.addBoxAt(host, 'Wall', 1, 0, 0, 0))
    const m = (cdcc.invoke(ctx, "render.material.new(name='Brick')") as Record<string, cdcc.Ref>).material
    const object = cdcc.get(ctx, 'scene.objects[0]') as cdcc.Ref
    cdcc.invoke(ctx, `render.material.assign(target='${object.text}' material='${m.text}')`)
    const at = imageNetwork(ctx, m, 'Brick')
    const image = (cdcc.invoke(ctx, `render.image.open(path='${file}' name='Bricks')`) as Record<string, cdcc.Ref>).image
    cdcc.set(ctx, `${at}.params.image`, image)
    return {host, at}
  }
  using a = open()
  using b = open()
  const first = document(a, 'bricks.png').host
  const {host: second, at: secondImage} = document(b, 'other.png')
  using s = settings(128, 128)
  s.ids = false
  s.imageFolder = dir
  using before = rendered(renderer()(first, s))
  assert.equal(before.imagesUploaded, 1)
  /* Calls that don't use bricks.png: past the 8 a texture is kept unused. */
  for (let i = 0; i < 9; i++) rendered(renderer()(second, s))[Symbol.dispose]()
  using again = rendered(renderer()(first, s))
  assert.equal(again.imagesUploaded, 1, 'let go of, so uploaded again')
  assert.equal(differing(before, again), 0)

  /* bricks.png changes, and the second document is the first to read it again. */
  writeFileSync(join(dir, 'bricks.png'), bricks(1.8))
  const point = (cdcc.invoke(b.ctx, "render.image.open(path='bricks.png' name='Changed')") as Record<string, cdcc.Ref>)
    .image
  cdcc.set(b.ctx, `${secondImage}.params.image`, point)
  using seen = rendered(renderer()(second, s))
  assert.equal(seen.imagesUploaded, 1)
  using after = rendered(renderer()(first, s))
  assert.equal(after.imagesUploaded, 0, 'the second read it already')
  assert.ok(differing(before, after) > 1000, 'the first draws the changed file')
  rmSync(dir, {recursive: true, force: true})
})
