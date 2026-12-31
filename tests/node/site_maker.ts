/**
 * The fenced site of UberTopo's plan 9, made in a document from the text of its graph `small_site`: three buildings, a fence
 * with a gate, four camera masts, six lamps and a drive, beside a road on hills with trees. The test (site.test.ts) and the
 * pictures (pictures/site.ts) share it.
 */
import * as cdcc from 'coredcc-script'
import type {Context, Ref} from 'coredcc-script'

import {makeGraphFromText, type TextGraph} from './graph_text.ts'
import {nameLeaves, paint, paintStand, readText, wave} from './stand_maker.ts'

/** The name of each object with the output of the graph that it shows. */
export const PARTS = {Ground: 'tile', Site: 'site', Lamps: 'lamps', Trees: 'trees', Shrubs: 'shrubs', Masts: 'masts'} as const
export type Part = keyof typeof PARTS

/** Where a user would change something: the places of the graph's values, for `TextGraph.at`. */
export const VALUES = {
  /** Degrees by which both leaves are open. */
  gate: 'd13/18.3',
  /** Metres. The gate's opening is the drive's width and this much more on each side. */
  driveWidth: 'd13/18.6', gateRoom: 'd13/18.7',
  /** Metres between the middle of the drive and the crowns of trees and shrubs. They don't follow the drive's width. */
  treesFromDrive: 'd13/103.3', shrubsFromDrive: 'd13/113.3',
  /** A list of `bend_point`: the corners of the road's line, each with a radius. */
  road: 'd13/21.points',
  /** Lists of `place_point`: a key, x, y and a direction in degrees. */
  places: 'd5/10.points', lamps: 'd5/111.points', masts: 'd5/80.points',
  /** Lists of `text_number`: a number for each key of a place or a mast. */
  widths: 'd5/12.numbers', spacings: 'd5/37.numbers', pans: 'd5/145.numbers', tilts: 'd5/147.numbers',
  /** How far each building's roof rises in 1 m, or 0 for a flat one. And a list of `outline_corner` for buildings that are no rectangle. */
  pitches: 'd5/190.numbers', outlines: 'd2/116.corners',
  /** A list of `pose`: which joint of a mast reads which column. */
  poses: 'd5/149.poses',
} as const

/** Heights every 2 m, from 20 m outside of the tile's south-west corner: site_height() of UberTopo's tests/support/site_bench.h. */
const SAMPLES = 121
const sample = (row: number, column: number) => {
  const z = 5 * wave(column + 70, 151) + 4 * wave(row + 20, 173) + 1.5 * wave(column + 2 * row, 127) + 0.02 * column + 0.03 * row
  return 100 + Math.floor(z * 1000 + 0.5) / 1000
}
/** The ground's height before anything is built on it, near enough to stand a camera on it. */
export const hillsAt = (x: number, y: number) => sample(Math.round((y + 120) / 2), Math.round((x + 120) / 2))

export interface Site {
  ctx: Context
  graph: TextGraph
  /** An object for each part, by its name. All of them show the graph `Site`. */
  objects: Record<Part, Ref>
  /** Milliseconds that the script took to make the graphs. */
  madeMs: number
}

/** Makes the graphs and the six objects. */
export function makeSite(ctx: Context): Site {
  const heights = Float64Array.from({length: SAMPLES * SAMPLES}, (_, i) => sample(Math.floor(i / SAMPLES), i % SAMPLES))
  const hills = {name: 'Hills', rows: SAMPLES, columns: SAMPLES, values: new Uint8Array(heights.buffer)}
  const {block} = cdcc.run(ctx, 'ubertopo.heights.new', hills) as {block: Ref}
  const names = Object.keys(PARTS) as Part[]
  const objects = names.map((name) => [name, (cdcc.run(ctx, 'ubertopo.generated.new', {name}) as {object: Ref}).object])
  const texts = {graph: readText('small_site.graph.txt'), values: readText('small_site.values.txt')}
  const start = performance.now()
  const graph = makeGraphFromText(ctx, {
    ...nameLeaves(texts, {plant: 'd6', species: 'd7', root: 'd13'}),
    outputs: Object.values(PARTS), into: 'graphs["Site"]', grids: {'d13/16.heights': block},
    names: {d1: 'building', d2: 'building for a row', d5: 'compound', d6: 'plant', d7: 'species'},
  })
  const madeMs = performance.now() - start
  for (const name of names) {
    if (name !== 'Site') cdcc.set(ctx, `generated["${name}"].graph`, cdcc.get(ctx, 'graphs["Site"]') as Ref)
    cdcc.set(ctx, `generated["${name}"].output`, PARTS[name])
  }
  return {ctx, graph, objects: Object.fromEntries(objects) as Record<Part, Ref>, madeMs}
}

/** Materials by the names that the graph gives its faces. */
export function paintSite(ctx: Context) {
  paintStand(ctx)
  paint(ctx, 'brick', [0.36, 0.13, 0.075], 0.9)
  paint(ctx, 'concrete', [0.42, 0.41, 0.38], 0.9)
  paint(ctx, 'bitumen', [0.045, 0.045, 0.05], 0.95)
  paint(ctx, 'glass', [0.05, 0.08, 0.1], 0.12)
  paint(ctx, 'wood', [0.3, 0.17, 0.08], 0.7)
  paint(ctx, 'steel', [0.42, 0.44, 0.46], 0.5)
  paint(ctx, 'fence', [0.12, 0.2, 0.15], 0.8)
  paint(ctx, 'gate', [0.75, 0.42, 0.04], 0.6)
  paint(ctx, 'lamp', [0.8, 0.8, 0.76], 0.5)
  paint(ctx, 'camera', [0.75, 0.06, 0.04], 0.5)
}
