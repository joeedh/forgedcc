/**
 * Placed parts that follow a shape which a graph twists or bends: a tower with balconies and lamps, a curved terrace with
 * lamps, downpipes and bollards, and a garden wall with posts. The test (placed_parts.test.ts) and the pictures
 * (pictures/bent_shapes.ts) share them. The shape and its parts are linked to the same angle, extent, bands and axis.
 */
import type {Context} from 'coredcc-script'

import {block, finish, follow, makeObject, makeTerrace, makeTower, painted, place, rectangle, shared, sharedAt, TERRACE, TOWER, turn, type Made, type Turn} from './bent_maker.ts'
import {Output, type ColumnMaker} from './graph_maker.ts'
import {paint, type Vec} from './stand_maker.ts'

/** Parts in a row on the straight shape. Their own x points along `out`, away from the wall, and z is up. */
export interface Row {
  count: number
  from: Vec
  step: Vec
  out: Vec
  /** The box round a part, in its own directions: from the wall outwards, half of its width, and its height. */
  box: {near: number; far: number; half: number; height: number}
  /** The material of its outer sides, by which the test knows it. */
  material: string
}
const {storeys, height} = TOWER
/* Balconies stand on the floors, which are cuts. The lamps between the floors are near an edge of the tower, where the wall is nearly in its place. */
const balcony = {near: 0, far: 1.3, half: 1.3, height: 1}
const south = {count: storeys - 1, step: [0, 0, height] as Vec, out: [0, -1, 0] as Vec}
export const TOWER_ROWS: Row[] = [
  {...south, from: [-3, -4.5, height], box: balcony, material: 'iron'},
  {...south, from: [3, -4.5, height], box: balcony, material: 'iron'},
  {...south, from: [5.6, -4.5, 5], box: {near: -0.05, far: 0.2, half: 0.12, height: 0.35}, material: 'lamp'},
]
const HOUSES = 6
const along = {step: [TERRACE.length / HOUSES, 0, 0] as Vec, out: [0, -1, 0] as Vec}
export const TERRACE_ROWS: Row[] = [
  /* Beside the doors, between two cuts. */
  {...along, count: HOUSES, from: [2.5, 0, 2], box: {near: 0, far: 0.15, half: 0.1, height: 0.35}, material: 'lamp'},
  /* Between the houses, on cuts. */
  {...along, count: HOUSES + 1, from: [0, 0, 0], box: {near: 0, far: 0.12, half: 0.06, height: 8.9}, material: 'iron'},
  /* On the street, from before the bend to beyond it. */
  {count: 35, from: [-7.5, -2.5, 0], step: [1.5, 0, 0], out: [0, -1, 0], box: {near: -0.08, far: 0.08, half: 0.08, height: 0.9}, material: 'stone'},
]

/** The rows of a table with a frame each. */
function frames(g: ColumnMaker, {count, from, step, out}: Omit<Row, 'box' | 'material'>): Output {
  const rows = g.add('series', 'items', {first: 0, count})
  const number = g.get(rows, 'number')
  const [x, y, z] = from.map((start, i) =>
    g.add('column.math', 'values', {a: g.add('column.math', 'values', {a: number, number: step[i]}, {op: 'mul'}), number: start}, {op: 'add'})
  )
  const at = g.add('column.vec3', 'values', {x, y, z})
  return g.put(rows, 'frame', g.add('column.frame', 'values', {at, x_axis: out}))
}
const solid = (g: ColumnMaker, outline: [number, number][], tall: number, material: string) =>
  finish(g, painted(g, block(g, outline, 1, tall), material, {}), 'solid')
/** Places a part on every row of the straight shape, and moves all of them with the shape. */
const placeRow = (g: ColumnMaker, row: Parameters<typeof frames>[1], prototype: Output, change: Turn) =>
  follow(g, g.add('place.at', 'items', {frames: frames(g, row), prototype}), change)
const placeBoxes = (g: ColumnMaker, row: Row, change: Turn) => {
  const {near, far, half, height: tall} = row.box
  return placeRow(g, row, solid(g, rectangle(far - near, 2 * half, (near + far) / 2), tall, row.material), change)
}

export const makePlacedTower = (ctx: Context, angle = 60): Made =>
  makeTower(ctx, {angle, followers: (g, change) => TOWER_ROWS.flatMap((row) => {
    if (row.box !== balcony) return [placeBoxes(g, row, change)]
    const {far, half} = balcony
    const inner = 0.06
    const rail = solid(g, [
      [0, -half], [far, -half], [far, half], [0, half], [0, half - inner], [far - inner, half - inner], [far - inner, inner - half], [0, inner - half],
    ], balcony.height, row.material)
    const floor = solid(g, rectangle(far - inner, 2 * (half - inner), (far - inner) / 2), 0.15, 'concrete')
    return [placeRow(g, row, rail, change), placeRow(g, row, floor, change)]
  })})

export const makePlacedTerrace = (ctx: Context, {angle = 60, roof = false} = {}): Made =>
  makeTerrace(ctx, {angle, roof, followers: (g, change) => TERRACE_ROWS.map((row) => placeBoxes(g, row, change))})

/** A wall 30 m long that is straight, curved and straight again, with posts on it and a lamp at the end of the curve. */
export const makeGarden = (ctx: Context, angle = -70): Made =>
  makeObject(ctx, 'Garden', (g) => {
    const top = 1.2
    const change = shared(g, {op: 'bend', angle, extent: 24, bands: 24, axis: {at: [3, 0, top], x: [0, 1, 0], z: [1, 0, 0]}})
    const bent = turn(g, block(g, rectangle(30, 0.3, 15), 1, top), change).shape
    const wall = place(g, finish(g, painted(g, bent, 'brick', {}), 'solid'), g.add('frame.make', 'frame', {at: [0, 0, 0]}))
    const posts = placeRow(g, {count: 30, from: [0.5, 0, top], step: [1, 0, 0], out: [0, -1, 0]}, solid(g, rectangle(0.08, 0.08), 0.7, 'iron'), change)
    /* The z of the frame `end` goes along the wall, and its y upwards. */
    const upright = place(g, solid(g, rectangle(0.3, 0.3), 0.3, 'lamp'), g.add('frame.make', 'frame', {at: [0, 0, 0], x: [0, 0, 1], z: [0, 1, 0]}))
    const lamp = g.add('place.move', 'items', {items: upright, by: new Output(posts.node, 'end')})
    return {items: [wall, posts, lamp], at: (input) => sharedAt(g, input)}
  })

/** The material of the lamps, which paintBent doesn't have. */
export const paintLamps = (ctx: Context) => paint(ctx, 'lamp', [0.8, 0.5, 0.06], 0.5)
