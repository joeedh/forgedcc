/**
 * The graph `stand` of UberTopo's plan 8, a generated wood with a road, made in a document from its text. The test
 * (stand.test.ts) and the pictures (pictures/stand.ts) share it.
 */
import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {join} from 'node:path'

import * as cdcc from 'coredcc-script'
import type {Context, Ref} from 'coredcc-script'

import {makeGraphFromText} from './graph_text.ts'

const root = process.env.FORGEDCC_ROOT ?? '.'
const readText = (name: string) => readFileSync(join(root, 'extern/UberTopo/source/ubertopo/tests/data/proc', name), 'utf8')

export type Vec = [number, number, number]
export const SPECIES = ['oak', 'pine', 'hazel'] as const
export type Species = (typeof SPECIES)[number]
export interface Tile {
  /** Its file of values, and what is different in it: lines, and what stands there instead. */
  values: string
  changes?: [string, string][]
  /** Its side in metres, and its samples with a margin of 10 on each side. */
  side: number
  samples: number
  /** The two ends of the power line. */
  line: [number, number][]
}
export const SMALL: Tile = {values: 'stand.values.txt', side: 600, samples: 141, line: [[-250, -295], [-60, 295]]}
export const LARGE: Tile = {values: 'stand.large.values.txt', side: 2000, samples: 421, line: [[-830, -990], [-200, 990]]}
/** For tests: 100 m with a bend of the road, a small clearing and the power line at the edge. Each species has one shape, so
 * that it has enough plants to be drawn as copies. */
export const TINY: Tile = {
  values: 'stand.values.txt', side: 100, samples: 41, line: [[-49, -60], [-45, 60]],
  changes: [
    /* the road, the tile, the outline, the clearing and the power line */
    ['"a" -360 -130 0 0', '"a" -90 -30 0 0'], ['"b" -110 -60 140 40', '"b" -20 -12 60 10'],
    ['"c" 110 80 140 40', '"c" 25 10 60 10'], ['"d" 360 70 0 0', '"d" 90 22 0 0'],
    ['"a" -300 -300 0', '"a" -50 -50 0'], ['"b" 300 -300 0', '"b" 50 -50 0'], ['"c" 300 300 0', '"c" 50 50 0'], ['"d" -300 300 0', '"d" -50 50 0'],
    ['"a" -280 -290 0', '"a" -47 -48 0'], ['"b" 270 -280 0', '"b" 47 -48 0'], ['"c" 290 120 0', '"c" 48 30 0'],
    ['"d" 180 285 0', '"d" 38 48 0'], ['"e" -285 270 0', '"e" -48 47 0'],
    ['"a" 60 -150 0', '"a" 20 -35 0'], ['"b" 110 -165 0', '"b" 28 -38 0'], ['"c" 150 -130 0', '"c" 34 -34 0'],
    ['"d" 140 -80 0', '"d" 33 -26 0'], ['"e" 90 -70 0', '"e" 26 -24 0'], ['"f" 55 -105 0', '"f" 19 -29 0'],
    ['"a" -250 -295 0', '"a" -49 -60 0'], ['"b" -60 295 0', '"b" -45 60 0'],
    ['"2" 1', '"2" 0'], ['"3" 1', '"3" 0'],
  ],
}

/* ---- The ground: large_height() of UberTopo's tests/support/proc_terrain_proof.h ---- */

function wave(at: number, period: number) {
  const t = (at % period) / period
  return 16 * t * t * (1 - t) * (1 - t)
}
const sample = (row: number, column: number) =>
  200 + 26 * wave(column + 60, 210) + 30 * wave(row + 100, 250) + 9 * wave(column + row, 113) + 4 * wave(2 * column + 900 - row, 97)

/** The ground's height between the samples, near enough to stand a camera on it. */
export function groundAt(tile: Tile, x: number, y: number) {
  const [column, row] = [x, y].map((v) => (v + tile.side / 2) / 5 + 10)
  const [c, r] = [Math.floor(column), Math.floor(row)]
  const [u, v] = [column - c, row - r]
  return (1 - v) * ((1 - u) * sample(r, c) + u * sample(r, c + 1)) + v * ((1 - u) * sample(r + 1, c) + u * sample(r + 1, c + 1))
}

/* ---- The document ---- */

/** Replaces the only place in `text` that has `from`. */
function replaced(text: string, from: string, to: string) {
  assert.equal(text.split(from).length, 2, `'${from}' has to be there once`)
  return text.replace(from, () => to)
}

/** The numbers of a tile's graph, as text. */
export function readNumbers(tile: Tile) {
  return (tile.changes ?? []).reduce((text, [from, to]) => replaced(text, `  row ${from}\n`, `  row ${to}\n`), readText(tile.values))
}

/** The texts with leaves of another name for each species. With `only`, plants of one species. */
function standTexts(tile: Tile, only?: Species) {
  let graph = readText('stand.graph.txt')
  let numbers = readNumbers(tile)
  if (only) graph = replaced(graph, '    items = in 1\n    flags = 113 flags\n', '    items = in 1\n    flags = 122 flags\n')
  /* The groups `plant` and `species` get an input for the leaves' material. */
  graph = replaced(graph, '  in 3 connector "connectors"\n', '  in 3 connector "connectors"\n  in 4 string "leaves"\n')
  graph = replaced(graph, '    yes_text = value\n', '    yes_text = in 4\n')
  graph = replaced(graph, '  in 8 int "segments"\n', '  in 8 int "segments"\n  in 9 string "leaves"\n')
  graph = graph.replaceAll('    2 = in 8\n    3 = none\n', '    2 = in 8\n    3 = none\n    4 = in 9\n')
  SPECIES.forEach((name, i) => {
    const next = i < 2 ? `  node ${92 + i} group d2\n` : '  node 101 group d3\n    1 = 51 profile\n'
    graph = replaced(graph, `    8 = value\n${next}`, `    8 = value\n    9 = value\n${next}`)
    numbers = replaced(numbers, `value d9/${91 + i}.8 16\n`, `value d9/${91 + i}.8 16\nvalue d9/${91 + i}.9 "${name} leaves"\n`)
  })
  if (only) {
    const nodes = ['node 120 attr.get', '  param name "species"', '  items = in 1', 'node 121 column.is', '  a = 120 values', '  text = value']
    nodes.push('node 122 logic', '  param kind and', '  a = 113 flags', '  b = 121 flags', '')
    graph = replaced(graph, '  node 103 query.inside\n', nodes.map((n) => n && `  ${n}\n`).join('') + '  node 103 query.inside\n')
    numbers = replaced(numbers, 'value d4/101.size 60\n', `value d4/101.size 60\nvalue d4/121.text "${only}"\n`)
  }
  return {graph, values: numbers}
}

/** Two objects that show one graph: `Ground` its tile, and `Stand` its plants. The graph has the record of the stand too. */
export function makeStand(ctx: Context, tile: Tile, only?: Species) {
  const heights = new Float64Array(tile.samples * tile.samples)
  for (let r = 0; r < tile.samples; r++) for (let c = 0; c < tile.samples; c++) heights[r * tile.samples + c] = sample(r, c)
  const bytes = new Uint8Array(heights.buffer)
  const {block} = cdcc.run(ctx, 'ubertopo.heights.new', {name: 'Hills', rows: tile.samples, columns: tile.samples, values: bytes}) as {block: Ref}
  const stand = cdcc.run(ctx, 'ubertopo.generated.new', {name: 'Stand'}) as {object: Ref; graph: Ref}
  const ground = cdcc.run(ctx, 'ubertopo.generated.new', {name: 'Ground'}) as {object: Ref}
  const names = {d1: 'plant', d2: 'species', d3: 'seedlings', d4: 'masks', d5: 'shapes', d6: 'placing', d7: 'per hectare', d8: 'record'}
  const start = performance.now()
  const graph = makeGraphFromText(ctx, {
    ...standTexts(tile, only), outputs: ['tile', 'plants', 'stand', 'species', 'layers'], into: 'graphs["Stand"]', grids: {'d9/16.heights': block}, names,
  })
  const madeMs = performance.now() - start
  cdcc.set(ctx, 'generated["Ground"].graph', cdcc.get(ctx, 'graphs["Stand"]') as Ref)
  cdcc.set(ctx, 'generated["Ground"].output', 'tile')
  cdcc.set(ctx, 'generated["Stand"].output', 'plants')
  return {stand: stand.object, ground: ground.object, graph, madeMs}
}

/** Materials by the names that the graph gives its faces. */
export function paintStand(ctx: Context) {
  const paint = (name: string, baseColor: Vec, roughness: number) => cdcc.run(ctx, 'render.material.new', {name, baseColor, roughness}, {lastUsed: false})
  paint('grass', [0.13, 0.17, 0.055], 1)
  paint('earth', [0.16, 0.1, 0.06], 1)
  paint('asphalt', [0.05, 0.05, 0.055], 0.9)
  paint('gravel', [0.34, 0.31, 0.26], 1)
  paint('bank', [0.2, 0.15, 0.08], 1)
  paint('bark', [0.13, 0.085, 0.055], 0.95)
  paint('oak leaves', [0.075, 0.16, 0.03], 0.85)
  paint('pine leaves', [0.025, 0.085, 0.045], 0.85)
  paint('hazel leaves', [0.2, 0.27, 0.05], 0.85)
}
