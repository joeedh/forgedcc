/**
 * UberTopo's graph `bridge_and_culvert`, made in a document from its text: a tile of 180 x 90 m with a road that crosses a river on
 * a beam bridge and a brook on a dam, through which the brook flows in a tunnel. The test (bridge.test.ts) and the pictures
 * (pictures/bridge.ts) use it.
 */
import * as cdcc from 'coredcc-script'
import type {Context, Ref} from 'coredcc-script'

import {makeGraphFromText, readGrid, type TextGraph} from './graph_text.ts'
import {paintWater} from './lake_maker.ts'
import {paint, readText} from './stand_maker.ts'

/** The name of each object with the output of the graph that it shows. */
export const PARTS = {Ground: 'tile', Water: 'water', Culvert: 'culvert', Bridge: 'bridge'} as const
export type Part = keyof typeof PARTS

/** Where a user would change something: the places of the graph's values, for `TextGraph.at`. */
export const VALUES = {
  /** Lists of `bend_point`: the corners of each line, with a radius. */
  river: 'd3/12.points', brook: 'd3/13.points', road: 'd3/14.points',
  /** Metres from the brook's highest water to the roof of the tunnel, and the room that the road gets for it. Both change together. */
  freeHeight: 'd3/72.number', culvertRoom: 'd3/45.room',
  /** Metres between the piers at most. */
  span: 'd3/55.most_span',
} as const

export interface Bridges {
  ctx: Context
  graph: TextGraph
  /** An object for each part, by its name. All of them show the graph `Ground`. */
  objects: Record<Part, Ref>
}

/** Makes the graphs and the four objects. */
export function makeBridges(ctx: Context): Bridges {
  const values = readText('bridge_and_culvert.values.txt')
  const {rows, columns, heights} = readGrid(values, 'd3/11.heights')
  const {block} = cdcc.run(ctx, 'ubertopo.heights.new', {name: 'Plain', rows, columns, values: new Uint8Array(heights.buffer)}) as {block: Ref}
  const names = Object.keys(PARTS) as Part[]
  const objects = names.map((name) => [name, (cdcc.run(ctx, 'ubertopo.generated.new', {name}) as {object: Ref}).object])
  const graph = makeGraphFromText(ctx, {
    graph: readText('bridge_and_culvert.graph.txt'), values,
    outputs: Object.values(PARTS), into: 'graphs["Ground"]', grids: {'d3/11.heights': block}, names: {d1: 'pier', d2: 'railing'},
  })
  for (const name of names) {
    if (name !== 'Ground') cdcc.set(ctx, `generated["${name}"].graph`, cdcc.get(ctx, 'graphs["Ground"]') as Ref)
    cdcc.set(ctx, `generated["${name}"].output`, PARTS[name])
  }
  return {ctx, graph, objects: Object.fromEntries(objects) as Record<Part, Ref>}
}

/** Materials by the names that the graph gives its faces. */
export function paintBridges(ctx: Context) {
  paint(ctx, 'grass', [0.13, 0.17, 0.055], 1)
  paint(ctx, 'earth', [0.16, 0.1, 0.06], 1)
  paint(ctx, 'asphalt', [0.05, 0.05, 0.055], 0.9)
  paint(ctx, 'gravel', [0.34, 0.31, 0.26], 1)
  paint(ctx, 'concrete', [0.42, 0.41, 0.38], 0.9)
  paint(ctx, 'steel', [0.42, 0.44, 0.46], 0.5)
  paintWater(ctx)
}
