/**
 * Wires between copied masts: UberTopo's graph `mast_line_one`, with two kinds of mast in one line and one object for all of it
 * (mast_line_maker.ts). It checks that a click on a mast, a tower or a wire selects the line, and in pictures (mast_line_views.ts) that each wire goes from an insulator to the one at the same place on the next
 * mast, and that a script which turns the arms of a clicked mast moves the wires at that mast and no others.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {rowsOf, updateGenerated} from 'forgedcc-script'

import {LINE, makeMastLine, NAME, VALUES, type MastLine} from './mast_line_maker.ts'
import {clickOn, clickWires, endsIn, facesOfAll, viewAll, wiresIn, wiresMoved} from './mast_line_views.ts'
import type {Vec} from './stand_maker.ts'
import {gpu, open} from './support.ts'

/* The cases share one line. Only its first update runs the graph, whichever case asks for the line first, so that is kept here. */
let made: {line: MastLine; runs: ReturnType<typeof updateGenerated>} | undefined
const makeLine = () => {
  const line = makeMastLine(open().ctx, 0.03)
  return {line, runs: updateGenerated(line.ctx)}
}
const first = () => (made ??= makeLine())
const line = () => first().line
const unit = (a: number[]) => a.map((v) => v / Math.hypot(...a))

test('a click on any part of the line selects all of it', {skip: gpu}, () => {
  const {object} = line()
  LINE.forEach((mast, i) => {
    const hit = clickOn(line(), i)
    assert.deepEqual([hit.generated, hit.pick.object], [NAME, object], `the ${mast.kind} ${i}`)
    if (!mast.wires) return
    const wires = clickWires(line(), i)
    assert.ok(wires.length > 0, `no wire after the mast ${i}`)
    for (const wire of wires) assert.deepEqual(wire, object, `a wire after the mast ${i}`)
  })
})

test('render: each wire goes from an insulator to the same place on the next mast', {skip: gpu}, () => {
  const {runs} = first()
  assert.deepEqual(runs.map((r) => [r.name, r.state, r.error, r.wires]), [[NAME, 'Ready', '', 18]])

  const views = viewAll(line())
  const wires = views.map(wiresIn)
  const ends = views.map(endsIn)
  LINE.forEach((mast, i) => {
    const before = LINE[i - 1]?.wires ?? 0
    assert.equal(wires[i].length, before + mast.wires, `wires at the mast ${i}`)
    const next = LINE[i + 1]
    if (!next) return
    const shared = wires[i].filter((wire) => wires[i + 1].includes(wire))
    assert.equal(shared.length, mast.wires, `wires from the mast ${i} to the next`)
    /* How far to the left of the line an end is. The arms are straight across, so it is the same at both ends. */
    const ahead = unit([next.x - mast.x, next.y - mast.y])
    const left = (end: Vec, at: {x: number; y: number}) => {
      const [dx, dy] = [end[0] - at.x, end[1] - at.y]
      return Math.sign(ahead[0] * dy - ahead[1] * dx) * Math.hypot(dx, dy)
    }
    for (const wire of shared) {
      const [a, b] = [ends[i].get(wire) as Vec, ends[i + 1].get(wire) as Vec]
      assert.ok(Math.abs(left(a, mast) - left(b, next)) < 0.12, `the wire ${wire} from ${a} to ${b}`)
      /* Towers stand at 1 m and 3 m, and have an arm above the other. */
      if (mast.kind === 'tower' && next.kind === 'tower') assert.ok(Math.abs(b[2] - a[2] - 2) < 0.12, `the wire ${wire} from ${a} to ${b}`)
    }
    /* No two wires start or end at one insulator. */
    for (const at of [ends[i], ends[i + 1]]) assert.equal(new Set(shared.map((wire) => String(at.get(wire)))).size, shared.length)
  })
  assert.equal(new Set(wires.flat()).size, 18)
})

test('render: the arms of a clicked mast turn, and only its wires move', {skip: gpu}, () => {
  const {ctx, graph} = line()
  const [views, faces] = [viewAll(line()), facesOfAll(line())]
  const wires = views.map(wiresIn)

  /* A tower, and a plain mast. */
  for (const key of ['c', 'd']) {
    const mast = LINE.findIndex((m) => m.key === key)
    const rows = rowsOf(ctx, clickOn(line(), mast).path).filter((row) => row.columns.includes('pan'))
    assert.deepEqual(rows.map(({path}) => path.slice(0, path.lastIndexOf('['))), [graph.at(VALUES.pans)])
    cdcc.set(ctx, `${rows[0].path}.number`, 65)
    const runs = updateGenerated(ctx)
    assert.deepEqual(runs.map((r) => [r.state, r.error]), runs.map(() => ['Ready', '']))

    const turned = viewAll(line())
    assert.deepEqual(turned.map(wiresIn), wires, 'the same wires at the same masts')
    turned.forEach(endsIn)
    assert.deepEqual(wiresMoved(views, turned), wires[mast], `the wires at ${key}`)
    /* Of the parts with keys, it is the arms and insulators of this mast. */
    const now = facesOfAll(line())
    assert.deepEqual([...now.keys()], [...faces.keys()])
    const masts = [...now].filter(([face, {shape}]) => shape !== faces.get(face)?.shape).map(([, {mast: of}]) => of)
    assert.deepEqual([...new Set(masts)], [key])

    cdcc.undo(ctx)
  }
  updateGenerated(ctx)
  assert.deepEqual(wiresMoved(views, viewAll(line())), [], 'undone, all wires are where they were')
})
