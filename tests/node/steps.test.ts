/**
 * Undo steps of scripts (forgedcc-script's steps.ts; docs/plans/2026-12-22-script-geometry.md, stage 8): make,
 * setPositions and a `cdcc.set` as one `undoGroup`; a throw that rewinds one; `withInteractive` around a drag;
 * `recover` after a script left a group and a drag open; commands with nothing to do, which are no step; and hostGate,
 * which refuses forgedcc's facades in a model slot.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {ViewGone, box, cutBands, ensureColumn, groupDepth, makeComplex, recover, setColumn, setPositions, topology, triangulate, undoGroup, withInteractive} from 'forgedcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'

import {hostOf, open} from './support.ts'

/* A box [0,2]^3: corner i at bits x | y << 1 | z << 2, each face counter-clockwise from outside. */
const corners = new Float64Array(24)
for (let i = 0; i < 8; i++) corners.set([(i & 1) * 2, ((i >> 1) & 1) * 2, ((i >> 2) & 1) * 2], 3 * i)
const cube = {
  positions: corners,
  loops: Uint32Array.from([0, 2, 3, 1, 4, 5, 7, 6, 0, 1, 5, 4, 2, 6, 7, 3, 0, 4, 6, 2, 1, 3, 7, 5]),
  loopSizes: Uint32Array.from([4, 4, 4, 4, 4, 4]),
}
/** The top four corners at height `z`. */
const top = (z: number) => Float64Array.from([0, 0, z, 2, 0, z, 0, 2, z, 2, 2, z])

const objects = (ctx: cdcc.Context) => cdcc.get(ctx, 'scene.objects.length') as number
/** Each vertex's key and height, by key. */
const heights = (ctx: cdcc.Context, name: string) => {
  return Object.fromEntries([...topology(ctx, name).verts()].map((v) => [v.key(), v.position()[2]]))
}

test('make, setPositions and a set in one undoGroup: one undo, and a redo with the same keys', () => {
  using session = open()
  const ctx = session.ctx
  const before = objects(ctx)
  const {face, made} = undoGroup(ctx, 'Build a block', () => {
    const made = makeComplex(ctx, cube, {name: 'Block'})
    setPositions(ctx, 'Block', made.vertKeys().slice(4), top(3))
    const face = made.faceKeys()[1]
    cdcc.set(ctx, `complexes["Block"].faces["${face}"].weight`, 0.5)
    return {face, made}
  })
  const built = heights(ctx, 'Block')
  assert.deepEqual(Object.values(built).sort(), [0, 0, 0, 0, 3, 3, 3, 3])
  assert.equal(objects(ctx), before + 1)

  cdcc.undo(ctx)
  assert.equal(objects(ctx), before)
  assert.throws(() => topology(ctx, 'Block'), ViewGone)
  cdcc.redo(ctx)
  assert.deepEqual(heights(ctx, 'Block'), built)
  assert.deepEqual(Object.keys(heights(ctx, 'Block')).sort(), [...made.vertKeys()].sort())
  assert.equal(cdcc.get(ctx, `complexes["Block"].faces["${face}"].weight`), 0.5)
})

test('a throw in the body leaves the document as it was, nothing to redo, and the view gone', () => {
  using session = open()
  const ctx = session.ctx
  const before = objects(ctx)
  let view: ReturnType<typeof topology> | undefined
  assert.throws(
    () =>
      undoGroup(ctx, 'Broken', () => {
        makeComplex(ctx, cube, {name: 'Lost'})
        view = topology(ctx, 'Lost')
        assert.equal(view.positions().length, 24)
        throw new Error('stop')
      }),
    /stop/
  )
  assert.equal(objects(ctx), before)
  assert.equal(cdcc.canRedo(ctx), false)
  assert.equal(groupDepth(ctx), 0)
  assert.throws(() => view!.isCurrent(), ViewGone)
  assert.throws(() => topology(ctx, 'Lost'), ViewGone)
})

test('withInteractive: a throw leaves no command open and nothing changed; a body that returns is one step', () => {
  using session = open()
  const ctx = session.ctx
  const {complex, faceKeys} = makeComplex(ctx, cube, {name: 'Slab'})
  const weight = `complexes["Slab"].faces["${faceKeys()[0]}"].weight`
  assert.throws(
    () =>
      withInteractive(ctx, 'ubertopo.complex.drag', {block: complex}, () => {
        cdcc.writeInteractive(ctx, weight, 0.25)
        throw new Error('escape')
      }),
    /escape/
  )
  assert.equal(cdcc.interactiveId(ctx), undefined)
  assert.equal(cdcc.get(ctx, weight), 0)

  withInteractive(ctx, 'ubertopo.complex.drag', {block: complex}, () => {
    cdcc.writeInteractive(ctx, weight, 0.25)
    cdcc.writeInteractive(ctx, weight, 0.75)
  })
  assert.equal(cdcc.get(ctx, weight), 0.75)
  cdcc.undo(ctx)
  assert.equal(cdcc.get(ctx, weight), 0)
  assert.ok(topology(ctx, 'Slab').count('face') === 6, 'the drag was one step: the make is still there')
})

test('recover: a group and a drag that a script left open are taken back, and the steps before stay', () => {
  using session = open()
  const ctx = session.ctx
  const {complex, faceKeys} = makeComplex(ctx, cube, {name: 'Kept'})
  const weight = `complexes["Kept"].faces["${faceKeys()[0]}"].weight`
  /* A body that returns with a drag open: undoGroup's endGroup is Busy, so the group stays open. */
  assert.throws(
    () =>
      undoGroup(ctx, 'Left open', () => {
        cdcc.set(ctx, weight, 0.5)
        cdcc.beginInteractive(ctx, 'ubertopo.complex.drag', {block: complex})
      }),
    (e) => e instanceof cdcc.ScriptError && e.code === cdcc.StatusCode.Busy
  )
  assert.equal(groupDepth(ctx), 1)
  assert.deepEqual(recover(ctx), {cancelled: 'ubertopo.complex.drag', groups: 1})
  assert.equal(groupDepth(ctx), 0)
  assert.equal(cdcc.get(ctx, weight), 0)
  assert.equal(cdcc.canRedo(ctx), false)
  assert.deepEqual(recover(ctx), {cancelled: undefined, groups: 0})
  /* The make before the group is the step to undo. */
  cdcc.undo(ctx)
  assert.throws(() => topology(ctx, 'Kept'), ViewGone)
})

test('commands with nothing to do are no step, alone or in an undoGroup, and what could be redone still can be', () => {
  using session = open()
  const ctx = session.ctx
  const {object, complex} = box(ctx, [1, 1, 4], {name: 'Post'})
  const face = () => `complexes["Post"].faces["${[...topology(ctx, 'Post').faces()][0].key()}"]`
  const calls: (() => unknown)[] = [
    () => cutBands(ctx, 'Post', {along: [0, 0, 1], count: 4}),
    () => triangulate(ctx, 'Post'),
    () => cdcc.run(ctx, 'ubertopo.complex.setOccupancyAt', {object, point: [0.5, 0.5, 2.1], value: 'SOLID'}),
    () => cdcc.run(ctx, 'ubertopo.complex.setOccupancy', {face: cdcc.get(ctx, face()) as cdcc.Ref, side: 'BACK', value: 'SOLID'}),
  ]
  /* the last one finds the space solid already */
  for (const [i, call] of calls.entries()) {
    const {undoId} = cdcc.historyState(ctx)
    call()
    assert.equal(cdcc.historyState(ctx).undoId !== undoId, i < 3, `call ${i}`)
  }
  const weight = `${face()}.weight`
  ensureColumn(ctx, 'Post', 'faces', 'heat', 'f32', [3])
  cdcc.set(ctx, weight, 0.5)

  /* Writes what is there already. */
  const verts = () => [...topology(ctx, 'Post').verts()]
  const same = () => cdcc.get(ctx, weight) as number
  const faces = () => [...topology(ctx, 'Post').faces()].map((f) => f.key())
  calls.push(
    () => setPositions(ctx, 'Post', verts().map((v) => v.key()), verts().flatMap((v) => v.position())),
    () => setPositions(ctx, 'Post', verts().map((v) => v.key()), verts().flatMap((v) => v.position()), {split: true}),
    () => setColumn(ctx, 'Post', 'faces', 'heat', faces(), new Float32Array(faces().length).fill(3)),
    () => cdcc.set(ctx, weight, same()),
    () => withInteractive(ctx, 'ubertopo.complex.drag', {block: complex}, () => {
      const start = same()
      cdcc.writeInteractive(ctx, weight, 0.25)
      cdcc.writeInteractive(ctx, weight, start)
    })
  )

  const nothing = () => {
    const before = cdcc.historyState(ctx)
    calls.forEach((call, i) => {
      call()
      assert.deepEqual(cdcc.historyState(ctx), before, `call ${i} again`)
    })
    undoGroup(ctx, 'Nothing', () => calls.forEach((call) => call()))
    assert.deepEqual(cdcc.historyState(ctx), before, 'a group of them')
  }
  nothing()
  cdcc.undo(ctx)
  assert.equal(cdcc.get(ctx, weight), 0, 'undo takes back the last real step')
  nothing()
  cdcc.redo(ctx)
  assert.equal(cdcc.get(ctx, weight), 0.5)

  /* a group with one real step is that step */
  undoGroup(ctx, 'One step', () => {
    calls[0]()
    cdcc.set(ctx, weight, 0.75)
    calls[1]()
  })
  cdcc.undo(ctx)
  assert.equal(cdcc.get(ctx, weight), 0.5)
})

test("hostGate: forgedcc's facades are refused inside a script object's model slot", () => {
  using session = open()
  const ctx = session.ctx
  const host = hostOf(ctx)
  let heard: string | undefined
  cdcc.defineKit(ctx, {id: 'steps'}, () => {
    cdcc.defineTransformType(ctx, {
      id: 'steps.loc',
      channels: {x: cdcc.float(0)},
      distances: ['x'],
      evaluate: (_, parent) => ({world: Array.from(parent.world), rotation: parent.rotation, localScale: [1, 1, 1]}),
      setWorld: () => [0],
    })
    cdcc.defineObjectType(ctx, {
      id: 'steps.thing',
      transformType: 'steps.loc',
      read: () => {
        if (heard === undefined) {
          const st = fd.addBox(host, 'Inside', 1)
          heard = st.ok() ? 'allowed' : st.message()
          st[Symbol.dispose]()
        }
        return [0]
      },
      writeChannels: () => {},
    })
  })
  const thing = cdcc.newForeignObject(ctx, 'steps.thing', 1, 'Thing')
  cdcc.invoke(ctx, `core.scene.link(object="${thing.text}")`)
  cdcc.evaluateScene(ctx)
  assert.match(heard ?? 'not called', /^forgedcc::addBox: .*ObjectModel\.read/)
  assert.throws(() => topology(ctx, 'Inside'), ViewGone)
})
