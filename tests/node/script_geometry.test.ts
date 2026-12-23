/**
 * Script objects' own geometry (docs/plans/2026-12-22-script-object-geometry.md): an object type defined by a script,
 * whose `renderGeometry` gives a tetrahedron, drawn by forgedcc's renderer. Its errors skip that object only; a render
 * or an edit of the document from inside its slots is refused.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import type {Context, GeometrySink} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'

import {gpu, hostOf, ok, open, renderer, settings, type RenderResult} from './support.ts'

/* One tetrahedron, corner at the origin, a unit along each axis; its triangles face out. */
const positions = new Float32Array([0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1])
const indices = new Uint32Array([0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3])

/** The script's side: its objects, by key, and what each slot does or did. */
interface Script {
  channels: Map<number, number[]>
  versions: Map<number, number>
  calls: {version: number; fill: number; read: number}
  inFill?: (key: number, sink: GeometrySink) => void
  inVersion?: (key: number) => number
  inRead?: (key: number) => void
  written: number[][]
}

/* core.transform.trs: location, rotation mode (XYZ), Euler angles, a quaternion, scale. */
const channelsAt = (x: number, y: number, z: number) => [x, y, z, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1]

const defineTetra = (ctx: Context): Script => {
  const s: Script = {channels: new Map(), versions: new Map(), calls: {version: 0, fill: 0, read: 0}, written: []}
  /* The host is strict: what a script registers must be a kit's. */
  cdcc.defineKit(ctx, {id: 'test'}, () => defineType(ctx, s))
  return s
}
const defineType = (ctx: Context, s: Script) =>
  cdcc.defineObjectType(ctx, {
    id: 'test.tetra',
    transformType: 'core.transform.trs',
    read: (key) => {
      s.calls.read++
      s.inRead?.(key)
      return s.channels.get(key)!
    },
    writeChannels: (key, channels) => {
      s.channels.set(key, channels)
      s.written.push(channels)
    },
    localBounds: () => [0, 0, 0, 1, 1, 1],
    renderGeometry: {
      version: (key) => {
        s.calls.version++
        return s.inVersion ? s.inVersion(key) : s.versions.get(key)!
      },
      fill: (key, sink) => {
        s.calls.fill++
        if (s.inFill) return s.inFill(key, sink)
        sink.begin(4, indices.length)
        sink.writePositions(0, positions)
        sink.writeIndices(0, indices)
      },
    },
  })

const made = (ctx: Context, invocation: string) => cdcc.invoke(ctx, invocation) as Record<string, cdcc.Ref>
/** An object of the type at a point, linked into the scene. */
const tetra = (ctx: Context, s: Script, key: number, name: string, at: number[]) => {
  s.channels.set(key, channelsAt(at[0], at[1], at[2]))
  s.versions.set(key, 1)
  const o = cdcc.newForeignObject(ctx, 'test.tetra', key, name)
  cdcc.invoke(ctx, `core.scene.link(object="${o.text}")`)
  return o
}
const warnings = (r: RenderResult) => Array.from({length: r.warningCount()}, (_, i) => r.warning(i))
/** The ids in the picture, as object texts. */
const drawn = (r: RenderResult) => {
  const ids = new Set(Array.from(r.ids()))
  ids.delete(0)
  return [...ids].map((id) => r.objectOf(id)).sort()
}
const draw = (ctx: Context, prepare?: (s: ReturnType<typeof settings>) => void) => {
  using st = settings(96, 96)
  st.frameAll = true
  prepare?.(st)
  return renderer()(hostOf(ctx), st)
}

test('script geometry: an object of a script type is drawn, with its material, and kept until its version moves', {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  const s = defineTetra(ctx)
  const o = tetra(ctx, s, 1, 'Tetra', [0, 0, 0])

  const first = draw(ctx)
  assert.ok(first.status.ok(), first.status.message())
  assert.deepEqual(warnings(first), [])
  assert.deepEqual(drawn(first), [o.text])
  assert.deepEqual([s.calls.fill, s.calls.version], [1, 2], 'a read asks the version twice, the extractor and the buffers')
  const middle = Array.from(first.ids()).findIndex((id) => id !== 0)
  const [mx, my] = [middle % first.width, Math.floor(middle / first.width)]
  assert.equal(first.faceAt(mx, my), '', 'face paths come only from UberTopo')

  /* Unchanged: nothing filled. */
  const calls = {...s.calls}
  const again = draw(ctx)
  assert.ok(again.status.ok(), again.status.message())
  assert.deepEqual([s.calls.fill - calls.fill, s.calls.version - calls.version], [0, 1])

  /* Its own material, through the slot. */
  const red = made(ctx, "render.material.new(name='Red' baseColor=(0.8, 0.05, 0.05))").material
  cdcc.invoke(ctx, `render.material.assign(target='${o.text}' material='${red.text}')`)
  const colored = draw(ctx)
  assert.ok(colored.status.ok(), colored.status.message())
  /* Its pixels on average, as some face away from the light. */
  let [r, g] = [0, 0]
  for (let y = 0; y < colored.height; y++) {
    for (let x = 0; x < colored.width; x++) {
      if (colored.idAt(x, y) === 0) continue
      r += colored.colorAt(x, y) & 0xff
      g += (colored.colorAt(x, y) >> 8) & 0xff
    }
  }
  assert.ok(r > 2 * g, `red, not ${r} red and ${g} green`)

  /* A new version is filled again, once. */
  const before = s.calls.fill
  s.versions.set(1, 2)
  const moved = draw(ctx)
  assert.ok(moved.status.ok(), moved.status.message())
  assert.equal(s.calls.fill - before, 1)
})

test('script geometry: two objects of the type, left out of shadows, and turned by lookAt', {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  const host = hostOf(ctx)
  const s = defineTetra(ctx)
  const a = tetra(ctx, s, 1, 'A', [-1.5, 0, 0.5])
  const b = tetra(ctx, s, 2, 'B', [1.5, 0, 0.5])
  ok(fd.addBoxAt(host, 'Ground', 8, -4, -4, -8))
  const sun = made(ctx, "render.light.newObject(name='Sun' kind='sun' location=(1.0, 6.0, 4.0))").object
  cdcc.invoke(ctx, `render.lookAt(object='${sun.text}' target=(0.0, 0.0, 0.0))`)

  const both = draw(ctx, (st) => (st.lightsFrom = 'scene'))
  assert.ok(both.status.ok(), both.status.message())
  assert.ok(drawn(both).includes(a.text) && drawn(both).includes(b.text))
  const fills = s.calls.fill
  assert.equal(fills, 2, 'each its own mesh')

  /* The ground's pixels that hiding A brightens: its shadow, and the blended pixels along its outline, which still hold
   * some of A when it is only left out of shadows. A native box in A's place brightens 23 pixels left out of shadows
   * and 33 hidden; this object brightens 16 and 23, the same share. */
  const red = (c: number) => c & 0xff
  const changed = (other: RenderResult) => {
    let [n, brighter] = [0, 0]
    for (let y = 0; y < both.height; y++) {
      for (let x = 0; x < both.width; x++) {
        const id = both.idAt(x, y)
        if (id === 0 || [a.text, b.text].includes(both.objectOf(id))) continue
        if (both.colorAt(x, y) === other.colorAt(x, y)) continue
        n++
        if (red(other.colorAt(x, y)) > red(both.colorAt(x, y)) + 8) brighter++
      }
    }
    return {n, brighter}
  }
  const shadow = changed(draw(ctx, (st) => ((st.lightsFrom = 'scene'), st.hide(a.text))))
  assert.ok(shadow.brighter > 8, `A casts a shadow on the ground (${JSON.stringify(shadow)})`)
  cdcc.invoke(ctx, `render.object.setCastShadows(object='${a.text}' castShadows=false)`)
  const without = draw(ctx, (st) => (st.lightsFrom = 'scene'))
  assert.ok(without.status.ok(), without.status.message())
  const lighter = changed(without)
  assert.ok(lighter.brighter >= shadow.brighter * 0.55, `A's shadow is gone: ${JSON.stringify(lighter)} against ${JSON.stringify(shadow)}`)

  const written = s.written.length
  cdcc.invoke(ctx, `render.lookAt(object='${b.text}' target=(1.5, -5.0, 0.5))`)
  assert.ok(s.written.length > written, 'its writeChannels got the turn')
  const turned = s.channels.get(2)!
  assert.notDeepEqual(turned.slice(3, 11), channelsAt(0, 0, 0).slice(3, 11))
  cdcc.undo(ctx)
  assert.deepEqual(s.channels.get(2)!.slice(3, 11), channelsAt(0, 0, 0).slice(3, 11))
})

test("script geometry: a throw in fill or version skips that object only", {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  const s = defineTetra(ctx)
  const o = tetra(ctx, s, 1, 'Tetra', [0, 0, 0])
  ok(fd.addBoxAt(hostOf(ctx), 'Box', 1, 2, 0, 0))

  s.inFill = () => {
    throw new Error('no triangles today')
  }
  const failed = draw(ctx)
  assert.ok(failed.status.ok(), failed.status.message())
  assert.equal(drawn(failed).length, 1, 'the box')
  assert.ok(!drawn(failed).includes(o.text))
  assert.equal(warnings(failed).length, 1)
  assert.match(warnings(failed)[0], /'Tetra' wasn't drawn.*no triangles today/)
  /* Not asked again until its version moves. */
  const fills = s.calls.fill
  assert.ok(draw(ctx).status.ok())
  assert.equal(s.calls.fill, fills)
  s.inFill = undefined
  s.versions.set(1, 2)
  assert.deepEqual(drawn(draw(ctx)).length, 2)

  s.inVersion = () => {
    throw new Error('lost count')
  }
  const noVersion = draw(ctx, (st) => st.hide(o.text))
  assert.ok(noVersion.status.ok(), noVersion.status.message())
  assert.equal(drawn(noVersion).length, 1)
  const again = draw(ctx)
  assert.ok(again.status.ok(), again.status.message())
  assert.match(warnings(again).join('\n'), /Object 'Tetra' wasn't drawn: its renderGeometry\.version failed: .*lost count/)
  s.inVersion = undefined
  const back = draw(ctx)
  assert.ok(back.status.ok(), back.status.message())
  assert.deepEqual(warnings(back), [])
  assert.equal(drawn(back).length, 2)
})

test('script geometry: a render or an edit from inside its slots is refused', {skip: gpu}, () => {
  using session = open()
  const ctx = session.ctx
  const host = hostOf(ctx)
  const s = defineTetra(ctx)
  const o = tetra(ctx, s, 1, 'Tetra', [0, 0, 0])
  ok(fd.addBoxAt(host, 'Box', 1, 2, 0, 0))
  /* coredcc's hostGate refuses forgedcc's facades from a model slot. forgedcc's own count of renders and its check that
   * the document didn't change stay behind it, for slots and facades the gate doesn't see. */
  const refusal = (slot: string) => new RegExp(`^forgedcc::render: not from inside a script's coredcc::ObjectModel\\.${slot}`)

  /* A render inside fill: refused, and the script's throw then skips its object. */
  let inner = ''
  s.inFill = () => {
    s.inFill = undefined
    const r = draw(ctx)
    inner = r.status.message()
    throw new Error('the inner render failed')
  }
  const outer = draw(ctx)
  assert.ok(outer.status.ok(), outer.status.message())
  assert.match(inner, refusal('geometryFill'))
  assert.match(warnings(outer).join('\n'), /'Tetra' wasn't drawn.*the inner render failed/)

  /* A render inside read, while the scene is evaluated for a render. */
  inner = ''
  s.inRead = () => {
    s.inRead = undefined
    inner = draw(ctx).status.message()
  }
  cdcc.notifyChanged(ctx, o)
  draw(ctx)
  assert.equal(s.inRead, undefined, 'read was asked during the render')
  assert.match(inner, refusal('read'))

  /* A command inside fill: coredcc refuses it as Busy, so fill fails. */
  s.versions.set(1, 3)
  s.inFill = () => {
    s.inFill = undefined
    cdcc.invoke(ctx, "render.material.new(name='Inside')")
  }
  const busy = draw(ctx)
  assert.ok(busy.status.ok(), busy.status.message())
  assert.match(warnings(busy).join('\n'), /'Tetra' wasn't drawn/)

  /* forgedcc's own functions that edit are refused too, and the object is still drawn. */
  s.versions.set(1, 4)
  let edit = ''
  s.inFill = (_key, sink) => {
    s.inFill = undefined
    const st = fd.addBoxAt(host, 'Inside', 1, -3, 0, 0)
    edit = st.ok() ? 'allowed' : st.message()
    st[Symbol.dispose]()
    sink.begin(4, indices.length)
    sink.writePositions(0, positions)
    sink.writeIndices(0, indices)
  }
  const edited = draw(ctx)
  assert.ok(edited.status.ok(), edited.status.message())
  assert.match(edit, /^forgedcc::addBox: not from inside a script's coredcc::ObjectModel\.geometryFill/)
  assert.equal(drawn(edited).length, 2, 'the box and the tetrahedron; the box made inside fill was refused')
})
