/**
 * A power line whose masts are copies of two finished masts, with wires from copy to copy: UberTopo's graph `mast_line_one`
 * (its docs/design/procedural-assembly-copies.md, "The whole line as one object"), made in a document from its text. One object
 * shows all of it, so a click anywhere on the line selects it. The test (mast_line.test.ts) and the pictures
 * (pictures/mast_line.ts) share it.
 */
import * as cdcc from 'coredcc-script'
import type {Context, Ref} from 'coredcc-script'

import {makeGraphFromText, type TextGraph} from './graph_text.ts'
import {paint, readText, replaced} from './stand_maker.ts'

/** The name of the object. It shows the output `line`. */
export const NAME = 'Line'
/** The materials that the graph names, for the plain masts, the towers and the wires. */
export const MATERIALS = {mast: 'steel', tower: 'red steel', wire: 'wire'} as const

/** Where a user would change something: the places of the graph's values, for `TextGraph.at`. */
export const VALUES = {
  /** A list of `waypoint`: the corners of the line. */
  corners: 'd4/1.points',
  /** A list of `text_number`: the angle in degrees between the line and the arms of a mast, by its key. All start at 90. */
  pans: 'd4/6.numbers',
} as const

/** The masts in the order of the line, with the wires from each to the next. A mast without a key stands between two corners. */
export const LINE: {key: string; kind: 'mast' | 'tower'; x: number; y: number; wires: number}[] = [
  {key: 'a', kind: 'mast', x: 0, y: 0, wires: 2},
  {key: '', kind: 'mast', x: 40, y: 0, wires: 2},
  {key: 'b', kind: 'tower', x: 80, y: 0, wires: 6},
  {key: 'c', kind: 'tower', x: 105, y: 20, wires: 2},
  {key: '', kind: 'mast', x: 137.5, y: 30, wires: 2},
  {key: 'd', kind: 'mast', x: 170, y: 40, wires: 2},
  {key: '', kind: 'mast', x: 172.5, y: 65, wires: 2},
  {key: 'e', kind: 'mast', x: 175, y: 90, wires: 0},
]
/** The node that makes the wires. */
const SPAN = 20

export interface MastLine {
  ctx: Context
  graph: TextGraph
  object: Ref
}

/** Makes the graph, its materials and the object. @p radius is that of the wires. */
export function makeMastLine(ctx: Context, radius: number): MastLine {
  /* UberTopo's graph turns each arm by the number of its mast. Here a list has the angles. */
  const graphText = replaced(
    replaced(
      readText('mast_line_one.graph.txt'),
      '  node 6 column.math\n    param op mul\n    a = 5 values\n    b = none\n    number = value\n',
      '  node 6 column.by_text\n    keys = 8 values\n    before = none\n'
    ),
    '  node 8 attr.get\n    param name "key"\n    items = 7 items\n  node 9 ',
    '  node 8 attr.get\n    param name "key"\n    items = 4 items\n  node 9 '
  )
  const angles = ['', 'a', 'b', 'c', 'd', 'e'].map((key) => `  row "${key}" 90\n`).join('')
  const values = replaced(
    replaced(readText('mast_line_one.values.txt'), 'value d4/6.number 23\n', `list d4/6.numbers text_number 6 text number\n${angles}`),
    '  row "pan" "pan" -1 10\n',
    '  row "pan" "pan" 1 0\n'
  )
  const {object} = cdcc.run(ctx, 'ubertopo.generated.new', {name: NAME}) as {object: Ref}
  const graph = makeGraphFromText(ctx, {
    graph: graphText, values, outputs: ['line'], into: `graphs["${NAME}"]`,
    names: {d1: 'mast', d2: 'tower', d3: 'wire ends'},
  })
  cdcc.set(ctx, graph.at(`d4/${SPAN}.radius`), radius)
  cdcc.set(ctx, `generated["${NAME}"].output`, 'line')
  paint(ctx, MATERIALS.mast, [0.42, 0.44, 0.46], 0.5)
  paint(ctx, MATERIALS.tower, [0.5, 0.2, 0.05], 0.6)
  paint(ctx, MATERIALS.wire, [0.03, 0.03, 0.035], 0.6)
  return {ctx, graph, object}
}
