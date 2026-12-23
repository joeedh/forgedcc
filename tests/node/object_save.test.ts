/**
 * A script's object type saved with forgedcc's documents (docs/plans/2026-12-22-script-geometry.md, stage 7): defined
 * in a kit, as forgedcc's strict host requires, saved, loaded into a new document, duplicated there, and loaded before
 * its kit, then resolved. Outside a kit the definition is refused, leaving nothing that keeps the kit's from working.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {Ref, ScriptError, Session, StatusCode, type Context, type ObjectTypeSpec, type TransformTypeSpec} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'

import {ok, open} from './support.ts'

const loc: TransformTypeSpec = {
  id: 'saved.loc',
  channels: {x: cdcc.float(0), y: cdcc.float(0), z: cdcc.float(0)},
  distances: ['x', 'y', 'z'],
  evaluate({channels: [x, y, z]}, parent) {
    const world = Array.from(parent.world)
    for (let i = 0; i < 3; i++) world[12 + i] += [x, y, z][i]
    return {world, rotation: parent.rotation, localScale: [1, 1, 1]}
  },
  setWorld(_, target, parent) {
    return [target[12] - parent.world[12], target[13] - parent.world[13], target[14] - parent.world[14]]
  },
}

/** A host's objects: a label only it keeps, and a location. `load` makes keys from 100 on. */
class Objects {
  byKey = new Map<number, {label: string; location: number[]}>()
  next = 100
  constructor(readonly ctx: Context) {}
  spec(): ObjectTypeSpec {
    return {
      id: 'saved.thing',
      transformType: 'saved.loc',
      read: (key) => [...this.byKey.get(key)!.location],
      writeChannels: (key, [x, y, z]) => {
        this.byKey.get(key)!.location = [x, y, z]
      },
      release: (key) => void this.byKey.delete(key),
      save: (key) => new TextEncoder().encode(this.byKey.get(key)!.label),
      load: (bytes) => {
        const key = this.next++
        this.byKey.set(key, {label: new TextDecoder().decode(bytes), location: [NaN, NaN, NaN]})
        return key
      },
    }
  }
  /** The kit that defines the type. */
  defineKit() {
    cdcc.defineKit(this.ctx, {id: 'saved', version: 1}, () => {
      cdcc.defineTransformType(this.ctx, loc)
      cdcc.defineObjectType(this.ctx, this.spec())
    })
  }
  label(name: string) {
    const key = cdcc.foreignObjectKey(this.ctx, cdcc.get(this.ctx, `scene.objects["${name}"]`) as Ref)
    return this.byKey.get(key)!.label
  }
  location(name: string) {
    const key = cdcc.foreignObjectKey(this.ctx, cdcc.get(this.ctx, `scene.objects["${name}"]`) as Ref)
    return this.byKey.get(key)!.location
  }
}

/** A document with "Left" (key 1) and "Right" (key 2, Left's child), saved. */
const saved = () => {
  using doc = open()
  const objects = new Objects(doc.ctx)
  objects.defineKit()
  for (const [key, label, x] of [[1, 'Left', -2], [2, 'Right', 2]] as const) {
    objects.byKey.set(key, {label: `${label}'s own state`, location: [x, 0, 1]})
    const ref = cdcc.newForeignObject(doc.ctx, 'saved.thing', key, label)
    cdcc.invoke(doc.ctx, `core.scene.link(object="${ref.text}")`)
  }
  const left = cdcc.get(doc.ctx, 'scene.objects["Left"]') as Ref
  const right = cdcc.get(doc.ctx, 'scene.objects["Right"]') as Ref
  cdcc.invoke(doc.ctx, `core.object.setParent(objects=["${right.text}"] parent="${left.text}" keepWorld=false)`)
  const {bytes, report} = cdcc.saveLibrary(doc.ctx)
  assert.equal(report.issues.total, 0)
  return bytes
}

/** An empty document for a file. */
const empty = () => {
  const host = fd.newEmptyDocument() as Host
  return {host, doc: new Session(host, fd.context(host) as Context)}
}

const check = (objects: Objects) => {
  assert.equal(objects.label('Left'), "Left's own state")
  assert.equal(objects.label('Right'), "Right's own state")
  assert.deepEqual(objects.location('Right'), [2, 0, 1])
  assert.equal(cdcc.get(objects.ctx, 'scene.objects["Right"].parent.name'), 'Left')
}

test('defined in a kit: saved, loaded into a new document, and duplicated there', () => {
  const bytes = saved()
  const {host, doc} = empty()
  using _ = doc
  const objects = new Objects(doc.ctx)
  objects.defineKit()
  assert.equal(cdcc.loadLibrary(doc.ctx, bytes).missingType, 0)
  ok(fd.useFirstScene(host))
  check(objects)
  const right = cdcc.get(doc.ctx, 'scene.objects["Right"]') as Ref
  cdcc.invoke(doc.ctx, `core.object.duplicate(objects=["${right.text}"])`)
  assert.equal(cdcc.get(doc.ctx, 'scene.objects.length'), 3)
  assert.deepEqual(
    [...objects.byKey.values()].map((o) => o.label).sort(),
    ["Left's own state", "Right's own state", "Right's own state"],
  )
  cdcc.undo(doc.ctx)
  assert.equal(cdcc.get(doc.ctx, 'scene.objects.length'), 2)
})

test('a document loaded before its kit has placeholders, which name the kit, until it is loaded', () => {
  const bytes = saved()
  const {host, doc} = empty()
  using _ = doc
  assert.equal(cdcc.loadLibrary(doc.ctx, bytes).missingType, 2)
  const waiting = cdcc.listPlaceholders(doc.ctx).entries.filter((e) => e.type === 'saved.thing')
  assert.equal(waiting.length, 2)
  assert.ok(waiting.every((e) => e.kit === 'saved'), JSON.stringify(waiting))
  const objects = new Objects(doc.ctx)
  objects.defineKit()
  assert.equal(cdcc.resolvePlaceholders(doc.ctx).missingType, 0)
  ok(fd.useFirstScene(host))
  check(objects)
})

test('outside a kit, the definition is refused and leaves nothing behind', () => {
  using doc = open()
  const objects = new Objects(doc.ctx)
  const outside = (fn: () => void) =>
    assert.throws(fn, (e) => e instanceof ScriptError && e.code === StatusCode.FailedPrecondition && /strict kits/.test(e.message))
  outside(() => cdcc.defineTransformType(doc.ctx, loc))
  outside(() => cdcc.defineObjectType(doc.ctx, {...objects.spec(), transformType: 'core.transform.trs'}))
  objects.defineKit()
  assert.equal(cdcc.kits(doc.ctx).kits.find((k) => k.id === 'saved')?.state, 'Loaded')
})
