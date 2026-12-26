/* The spike's cases, one a process (run.mjs), since some are meant to crash. */
import assert from 'node:assert/strict'
import {copyFileSync} from 'node:fs'
import {join} from 'node:path'

import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import {box, listColumns, topology} from 'forgedcc-script'

import {hostOf, ok, open} from '../../tests/node/support.ts'

const at = (n: number) => join(process.env.FORGEDCC_OUT as string, `poke${n}.dll`)
const native = fd as unknown as {
  spikeLoad(h: unknown, path: string): Parameters<typeof ok>[0]
  spikeUnload(i: number): boolean
  spikeUndos(i: number): number
  spikeClearHistory(h: unknown): void
}
const session = open()
const ctx: Context = session.ctx
const load = (n: number, file = at(n)) => {
  const t = performance.now()
  ok(native.spikeLoad(hostOf(ctx), file))
  return performance.now() - t
}
const counts = () => {
  const t = topology(ctx, 'Box')
  return [t.count('vert'), t.count('edge'), t.count('face')]
}
const heights = () => [...topology(ctx, 'Box').verts()].map((v) => v.position()[2]).sort((a, b) => a - b)
const poke = (keys: string[], more = {}) =>
  cdcc.run(ctx, 'spike.poke', {block: cdcc.get(ctx, 'complexes["Box"]'), keys, ...more} as never)
const undo = () => cdcc.undo(ctx)
const redo = () => cdcc.redo(ctx)
const plain = [8, 12, 6]
const poked = [9, 16, 9]
const twice = [10, 20, 12]
const marked = () => listColumns(ctx, 'Box').some((c) => c.name === 'spike.mark')
const start = () => {
  const b = box(ctx, [2, 2, 2], {name: 'Box'})
  assert.deepEqual(counts(), plain)
  return b.faceKeys()
}

const cases: Record<string, () => void> = {
  /* one plugin: loaded, run, undone, redone */
  one() {
    const keys = start()
    console.log('load ms', load(1).toFixed(1))
    poke([keys[1]])
    assert.deepEqual(counts(), poked)
    assert.equal(heights().at(-1), 2.5)
    undo()
    assert.deepEqual(counts(), plain)
    redo()
    assert.deepEqual(counts(), poked)
  },
  /* replaced by one with the same types; both loads' steps undone and redone, each by its own code */
  replace: () => replaced(2),
  /* the same, with types of another name */
  replaceNamed: () => replaced(3),
  /* the first image taken out while the history has a step of it */
  unloadHeld() {
    const keys = start()
    load(1)
    poke([keys[1]])
    load(3)
    console.log('unloaded', native.spikeUnload(0))
    console.log('undoing')
    undo()
    assert.deepEqual(counts(), plain)
  },
  /* the first image taken out after the history was cleared, then the second used, saved and closed */
  unloadCleared() {
    const keys = start()
    load(1)
    poke([keys[1]])
    load(3)
    native.spikeClearHistory(hostOf(ctx))
    console.log('unloaded', native.spikeUnload(0))
    assert.deepEqual(counts(), poked)
    poke([keys[0]])
    assert.deepEqual(counts(), twice)
    undo()
    redo()
    console.log('used')
    console.log('commands', (cdcc.apiCatalog(ctx).commands as {id: string}[]).filter((c) => c.id === 'spike.poke').length)
  },
  /* the first image taken out after the history was cleared, but the complex has a column that it added */
  unloadColumn() {
    const keys = start()
    load(4)
    assert.equal(marked(), false)
    poke([keys[1]])
    assert.ok(marked())
    load(3)
    native.spikeClearHistory(hostOf(ctx))
    console.log('unloaded', native.spikeUnload(0))
    poke([keys[0]])
    assert.deepEqual(counts(), twice)
    undo()
    assert.ok(marked())
    console.log('used')
  },
  /* the same without unloading */
  keepColumn() {
    const keys = start()
    load(4)
    poke([keys[1]])
    load(3)
    poke([keys[0]])
    undo()
    undo()
    assert.deepEqual(counts(), plain)
  },
  /* what each of many loads keeps when none is unloaded */
  many() {
    const keys = start()
    const before = process.memoryUsage().rss
    let ms = 0
    for (let i = 0; i < 100; i++) {
      const copy = at(1).replace('poke1', 'copy' + i)
      copyFileSync(at(1), copy)
      ms += load(1, copy)
      poke([keys[1]])
      undo()
    }
    console.log('KB a load', Math.round((process.memoryUsage().rss - before) / 100 / 1024), 'ms a load', (ms / 100).toFixed(1))
  },
  /* a new input, with the last-used values of the version before */
  inputs() {
    const keys = start()
    load(1)
    poke([keys[1]], {height: 0.25})
    load(3)
    const d = (cdcc.apiCatalog(ctx).commands as {id: string; inputs: {name: string}[]}[]).find((c) => c.id === 'spike.poke')
    console.log('inputs', JSON.stringify(d?.inputs.map((i) => i.name)))
    poke([keys[0]], {scale: 2})
    console.log('heights', heights().slice(4, -4)) /* 0.5 if the height is the default, 0.25 if it is the last used */
    undo()
    undo()
    assert.deepEqual(counts(), plain)
  },
}

function replaced(n: number) {
  const keys = start()
  load(1)
  poke([keys[1]])
  load(n)
  poke([keys[0]])
  assert.deepEqual(counts(), twice)
  assert.ok(heights().includes(0.5)) /* the bottom's normal is down, and version 2 turns the height */
  undo()
  assert.deepEqual([native.spikeUndos(0), native.spikeUndos(1)], [0, 1])
  undo()
  assert.deepEqual([native.spikeUndos(0), native.spikeUndos(1)], [1, 1])
  assert.deepEqual(counts(), plain)
  redo()
  assert.deepEqual(counts(), poked)
  redo()
  assert.deepEqual(counts(), twice)
}

const name = process.env.SPIKE_CASE as string
cases[name]()
console.log('closing')
session[Symbol.dispose]()
console.log('passed')
