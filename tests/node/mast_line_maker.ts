/**
 * A power line whose masts are copies of two finished masts, with wires from copy to copy: UberTopo's graph `mast_line`
 * (its docs/design/procedural-assembly-copies.md, "Wires between copies"), made in a document from its text. The test
 * (mast_line.test.ts) and the pictures (pictures/mast_line.ts) share it.
 */
import * as cdcc from 'coredcc-script'
import type {Context, Ref} from 'coredcc-script'

import {makeGraphFromText, type TextGraph} from './graph_text.ts'
import {paint, readText, replaced} from './stand_maker.ts'

/** The name of each object with the output of the graph that it shows. Both have wires, also those to the other kind of mast. */
export const PARTS = {Masts: 'masts', Towers: 'towers'} as const
export type Part = keyof typeof PARTS

/** Where a user would change something: the places of the graph's values, for `TextGraph.at`. */
export const VALUES = {
  /** A list of `waypoint`: the corners of the line. */
  corners: 'd4/1.points',
  /** A list of `text_number`: the angle in degrees between the line and the arms of a mast, by its key. All start at 90. */
  pans: 'd4/6.numbers',
} as const

/** The masts in the order of the line, with the wires from each to the next. A mast without a key stands between two corners. */
export const LINE: {key: string; part: Part; x: number; y: number; wires: number}[] = [
  {key: 'a', part: 'Masts', x: 0, y: 0, wires: 2},
  {key: '', part: 'Masts', x: 40, y: 0, wires: 2},
  {key: 'b', part: 'Towers', x: 80, y: 0, wires: 6},
  {key: 'c', part: 'Towers', x: 105, y: 20, wires: 2},
  {key: '', part: 'Masts', x: 137.5, y: 30, wires: 2},
  {key: 'd', part: 'Masts', x: 170, y: 40, wires: 2},
  {key: '', part: 'Masts', x: 172.5, y: 65, wires: 2},
  {key: 'e', part: 'Masts', x: 175, y: 90, wires: 0},
]
/** The nodes that make wires. */
const SPANS = [23, 25, 27, 29]

export interface MastLine {
  ctx: Context
  graph: TextGraph
  /** Both objects show the graph `Masts`. */
  objects: Record<Part, Ref>
}

/** Makes the graph and the two objects. @p radius is that of the wires. */
export function makeMastLine(ctx: Context, radius: number): MastLine {
  /* UberTopo's graph turns each arm by the number of its mast. Here a list has the angles. */
  const graphText = replaced(
    replaced(
      readText('mast_line.graph.txt'),
      '  node 6 column.math\n    param op mul\n    a = 5 values\n    b = none\n    number = value\n',
      '  node 6 column.by_text\n    keys = 8 values\n    before = none\n'
    ),
    '  node 8 attr.get\n    param name "key"\n    items = 7 items\n  node 9 ',
    '  node 8 attr.get\n    param name "key"\n    items = 4 items\n  node 9 '
  )
  const angles = ['', 'a', 'b', 'c', 'd', 'e'].map((key) => `  row "${key}" 90\n`).join('')
  const values = replaced(
    replaced(readText('mast_line.values.txt'), 'value d4/6.number 23\n', `list d4/6.numbers text_number 6 text number\n${angles}`),
    '  row "pan" "pan" -1 10\n',
    '  row "pan" "pan" 1 0\n'
  )
  const names = Object.keys(PARTS) as Part[]
  const objects = names.map((name) => [name, (cdcc.run(ctx, 'ubertopo.generated.new', {name}) as {object: Ref}).object])
  const graph = makeGraphFromText(ctx, {
    graph: graphText, values, outputs: Object.values(PARTS), into: 'graphs["Masts"]',
    names: {d1: 'mast', d2: 'tower', d3: 'wire ends'},
  })
  for (const node of SPANS) {
    cdcc.set(ctx, graph.at(`d4/${node}.radius`), radius)
    cdcc.set(ctx, graph.at(`d4/${node}.material`), 'wire')
  }
  for (const name of names) {
    if (name !== 'Masts') cdcc.set(ctx, `generated["${name}"].graph`, cdcc.get(ctx, 'graphs["Masts"]') as Ref)
    cdcc.set(ctx, `generated["${name}"].output`, PARTS[name])
  }
  paint(ctx, 'wire', [0.03, 0.03, 0.035], 0.6)
  return {ctx, graph, objects: Object.fromEntries(objects) as Record<Part, Ref>}
}
