/**
 * Materials by name (docs/materials.md): an object type of a script names the materials of its triangles, and each part of an
 * object is drawn with the material that its name means there. FORGEDCC_RENDER_OUT keeps the picture of the two houses.
 */
import assert from 'node:assert/strict'
import {copyFileSync, mkdtempSync, rmSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {Ref, Session, type Context} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'
import {box, objectMaterials} from 'forgedcc-script'

import {gpu, hostOf, ok, open, rendered, renderer, settings, values, type RenderResult} from './support.ts'

type Point = readonly number[]
const plus = (a: Point, b: Point, times = 1) => a.map((x, i) => x + b[i] * times)
const times = (a: Point, k: number) => a.map((x) => x * k)

/** Triangles with a name for each, as a script would collect them. */
class Mesh {
  positions: number[] = []
  indices: number[] = []
  materials: number[] = []
  names: string[] = []

  triangle(name: string, ...corners: Point[]) {
    if (!this.names.includes(name)) this.names.push(name)
    for (const p of corners) {
      this.indices.push(this.positions.length / 3)
      this.positions.push(...p)
    }
    this.materials.push(this.names.indexOf(name))
  }
  /** A parallelogram at @p p that faces @p u × @p v. */
  quad(name: string, p: Point, u: Point, v: Point) {
    this.triangle(name, p, plus(p, u), plus(plus(p, u), v))
    this.triangle(name, p, plus(plus(p, u), v), plus(p, v))
  }
}

interface Shape {
  mesh: Mesh
  version: number
  at: number[]
  /** Called instead of giving the mesh's names. */
  names?: () => string[]
}

/** The type `named.shape`, in a kit, as the host is strict. Its shapes are by key, and saved as their key. */
class Shapes {
  byKey = new Map<number, Shape>()
  constructor(readonly ctx: Context) {
    cdcc.defineKit(ctx, {id: 'named'}, () =>
      cdcc.defineObjectType(ctx, {
        id: 'named.shape',
        transformType: 'core.transform.trs',
        read: (key) => [...this.byKey.get(key)!.at, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1],
        writeChannels: (key, channels) => void (this.byKey.get(key)!.at = channels.slice(0, 3)),
        save: (key) => new Uint8Array([key]),
        load: ([key]) => key,
        renderGeometry: {
          version: (key) => this.byKey.get(key)!.version,
          materialNames: (key) => {
            const shape = this.byKey.get(key)!
            return shape.names ? shape.names() : shape.mesh.names
          },
          fill: (key, sink) => {
            const {positions, indices, materials} = this.byKey.get(key)!.mesh
            sink.begin(positions.length / 3, indices.length)
            sink.writePositions(0, new Float32Array(positions))
            sink.writeIndices(0, new Uint32Array(indices))
            sink.writeMaterials(0, new Uint32Array(materials))
          },
        },
      })
    )
  }
  add(name: string, mesh: Mesh, at = [0, 0, 0]) {
    const key = this.byKey.size + 1
    this.byKey.set(key, {mesh, version: 1, at})
    const object = cdcc.newForeignObject(this.ctx, 'named.shape', key, name)
    cdcc.invoke(this.ctx, `core.scene.link(object="${object.text}")`)
    return object
  }
}

const made = (ctx: Context, call: string) => cdcc.invoke(ctx, call) as Record<string, Ref>
const color = (c: number[]) => `(${c.map((x) => x.toFixed(3)).join(', ')})`
const material = (ctx: Context, name: string, c: number[], more = '') =>
  made(ctx, `render.material.new(name='${name}' baseColor=${color(c)} ${more})`).material
const assign = (ctx: Context, target: Ref, m: Ref, name = '') =>
  cdcc.invoke(ctx, `render.material.assign(target='${target.text}' material='${m.text}' name='${name}')`)
const warnings = (r: RenderResult) => Array.from({length: r.warningCount()}, (_, i) => r.warning(i))
const blockOf = (ref: Ref | undefined) => ref?.text.split(' : ')[0]

/** Three unit squares beside each other that face the front, called left, middle and right. */
function strip() {
  const m = new Mesh()
  for (const [i, name] of ['left', 'middle', 'right'].entries()) m.quad(name, [i, 0, 0], [1, 0, 0], [0, 0, 1])
  return m
}

/** A pixel's color as the channel that is far above the other two; grey when there is none. */
function look(rgb: number) {
  const c = [rgb & 255, (rgb >> 8) & 255, (rgb >> 16) & 255]
  const most = Math.max(...c)
  const others = c.filter((x) => x < most / 2).length
  return others === 2 ? ['red', 'green', 'blue'][c.indexOf(most)] : 'grey'
}

test('names: each part has its material, and an assignment for a name changes one part', {skip: gpu}, () => {
  using session = open()
  const {ctx} = session
  const shapes = new Shapes(ctx)
  const object = shapes.add('Strip', strip())
  /** What the three squares look like, by where each pixel is. */
  const draw = () => {
    using s = settings(96, 96)
    s.view = 'front'
    s.depth = true
    using r = renderer()(hostOf(ctx), s)
    assert.ok(r.status.ok(), r.status.message())
    const seen = [new Set<string>(), new Set<string>(), new Set<string>()]
    for (let y = 0; y < r.height; y++) {
      for (let x = 0; x < r.width; x++) {
        if (r.idAt(x, y) === 0) continue
        const at = values(r.positionAt(x, y))[0]
        /* Skip the pixels that two squares share, or that a square shares with the background. */
        if (Math.abs(at - Math.round(at)) > 0.1 && r.idAt(x, y - 1) && r.idAt(x, y + 1)) seen[Math.floor(at)].add(look(r.colorAt(x, y)))
      }
    }
    return {parts: seen.map((s) => [...s].join(' and ')), warnings: warnings(r)}
  }

  const grey = draw()
  assert.deepEqual(grey.parts, ['grey', 'grey', 'grey'])
  assert.equal(grey.warnings.length, 3)
  assert.match(grey.warnings[0], /^No material for 'left', which 'Strip' uses, so it is drawn grey\. Make a material called 'left'/)

  for (const [name, c] of [['left', [0.8, 0, 0]], ['middle', [0, 0.8, 0]], ['right', [0, 0, 0.8]]] as const) material(ctx, name, [...c])
  assert.deepEqual(draw(), {parts: ['red', 'green', 'blue'], warnings: []})

  assign(ctx, object, material(ctx, 'Other', [0.8, 0, 0]), 'middle')
  assert.deepEqual(draw(), {parts: ['red', 'red', 'blue'], warnings: []})
  cdcc.undo(ctx)
  assert.deepEqual(draw(), {parts: ['red', 'green', 'blue'], warnings: []})

  /* Other names, at a new version. */
  const shape = shapes.byKey.get(1)!
  shape.mesh.names.reverse()
  shape.version++
  assert.deepEqual(draw(), {parts: ['blue', 'green', 'red'], warnings: []})

  /* A throw leaves the object out, and says why. */
  shape.names = () => {
    throw new Error('no names today')
  }
  shape.version++
  const failed = draw()
  assert.deepEqual(failed.parts, ['', '', ''])
  assert.equal(failed.warnings.length, 1)
  assert.match(failed.warnings[0], /^Object 'Strip' wasn't drawn: its renderGeometry\.materialNames failed: .*no names today/)
})

test('names: a cut object keeps the material of each face', {skip: gpu}, () => {
  using session = open()
  const {ctx} = session
  const cube = new Mesh()
  cube.quad('front', [0, 0, 0], [2, 0, 0], [0, 0, 2])
  cube.quad('side', [2, 0, 0], [0, 2, 0], [0, 0, 2])
  cube.quad('front', [2, 2, 0], [-2, 0, 0], [0, 0, 2])
  cube.quad('side', [0, 2, 0], [0, -2, 0], [0, 0, 2])
  cube.quad('top', [0, 0, 2], [2, 0, 0], [0, 2, 0])
  cube.quad('bottom', [0, 0, 0], [0, 2, 0], [2, 0, 0])
  new Shapes(ctx).add('Cube', cube)
  material(ctx, 'front', [0.8, 0, 0])
  material(ctx, 'side', [0, 0.8, 0])
  material(ctx, 'top', [0, 0, 0.8])
  material(ctx, 'bottom', [0, 0, 0.8])
  using s = settings(128, 128)
  s.lookFrom(7, -9, 6, 1, 1, 0.5)
  s.normals = true
  ok(s.cutAt('top', 1))
  using r = rendered(renderer()(hostOf(ctx), s))
  const seen = {front: new Set<string>(), side: new Set<string>()}
  let cut = 0
  for (let y = 1; y < r.height - 1; y++) {
    for (let x = 1; x < r.width - 1; x++) {
      /* Only where all neighbours are the same face, so that no pixel blends two. */
      const face = (dx: number, dy: number) =>
        r.idAt(x + dx, y + dy) === 0 ? 'none' : r.isCut(x + dx, y + dy) ? 'cut' : values(r.normalAt(x + dx, y + dy))[1] < -0.9 ? 'front' : 'side'
      const here = face(0, 0)
      cut += +(here === 'cut')
      if (here !== 'front' && here !== 'side') continue
      if ([[1, 0], [-1, 0], [0, 1], [0, -1]].every(([dx, dy]) => face(dx, dy) === here)) seen[here].add(look(r.colorAt(x, y)))
    }
  }
  assert.ok(cut > 200, `${cut} pixels of the cut face`)
  assert.deepEqual([[...seen.front], [...seen.side]], [['red'], ['green']])
})

test('objectMaterials: which material each name means, and which step said so', () => {
  using session = open()
  const {ctx} = session
  const shapes = new Shapes(ctx)
  const mesh = strip()
  mesh.names.push('left', '', 'unused') /* one again, an empty one, and one without triangles */
  const [a, b] = [shapes.add('A', mesh), shapes.add('B', mesh)]
  const plain = box(ctx, [1, 1, 1], {name: 'Plain'}).object!
  const said = (object: Ref) => objectMaterials(ctx, [object])[0].parts.map((p) => [p.name, blockOf(p.material), p.from, p.several])
  const none = (name: string) => [name, undefined, 'none', false]
  assert.deepEqual(said(a), ['left', 'middle', 'right', 'unused'].map(none))

  const left = material(ctx, 'left', [1, 0, 0])
  const twice = [material(ctx, 'middle', [0, 1, 0]), material(ctx, 'middle', [0, 1, 0])]
  const own = material(ctx, 'Own', [0, 0, 1])
  assign(ctx, a, own, 'right')
  assert.deepEqual(said(a), [
    ['left', blockOf(left), 'name', false],
    ['middle', undefined, 'none', true],
    ['right', blockOf(own), 'objectPair', false],
    none('unused'),
  ])
  assign(ctx, b, twice[1])
  assert.deepEqual(said(b), [
    ['left', blockOf(left), 'name', false],
    ['middle', blockOf(twice[1]), 'object', true],
    ['right', blockOf(twice[1]), 'object', false],
    ['unused', blockOf(twice[1]), 'object', false],
  ])

  /* Several at once; one without names, and one whose names fail. */
  shapes.byKey.get(2)!.names = () => {
    throw new Error('no names today')
  }
  const all = objectMaterials(ctx, [plain, b, a])
  assert.deepEqual([all[0], all[1].parts, all[2].parts.length], [{parts: []}, [], 4])
  assert.match(all[1].error!, /no names today/)
  assert.throws(() => objectMaterials(ctx, [left]), /isn't an object of the document/)
  shapes.byKey.get(2)!.names = () => {
    material(ctx, 'Made too late', [1, 1, 1])
    return []
  }
  const {parts, error} = objectMaterials(ctx, [b])[0]
  assert.deepEqual([parts, cdcc.get(ctx, 'materials.length')], [[], 4], 'the new material was refused')
  assert.match(error!, /renderGeometry|materialNames|command/i)
})

test('names: assignments are saved with the document', () => {
  using session = open()
  const {ctx} = session
  const shapes = new Shapes(ctx)
  const object = shapes.add('Strip', strip())
  material(ctx, 'left', [1, 0, 0])
  assign(ctx, object, material(ctx, 'Own', [0, 0, 1]), 'right')
  const {bytes, report} = cdcc.saveLibrary(ctx)
  assert.equal(report.issues.total, 0)

  const host = fd.newEmptyDocument() as Host
  using loaded = new Session(host, fd.context(host) as Context)
  const again = new Shapes(loaded.ctx)
  again.byKey = shapes.byKey
  cdcc.loadLibrary(loaded.ctx, bytes)
  ok(fd.useFirstScene(host))
  const [{parts}] = objectMaterials(loaded.ctx, [cdcc.get(loaded.ctx, 'scene.objects["Strip"]') as Ref])
  assert.deepEqual(parts.map((p) => [p.name, p.from]), [['left', 'name'], ['middle', 'none'], ['right', 'objectPair']])
})

/* ---- the picture ---- */

interface Opening {
  name: string
  from: [number, number]
  to: [number, number]
}

/** A wall at @p p with openings, each closed by a panel that lies a little behind the wall. */
function wall(m: Mesh, p: Point, along: Point, width: number, height: number, openings: Opening[]) {
  const up = [0, 0, 1]
  const out = [along[1], -along[0], 0]
  const depth = 0.15
  const at = (u: number, v: number, back = 0) => plus(plus(plus(p, along, u), up, v), out, -back)
  const cuts = (i: 0 | 1, end: number) => [...new Set([0, end, ...openings.flatMap((o) => [o.from[i], o.to[i]])])].sort((a, b) => a - b)
  const [us, vs] = [cuts(0, width), cuts(1, height)]
  for (let i = 0; i + 1 < us.length; i++) {
    for (let j = 0; j + 1 < vs.length; j++) {
      const [u, v] = [(us[i] + us[i + 1]) / 2, (vs[j] + vs[j + 1]) / 2]
      if (openings.some((o) => u > o.from[0] && u < o.to[0] && v > o.from[1] && v < o.to[1])) continue
      m.quad('walls', at(us[i], vs[j]), times(along, us[i + 1] - us[i]), times(up, vs[j + 1] - vs[j]))
    }
  }
  for (const {name, from: [u0, v0], to: [u1, v1]} of openings) {
    const [w, h, d] = [times(along, u1 - u0), times(up, v1 - v0), times(out, depth)]
    m.quad(name, at(u0, v0, depth), w, h)
    m.quad('walls', at(u0, v0, depth), d, w)
    m.quad('walls', at(u0, v1, depth), w, d)
    m.quad('walls', at(u0, v0, depth), h, d)
    m.quad('walls', at(u1, v0, depth), d, h)
  }
}

/** A house of 6 by 4 with a gabled roof: its parts are walls, roof, door and windows. */
function house() {
  const m = new Mesh()
  const [w, d, h, rise, over, thick] = [6, 4, 2.7, 1.8, 0.4, 0.18]
  const window = (u: number, v = 0.9): Opening => ({name: 'windows', from: [u, v], to: [u + 1.1, v + 1.2]})
  wall(m, [0, 0, 0], [1, 0, 0], w, h, [window(0.7), {name: 'door', from: [2.5, 0], to: [3.5, 2.1]}, window(4.2)])
  wall(m, [w, 0, 0], [0, 1, 0], d, h, [window(0.6), window(2.3)])
  wall(m, [w, d, 0], [-1, 0, 0], w, h, [window(1), window(3.9)])
  wall(m, [0, d, 0], [0, -1, 0], d, h, [])
  m.triangle('walls', [w, 0, h], [w, d, h], [w, d / 2, h + rise])
  m.triangle('walls', [0, d, h], [0, 0, h], [0, d / 2, h + rise])
  const slope = (2 * rise) / d
  const [run, up, eave, long] = [d / 2 + over, rise + over * slope, h - over * slope, w + 2 * over]
  for (const [p, along, inward] of [[[-over, -over, eave], 1, 1], [[w + over, d + over, eave], -1, -1]] as const) {
    const [u, v, t] = [[long * along, 0, 0], [0, run * inward, up], [0, 0, thick]]
    m.quad('roof', plus(p, t), u, v)
    m.quad('roof', p, v, u)
    m.quad('roof', p, u, t)
    m.quad('roof', plus(p, u), v, t)
    m.quad('roof', plus(p, v), times(v, -1), t)
  }
  return m
}

test('a house whose parts are painted by name, and one with another roof', {skip: gpu}, (t) => {
  using session = open()
  const {ctx} = session
  const shapes = new Shapes(ctx)
  const [first, second] = [shapes.add('House', house()), shapes.add('Other house', house(), [8.5, 0, 0])]
  material(ctx, 'walls', [0.78, 0.7, 0.56], 'roughness=0.9')
  material(ctx, 'roof', [0.5, 0.13, 0.06], 'roughness=0.7')
  material(ctx, 'door', [0.05, 0.22, 0.2], 'roughness=0.4')
  material(ctx, 'windows', [0.03, 0.05, 0.08], 'roughness=0.05')
  const slate = material(ctx, 'Slate', [0.1, 0.13, 0.19], 'roughness=0.5')
  assign(ctx, second, slate, 'roof')
  const ground = box(ctx, [60, 60, 1], {name: 'Ground', origin: [-22, -22, -1]}).object!
  assign(ctx, ground, material(ctx, 'Grass', [0.2, 0.27, 0.12], 'roughness=1.0'))
  const sun = made(ctx, "render.light.newObject(name='Sun' kind='sun' location=(-5.0, -10.0, 11.0))").object
  cdcc.invoke(ctx, `render.lookAt(object='${sun.text}' target=(5.0, 2.0, 0.0))`)
  made(ctx, "render.light.newObject(name='Sky' kind='environment')")
  const from = (o: Ref) => Object.fromEntries(objectMaterials(ctx, [o])[0].parts.map((p) => [p.name, p.from]))
  assert.deepEqual(from(first), {walls: 'name', windows: 'name', door: 'name', roof: 'name'})
  assert.deepEqual(from(second), {...from(first), roof: 'objectPair'})

  const dir = mkdtempSync(join(tmpdir(), 'forgedcc-houses-'))
  try {
    const keep = process.env.FORGEDCC_RENDER_OUT
    using s = settings(...((keep ? [1600, 900] : [480, 270]) as [number, number]))
    s.lookFrom(15.5, -14, 6.5, 7.4, 1.2, 1.7)
    s.accumulate = keep ? 64 : 1
    s.ao.on = true
    s.depth = true
    s.displayPath = join(dir, 'houses.png')
    using r = rendered(renderer()(hostOf(ctx), s))
    /* Above the walls, a pixel of a house is its roof: red on the first, more blue than red on the second. */
    const roofs = new Map<string, number[]>()
    const step = keep ? 8 : 2
    for (let y = 0; y < r.height; y += step) {
      for (let x = 0; x < r.width; x += step) {
        const id = r.idAt(x, y)
        if (id === 0 || values(r.positionAt(x, y))[2] < 3.6) continue
        const [sum, c] = [roofs.get(r.objectOf(id)) ?? [0, 0], r.colorAt(x, y)]
        roofs.set(r.objectOf(id), [sum[0] + (c & 255), sum[1] + ((c >> 16) & 255)])
      }
    }
    const [red, blue] = [roofs.get(first.text)!, roofs.get(second.text)!]
    assert.ok(red[0] > 1.5 * red[1] && blue[1] > blue[0], JSON.stringify([red, blue]))
    if (keep) copyFileSync(s.displayPath, join(keep, 'house-materials.png'))
    t.diagnostic(`${r.totalMs.toFixed(1)} ms; adapter ${r.adapter}`)
  } finally {
    rmSync(dir, {recursive: true, force: true})
  }
})
