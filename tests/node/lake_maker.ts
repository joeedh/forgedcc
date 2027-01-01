/**
 * The graph `lake_and_river` of UberTopo's plan 11, made in a document from its text: a tile of 400 m with a lake, an island,
 * a river, a road that crosses the river on a dam, and trees. The test (lake.test.ts) and the pictures (pictures/lake.ts) use it.
 */
import * as cdcc from 'coredcc-script'
import type {Context, Ref} from 'coredcc-script'

import {makeGraphFromText, type TextGraph} from './graph_text.ts'
import {paint, paintStand, readText} from './stand_maker.ts'

/** The name of each object with the output of the graph that it shows. */
export const PARTS = {Ground: 'tile', Water: 'water', Trees: 'trees'} as const
export type Part = keyof typeof PARTS

/** Where a user would change something: the places of the graph's values, for `TextGraph.at`. */
export const VALUES = {
  /** The height of the lake's surface in metres. The river's line ends at it. */
  level: 'd6/23.4',
  /** A list of `bend_point`: the corners of the river's line, each with a radius. */
  river: 'd6/20.points',
  /** How many places for trees there are before those near water, the road and other trees go. */
  trees: 'd6/71.1',
} as const

/** Heights every 2 m, from 20 m outside of the tile's south-west corner: lake_height() of UberTopo's tests/support/lake_and_river.h. */
const SAMPLES = 221
function heightAt(x: number, y: number) {
  const wave = (at: number, period: number) => {
    const t = at / period - Math.floor(at / period)
    return 16 * t * t * (1 - t) * (1 - t)
  }
  const [ax, ay, dx, dy] = [70, -30, -330, 90]
  const squared = dx * dx + dy * dy
  const t = Math.min(1, Math.max(0, ((x - ax) * dx + (y - ay) * dy) / squared))
  const px = x - ax - t * dx, py = y - ay - t * dy
  const aside = Math.sqrt(px * px + py * py), up = t * Math.sqrt(squared)
  const z =
    40 + 0.012 * up + 0.045 * (Math.sqrt(aside * aside + 3600) - 60) + 0.8 * wave(x + 230, 130) * wave(y + 260, 170) + 0.25 * wave(x + y + 500, 97)
  return Math.trunc(z * 100 + 0.5) / 100
}

export interface Lake {
  ctx: Context
  graph: TextGraph
  /** An object for each part, by its name. All of them show the graph `Lake`. */
  objects: Record<Part, Ref>
}

/** Makes the graphs and the three objects. */
export function makeLake(ctx: Context): Lake {
  const middle = (SAMPLES - 1) / 2
  const at = (i: number) => heightAt(((i % SAMPLES) - middle) * 2, (Math.floor(i / SAMPLES) - middle) * 2)
  const heights = Float64Array.from({length: SAMPLES * SAMPLES}, (_, i) => at(i))
  const valley = {name: 'Valley', rows: SAMPLES, columns: SAMPLES, values: new Uint8Array(heights.buffer)}
  const {block} = cdcc.run(ctx, 'ubertopo.heights.new', valley) as {block: Ref}
  const names = Object.keys(PARTS) as Part[]
  const objects = names.map((name) => [name, (cdcc.run(ctx, 'ubertopo.generated.new', {name}) as {object: Ref}).object])
  const graph = makeGraphFromText(ctx, {
    graph: readText('lake_and_river.graph.txt'), values: readText('lake_and_river.values.txt'),
    outputs: Object.values(PARTS), into: 'graphs["Ground"]', grids: {'d6/16.heights': block},
    names: {d1: 'water', d2: 'tree', d3: 'places', d4: 'dry places', d5: 'trees'},
  })
  for (const name of names) {
    if (name !== 'Ground') cdcc.set(ctx, `generated["${name}"].graph`, cdcc.get(ctx, 'graphs["Ground"]') as Ref)
    cdcc.set(ctx, `generated["${name}"].output`, PARTS[name])
  }
  return {ctx, graph, objects: Object.fromEntries(objects) as Record<Part, Ref>}
}

/** Materials by the names that the graph gives its faces. */
export function paintLake(ctx: Context) {
  paintStand(ctx)
  paint(ctx, 'leaves', [0.06, 0.13, 0.035], 0.85)
  paintWater(ctx)
}

/** The material `water`: dark and shiny, with small waves as relief. */
export function paintWater(ctx: Context) {
  paint(ctx, 'water', [0.012, 0.03, 0.035], 0.06)
  cdcc.run(ctx, 'render.material.newNetwork', {material: cdcc.get(ctx, 'materials["water"]') as Ref})
  const net = 'materials["water"].network'
  const count = cdcc.get(ctx, `${net}.nodes.length`) as number
  const at = Array.from({length: count}, (_, i) => i).find((i) => cdcc.get(ctx, `${net}.nodes[${i}].type`) === 'render.shader.principled')
  const principled = Number(cdcc.get(ctx, `${net}.nodes[${at}].id`))
  const [noise, bump] = ['noise', 'bump'].map((type) => cdcc.addGraphNode(ctx, net, `render.shader.${type}`))
  /* waves about 0.7 m long and 2 cm high */
  cdcc.set(ctx, `${net}.nodes[#${noise}].inputs.scale`, 1.5)
  cdcc.set(ctx, `${net}.nodes[#${bump}].inputs.distance`, 0.02)
  cdcc.addGraphLink(ctx, net, noise, 'factor', bump, 'height')
  cdcc.addGraphLink(ctx, net, bump, 'normal', principled, 'normal')
}
