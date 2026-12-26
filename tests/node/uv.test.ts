/**
 * C4b stage 4b (docs/plans/2026-12-20-c4b-image-textures.md): a model unwrapped by script, and an image read through its
 * UVs. The image holds its own coordinates, so a picture of the model says which UV each pixel has. On every face, how
 * far apart two pixels' UVs are must agree with how far apart their points are, by the density the command reports.
 */
import assert from 'node:assert/strict'
import {copyFileSync, mkdtempSync, rmSync, writeFileSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'

import {png} from './png.ts'
import {gpu, hostOf, ok, open, renderer, rendered, settings, values, type RenderResult} from './support.ts'
import * as fd from 'coredcc-gen/forgedcc/functions'

type Made = Record<string, cdcc.Ref>

/** Red is u, green is v (from the bottom), and blue is 1 everywhere. */
const coordinates = (size: number) => {
  const rgb = new Uint8Array(size * size * 3)
  for (let y = 0; y < size; y++) {
    for (let x = 0; x < size; x++) {
      const at = [(x + 0.5) / size, 1 - (y + 0.5) / size, 1]
      rgb.set(at.map((v) => Math.round(v * 255)), (y * size + x) * 3)
    }
  }
  return png(size, size, rgb)
}

/** Digits and letters, 3 by 5, a row in each octal digit. */
const glyphs: Record<string, number[]> = {
  '1': [2, 6, 2, 2, 7], '2': [7, 1, 7, 4, 7], '3': [7, 1, 7, 1, 7], '4': [5, 5, 7, 1, 1], '5': [7, 4, 7, 1, 7],
  '6': [7, 4, 7, 5, 7], '7': [7, 1, 1, 1, 1], '8': [7, 5, 7, 5, 7], A: [7, 5, 7, 5, 5], B: [6, 5, 6, 5, 6],
  C: [7, 4, 4, 4, 7], D: [6, 5, 5, 5, 6], E: [7, 4, 6, 4, 7], F: [7, 4, 6, 4, 4], G: [7, 4, 5, 5, 7], H: [5, 5, 7, 5, 5],
}

/** A test grid: 8 by 8 squares, each with its name, colored by where it is. */
const grid = (size: number) => {
  const rgb = new Uint8Array(size * size * 3)
  const cell = size / 8
  const dot = Math.floor(cell / 12)
  for (let y = 0; y < size; y++) {
    for (let x = 0; x < size; x++) {
      const [cx, cy] = [Math.floor(x / cell), Math.floor(y / cell)]
      const [px, py] = [Math.floor((x % cell) / dot) - 2, Math.floor((y % cell) / dot) - 3]
      const name = ['ABCDEFGH'[cx], String(8 - cy)]
      const glyph = px >= 0 && px < 3 ? 0 : px >= 4 && px < 7 ? 1 : -1
      const inked = glyph >= 0 && py >= 0 && py < 5 && (glyphs[name[glyph]][py] >> (2 - (px - glyph * 4))) & 1
      const light = (cx + cy) % 2 ? 1 : 0.72
      const color = [70 + 22 * cx, 200 - 14 * cx, 70 + 22 * cy].map((v) => v * light)
      rgb.set((inked ? [20, 20, 24] : color).map(Math.round), (y * size + x) * 3)
    }
  }
  return png(size, size, rgb)
}

/** Adds a solid at x: @p faces are loops of corner numbers, counter-clockwise from outside. */
const solid = (host: ReturnType<typeof hostOf>, name: string, x: number, corners: number[][], faces: number[][]) =>
  ok(fd.addSolid(host, name, corners.flat(), faces.flat(), faces.map((f) => f.length), x, 0, 0))

/** A block 1 by 1 by 1 whose top is @p s as wide, with its slopes on four sides. */
const plinth = (s: number): [number[][], number[][]] => {
  const [lo, hi] = [(1 - s) / 2, (1 + s) / 2]
  const ring = (a: number, b: number, z: number) => [[a, a, z], [b, a, z], [b, b, z], [a, b, z]]
  const sides = [0, 1, 2, 3].map((i) => [i, (i + 1) % 4, 4 + ((i + 1) % 4), 4 + i])
  return [[...ring(0, 1, 0), ...ring(lo, hi, 1)], [[3, 2, 1, 0], [4, 5, 6, 7], ...sides]]
}

/** @p outline in x and z, counter-clockwise seen from the front (-y), carried @p depth back. */
const prism = (outline: number[][], depth: number): [number[][], number[][]] => {
  const n = outline.length
  const corners = [0, depth].flatMap((y) => outline.map(([x, z]) => [x, y, z]))
  const front = outline.map((_, i) => i)
  const sides = front.map((i) => [(i + 1) % n, i, n + i, n + ((i + 1) % n)])
  return [corners, [front, front.map((i) => 2 * n - 1 - i), ...sides]]
}

/** A material whose image is read through the UV set @p set, into Principled's input @p input. Returns the image's path. */
const uvMaterial = (ctx: cdcc.Context, name: string, set: string, input: string) => {
  const {material} = cdcc.invoke(ctx, `render.material.new(name='${name}' baseColor=(0.0, 0.0, 0.0))`) as Made
  cdcc.invoke(ctx, `render.material.newNetwork(material='${material.text}')`)
  const net = `materials["${name}"].network`
  const count = cdcc.get(ctx, `${net}.nodes.length`) as number
  const ids = Array.from({length: count}, (_, i) => i).filter(
    (i) => cdcc.get(ctx, `${net}.nodes[${i}].type`) === 'render.shader.principled'
  )
  const principled = Number(cdcc.get(ctx, `${net}.nodes[${ids[0]}].id`))
  const uvMap = cdcc.addGraphNode(ctx, net, 'render.shader.uvMap', -600, 0)
  const image = cdcc.addGraphNode(ctx, net, 'render.shader.imageTexture', -300, 0)
  cdcc.set(ctx, `${net}.nodes[#${uvMap}].params.set`, set)
  cdcc.addGraphLink(ctx, net, uvMap, 'uv', image, 'vector')
  cdcc.addGraphLink(ctx, net, image, 'color', principled, input)
  cdcc.set(ctx, `${net}.nodes[#${image}].params.projection`, 'FLAT')
  assert.deepEqual(cdcc.graphDiagnostics(ctx, net), [])
  return {material, image: `${net}.nodes[#${image}]`, principled: `${net}.nodes[#${principled}]`, uvMap: `${net}.nodes[#${uvMap}]`}
}

const warningsOf = (r: RenderResult) => Array.from({length: r.warningCount()}, (_, i) => r.warning(i))

/* A pixel's UV: the picture is `plain`, so its bytes are sRGB of the image's values times one factor, which blue holds. */
const uvOf = (color: number) => {
  const linear = [0, 8, 16].map((shift) => {
    const v = ((color >>> shift) & 255) / 255
    return v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4
  })
  return [linear[0] / linear[2], linear[1] / linear[2]]
}

interface Pixel {
  uv: number[]
  p: number[]
  n: number[]
}

/* Twice the area of the first pixel's largest triangle with two others: in the UVs, and on the face seen from outside. */
const widest = (pixels: Pixel[]) => {
  const best = {uv: 0, surface: 0}
  const o = pixels[0]
  const from = (q: number[], at: number[]) => q.map((v, i) => v - at[i])
  for (let i = 1; i < pixels.length; i += 5) {
    for (let j = i + 1; j < pixels.length; j += 5) {
      const [a, b] = [from(pixels[i].p, o.p), from(pixels[j].p, o.p)]
      const cross = [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
      const surface = cross[0] * o.n[0] + cross[1] * o.n[1] + cross[2] * o.n[2]
      if (Math.abs(surface) <= Math.abs(best.surface)) continue
      const [d, e] = [from(pixels[i].uv, o.uv), from(pixels[j].uv, o.uv)]
      best.surface = surface
      best.uv = d[0] * e[1] - d[1] * e[0]
    }
  }
  return best
}

test('render: a model unwrapped by script; its image follows the UVs, and undo takes them back', {skip: gpu}, (t) => {
  using session = open()
  const ctx = session.ctx
  const host = hostOf(ctx)
  solid(host, 'Plinth', 0, ...plinth(0.6))
  const object = cdcc.get(ctx, 'scene.objects[0]') as cdcc.Ref
  const block = cdcc.get(ctx, 'scene.objects[0].data') as cdcc.Ref
  const {material, image, principled} = uvMaterial(ctx, 'Coordinates', 'UVMap', 'emission')
  cdcc.invoke(ctx, `render.material.assign(target='${object.text}' material='${material.text}')`)
  /* So bright, at an exposure so dark, that no light in the scene shows: 1 in the image is 0.8 in the picture. The scene needs a
   * light of its own for that: without one, a render uses default lights that go by the exposure, and the material reflects them. */
  cdcc.invoke(ctx, "render.light.newObject(name='Sun' kind='sun')")
  const ev100 = 30
  cdcc.set(ctx, `${principled}.inputs.emissionStrength`, 0.8 * 1.2 * 2 ** ev100)

  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-uv-'))
  writeFileSync(join(dir, 'coordinates.png'), coordinates(256))
  const opened = (cdcc.invoke(ctx, "render.image.open(path='coordinates.png' colorSpace='linear')") as Made).image
  cdcc.set(ctx, `${image}.params.image`, opened)
  using s = settings(320, 320)
  s.imageFolder = dir
  s.toneMap = 'plain'
  s.ev100 = ev100
  s.faces = true
  s.depth = true
  s.normals = true

  /* No UVs yet: a warning names the set, and every pixel reads (0, 0). */
  using before = renderer()(host, s)
  assert.ok(before.status.ok(), before.status.message())
  assert.equal(warningsOf(before).length, 1, JSON.stringify(warningsOf(before)))
  assert.match(warningsOf(before)[0], /UVMap/)

  /* At this angle each side of the plinth is a chart of its own, laid flat without stretching. */
  const resolution = 1024
  const unwrap = `ubertopo.complex.unwrap(block='${block.text}' layout='UVMap' resolution=${resolution} padding=16.0 maxAngle=0.5)`
  const report = cdcc.invoke(ctx, unwrap) as Record<string, number | boolean>
  assert.deepEqual(
    [report.created, report.charts, report.faces, report.excluded, report.failed, report.unplaced, report.pageCount].map(Number),
    [1, 6, 6, 0, 0, 0, 1],
    JSON.stringify(report)
  )
  using after = rendered(renderer()(host, s))
  assert.equal(after.programsCompiled, 0, 'the UVs are new, the program is not')

  /* Pixels by face, away from the faces' edges, where a pixel mixes two of them. */
  const faces = new Map<string, Pixel[]>()
  const blues = new Set<number>()
  for (let y = 4; y < after.height - 4; y += 4) {
    for (let x = 4; x < after.width - 4; x += 4) {
      const face = after.faceAt(x, y)
      if (!face || [[-2, 0], [2, 0], [0, -2], [0, 2]].some(([i, j]) => after.faceAt(x + i, y + j) !== face)) continue
      const uv = uvOf(after.colorAt(x, y))
      blues.add((after.colorAt(x, y) >>> 16) & 255)
      assert.ok(uv.every((v) => v > 0 && v < 1.01), `UVs lie on the one page: ${uv}`)
      if (!faces.has(face)) faces.set(face, [])
      faces.get(face)!.push({uv, p: values(after.positionAt(x, y)), n: values(after.normalAt(x, y))})
    }
  }
  assert.ok(faces.size >= 3, `three faces show: ${[...faces.keys()]}`)
  assert.deepEqual([...blues], [231], 'blue is 0.8 everywhere, as sRGB: no other light shows')
  const perUnit = Number(report.texelDensity) / resolution
  const between = (a: number[], b: number[]) => Math.hypot(...a.map((v, i) => v - b[i]))
  let [pairs, worst, longest, turned] = [0, 0, 0, 0]
  for (const [face, pixels] of faces) {
    /* Seen from outside, the image isn't mirrored: a triangle of pixels turns the same way in the UVs. */
    const turn = widest(pixels)
    t.diagnostic(`${face}: ${pixels.length} pixels, turn ${turn.uv.toFixed(4)} in the UVs, ${turn.surface.toFixed(4)} on the face`)
    if (Math.abs(turn.surface) * perUnit ** 2 > 0.001) {
      assert.equal(Math.sign(turn.uv), Math.sign(turn.surface), `${face} is mirrored`)
      turned++
    }
    for (let i = 0; i < pixels.length; i += 3) {
      for (let j = i + 1; j < pixels.length; j += 7) {
        const wanted = between(pixels[i].p, pixels[j].p) * perUnit
        worst = Math.max(worst, Math.abs(between(pixels[i].uv, pixels[j].uv) - wanted))
        longest = Math.max(longest, wanted)
        pairs++
      }
    }
  }
  t.diagnostic(`${faces.size} faces, ${pairs} pairs of pixels up to ${longest.toFixed(3)} apart, worst ${worst.toFixed(4)}`)
  assert.ok(turned >= 2, `faces whose turn was checked: ${turned}`)
  assert.ok(pairs > 1000 && longest > 0.2, 'enough to compare')
  assert.ok(worst < 0.015, `UVs are as far apart as the points, by the density: worst ${worst}`)

  /* One undo step, in both directions. */
  cdcc.undo(ctx)
  using undone = renderer()(host, s)
  assert.deepEqual(warningsOf(undone), warningsOf(before))
  cdcc.redo(ctx)
  using redone = rendered(renderer()(host, s))
  let differing = 0
  for (let y = 0; y < after.height; y++) {
    for (let x = 0; x < after.width; x++) if (after.colorAt(x, y) !== redone.colorAt(x, y)) differing++
  }
  assert.equal(differing, 0)
  rmSync(dir, {recursive: true, force: true})
})

test('render: three shapes unwrapped by script, with a test grid', {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  const host = hostOf(ctx)
  const {material, image} = uvMaterial(ctx, 'Grid', 'UVMap', 'baseColor')
  const house = [[0, 0], [1.2, 0], [1.2, 0.8], [0.6, 1.3], [0, 0.8]]
  const steps = [[0, 0], [1.2, 0], [1.2, 1.05], [0.8, 1.05], [0.8, 0.7], [0.4, 0.7], [0.4, 0.35], [0, 0.35]]
  const shapes: [string, number, [number[][], number[][]]][] = [
    ['House', 0, prism(house, 1.2)],
    ['Plinth', 1.75, plinth(0.5)],
    ['Steps', 3.3, prism(steps, 1.1)],
  ]
  shapes.forEach(([name, x, shape], i) => {
    solid(host, name, x, ...shape)
    const object = cdcc.get(ctx, `scene.objects[${i}]`) as cdcc.Ref
    cdcc.invoke(ctx, `render.material.assign(target='${object.text}' material='${material.text}')`)
    const block = cdcc.get(ctx, `scene.objects[${i}].data`) as cdcc.Ref
    const report = cdcc.invoke(ctx, `ubertopo.complex.unwrap(block='${block.text}' layout='UVMap' resolution=1024)`) as Record<string, number>
    /* By the command's defaults, flat charts merge only into flat ones: the house keeps 4, where it had 2 stretched ones. */
    assert.equal(report.faces, shape[1].length, JSON.stringify(report))
    if (name === 'House') assert.equal(report.charts, 4, JSON.stringify(report))
  })
  const {object: sun} = cdcc.invoke(ctx, "render.light.newObject(name='Sun' kind='sun' location=(-2.0, -5.0, 6.0))") as Made
  cdcc.invoke(ctx, `render.lookAt(object='${sun.text}' target=(2.0, 0.5, 0.0))`)
  cdcc.invoke(ctx, "render.light.newObject(name='Sky' kind='environment')")
  const {object: cam} = cdcc.invoke(ctx, "render.camera.newObject(name='Cam' location=(0.9, -3.4, 2.6))") as Made
  cdcc.invoke(ctx, `render.lookAt(object='${cam.text}' target=(2.1, 0.5, 0.35))`)

  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-uv-'))
  writeFileSync(join(dir, 'grid.png'), grid(1024))
  const opened = (cdcc.invoke(ctx, "render.image.open(path='grid.png' colorSpace='srgb')") as Made).image
  cdcc.set(ctx, `${image}.params.image`, opened)
  using s = settings(960, 540)
  s.cameraFrom = 'scene'
  s.imageFolder = dir
  s.displayPath = join(dir, 'unwrapped.png')
  using r = rendered(renderer()(host, s))
  assert.deepEqual([r.imagesUploaded, r.programsFailed], [1, 0])
  const colors = new Set<number>()
  for (let y = 0; y < r.height; y += 3) for (let x = 0; x < r.width; x += 3) if (r.idAt(x, y)) colors.add(r.colorAt(x, y))
  assert.ok(colors.size > 500, `the grid shows: ${colors.size} colors`)
  const keep = process.env.FORGEDCC_RENDER_OUT
  if (keep) copyFileSync(s.displayPath, join(keep, 'render-unwrapped.png'))
  rmSync(dir, {recursive: true, force: true})
})

test('render: an empty UV Map reads the active UV set, which a script sets with undo', {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  const host = hostOf(ctx)
  solid(host, 'Plinth', 0, ...plinth(0.6))
  const object = cdcc.get(ctx, 'scene.objects[0]') as cdcc.Ref
  const block = cdcc.get(ctx, 'scene.objects[0].data') as cdcc.Ref
  const {material, image, uvMap} = uvMaterial(ctx, 'Coordinates', 'UVMap', 'baseColor')
  cdcc.invoke(ctx, `render.material.assign(target='${object.text}' material='${material.text}')`)
  /* Packed with other gaps, so that the two sets differ where the camera looks. */
  /* The first unwrap makes its set active; the second leaves that as it is. */
  const active = 'scene.objects[0].data.activeAttributes.uvSet'
  for (const [layout, padding, made] of [['UVMap', 4, true], ['Other', 160, false]] as const) {
    const report = cdcc.invoke(ctx, `ubertopo.complex.unwrap(block='${block.text}' layout='${layout}' resolution=1024 padding=${padding}.0)`)
    assert.equal(Boolean((report as Record<string, unknown>).madeActive), made, JSON.stringify(report))
  }
  assert.equal(cdcc.get(ctx, active), 'UVMap')
  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-uv-'))
  try {
    writeFileSync(join(dir, 'coordinates.png'), coordinates(256))
    const opened = (cdcc.invoke(ctx, "render.image.open(path='coordinates.png' colorSpace='linear')") as Made).image
    cdcc.set(ctx, `${image}.params.image`, opened)
    using s = settings(160, 160)
    s.imageFolder = dir
    const draw = () => rendered(renderer()(host, s))
    const differing = (a: RenderResult, b: RenderResult) => {
      let n = 0
      for (let y = 0; y < a.height; y++) for (let x = 0; x < a.width; x++) if (a.colorAt(x, y) !== b.colorAt(x, y)) n++
      return n
    }
    using named = draw()
    cdcc.set(ctx, `${uvMap}.params.set`, 'Other')
    using other = draw()
    assert.ok(differing(named, other) > 100, 'the two sets draw differently')

    /* Empty, with no set active: one color and a warning. */
    cdcc.set(ctx, `${uvMap}.params.set`, '')
    cdcc.set(ctx, active, '')
    using none = renderer()(host, s)
    assert.ok(none.status.ok(), none.status.message())
    assert.match(warningsOf(none).join('\n'), /has no active UV set/)

    /* Active UVMap: UVMap's picture, with nothing compiled. */
    cdcc.set(ctx, active, 'UVMap')
    using byActive = draw()
    assert.deepEqual([differing(byActive, named), byActive.programsCompiled, byActive.meshesBuilt], [0, 0, 1])
    cdcc.set(ctx, active, 'Other')
    using byOther = draw()
    assert.deepEqual([differing(byOther, other), byOther.programsCompiled], [0, 0])
    cdcc.undo(ctx)
    using undone = draw()
    assert.equal(differing(undone, named), 0)
    assert.equal(cdcc.get(ctx, active), 'UVMap')
  } finally {
    rmSync(dir, {recursive: true, force: true})
  }
})
