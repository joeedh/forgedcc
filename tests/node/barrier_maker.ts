/**
 * A road in a bend on low hills, with a crash barrier on the outside of it. The barrier's beam and posts follow the road's
 * line through the node `curve.chords`. The test (barrier.test.ts) and the pictures (pictures/barrier.ts) share it. UberTopo's
 * docs/design/procedural-barriers.md, "A crash barrier", explains the nodes.
 */
import * as cdcc from 'coredcc-script'
import type {Context, Ref} from 'coredcc-script'
import {shadeSmooth} from 'forgedcc-script'

import {finish, block, place} from './bent_maker.ts'
import {ColumnMaker, Output} from './graph_maker.ts'
import {paint, wave, type Vec} from './stand_maker.ts'

/** The line's three points. It turns to the left by 60 degrees near the second one. */
export const LINE: [number, number][] = [[-100, -25], [10, -25], [70, -25 + 60 * Math.sqrt(3)]]
export const RADIUS = 55
/** Metres along the line. The beam goes from `from` to `to`, and the first post stands `first` after its start. */
export const ALONG = {from: 55, to: 156, first: 0.5, spacing: 2}
/** Metres to the right of the line: the beam's valleys, its back, which the posts touch, and the backs of the posts. */
export const ASIDE = {valley: 4.65, back: 4.68, postBack: 4.82}
/** Metres above the line. The upper and lower edges of the beam are straight up at its back. */
export const ABOVE = {bottom: 0.44, top: 0.75, postTop: 0.7, postFoot: -0.5}
/** How far the road falls for each metre from its middle, on the lanes. */
export const CROSSFALL = 0.02

/** The ground every 10 m, from 20 m outside of the tile of 120 m. */
const SAMPLES = 17
const hill = (row: number, column: number) => 20 + 2.5 * wave(column + 4, 15) + 1.5 * wave(row + 9, 17)

export interface Barrier {
  /** The objects `Road`, `Beam` and `Posts`, which show one graph. */
  objects: Record<'Road' | 'Beam' | 'Posts', Ref>
  /** Paths of what a user would change. */
  radius: string
  deviation: string
}

export function makeBarrier(ctx: Context): Barrier {
  const heights = Float64Array.from({length: SAMPLES * SAMPLES}, (_, i) => hill(Math.floor(i / SAMPLES), i % SAMPLES))
  const samples = {name: 'Hills', rows: SAMPLES, columns: SAMPLES, values: new Uint8Array(heights.buffer)}
  const {block: hills} = cdcc.run(ctx, 'ubertopo.heights.new', samples) as {block: Ref}
  const made = (name: string) => (cdcc.run(ctx, 'ubertopo.generated.new', {name}) as {object: Ref}).object
  const objects = {Road: made('Road'), Beam: made('Beam'), Posts: made('Posts')}
  const g = new ColumnMaker(ctx, 'graphs["Road"]')
  const pathOf = (of: Output, value: string) => `${g.path}.nodes[#${of.node}].${value}`

  /* The road's line, with the heights of the ground. */
  const terrain = g.add('terrain.grid', 'terrain', {spacing: 10, margin: 2}, {heights: hills})
  const points = LINE.map(([x, y], i) => ({key: 'abc'[i], x, y, radius: i === 1 ? RADIUS : 0, transition: 0}))
  const plan = g.add('curve.alignment', 'curve', {}, {points: points as never})
  const line = g.add('ground.follow', 'curve', {terrain, curve: plan, spacing: 60, above: 0.3})

  /* On each side half of the middle line, the lane, the line at its edge, and the shoulder. */
  const strips: [string, number, number, string][] = [
    ['middle', 0.1, CROSSFALL, 'marking'], ['lane', 3.25, CROSSFALL, 'asphalt'], ['edge', 0.15, CROSSFALL, 'marking'], ['shoulder', 1.7, 0.04, 'gravel'],
  ]
  let lanes: Output | undefined
  for (const side of ['left', 'right']) {
    for (const [name, width, fall, material] of strips) {
      const own = {key: `${side} ${name}`, crossfall: -fall, class: name, material, ...(lanes && {before: lanes})}
      lanes = g.add('road.lane', 'lanes', own, {side, widths: [{key: '0', distance: 0, width}] as never})
    }
  }
  const corridor = g.add('corridor.fit', 'corridor', {terrain, curve: line, lanes: lanes as Output, cut: 2, fill: 2.5, material: 'grass'})
  const ground = g.add('terrain.body', 'body', {terrain, block: 4, material: 'grass'})
  const origin = g.add('frame.make', 'frame', {at: [0, 0, 0]})
  const tile = g.add('proto.make.body', 'prototype', {content: g.add('corridor.place', 'body', {ground, corridor})})
  g.addOutput('road', 'proc.coll', place(g, tile, origin))

  /* The beam: x is the distance to the left of the line, so on the right it is negative. */
  const pieces = g.add('curve.chords', 'curve', {curve: line, from: ALONG.from, to: ALONG.to})
  const {valley, back} = ASIDE
  const outline: [string, number, number, string][] = [
    ['b0', back, ABOVE.bottom, 'back'], ['f0', valley, 0.44, 'beam'], ['f1', 4.6, 0.5, 'beam'], ['f2', valley, 0.58, 'beam'],
    ['f3', valley, 0.61, 'beam'], ['f4', 4.6, 0.69, 'beam'], ['f5', valley, 0.75, 'beam'], ['b1', back, ABOVE.top, 'back'],
  ]
  const corners = outline.map(([key, aside, y, name]) => ({key, x: -aside, y, class: name}))
  const section = g.add('section.make', 'section', {closed: true}, {corners: corners as never})
  const beam = g.add('sweep', 'shape', {section, curve: pieces, material: 'steel'})
  g.addOutput('beam', 'proc.coll', place(g, finish(g, beam, 'solid'), origin))

  /* The posts stand along the same pieces, and not along the road's line. So they touch the beam. */
  const stations = g.add('curve.stations', 'items', {curve: pieces, spacing: ALONG.spacing, anchor: ALONG.first}, {spread: 'exact'})
  const beside = g.add('frame.make', 'frame', {at: [0, -back, ABOVE.postFoot]})
  const stands = g.add('place.turn', 'items', {items: stations, by: beside})
  const deep = ASIDE.postBack - back
  const bar = block(g, [[-0.05, -deep], [0.05, -deep], [0.05, 0], [-0.05, 0]], 1, ABOVE.postTop - ABOVE.postFoot)
  const post = finish(g, g.add('shape.set_faces', 'shape', {shape: bar, faces: postFaces(g, bar)}), 'solid')
  g.addOutput('posts', 'proc.coll', g.add('place.at', 'items', {frames: stands, prototype: post}))

  const problems = cdcc.graphDiagnostics(ctx, g.path)
  if (problems.length > 0) throw new Error(JSON.stringify(problems))
  for (const name of ['Road', 'Beam', 'Posts'] as const) {
    if (name !== 'Road') cdcc.set(ctx, `generated["${name}"].graph`, cdcc.get(ctx, g.path) as Ref)
    cdcc.set(ctx, `generated["${name}"].output`, name.toLowerCase())
  }
  return {objects, radius: pathOf(plan, 'params.points[1].radius'), deviation: pathOf(pieces, 'inputs.deviation')}
}
function postFaces(g: ColumnMaker, shape: Output) {
  const faces = g.add('shape.faces', 'faces', {shape})
  return g.put(faces, 'material', g.add('column.text', 'values', {rows: faces, text: 'post'}))
}

/** Materials by the names that the graph gives its faces, and a beam without visible pieces. */
export function paintBarrier(ctx: Context, {objects}: Barrier) {
  const colors: [string, Vec, number, number][] = [
    ['grass', [0.13, 0.17, 0.055], 1, 0], ['earth', [0.16, 0.1, 0.06], 1, 0], ['asphalt', [0.05, 0.05, 0.055], 0.9, 0], ['marking', [0.7, 0.7, 0.68], 0.8, 0],
    ['gravel', [0.34, 0.31, 0.26], 1, 0], ['steel', [0.6, 0.62, 0.64], 0.4, 0.7], ['post', [0.33, 0.34, 0.35], 0.5, 0.7],
  ]
  for (const [name, color, roughness, metallic] of colors) paint(ctx, name, color, roughness, metallic)
  shadeSmooth(ctx, objects.Beam)
}
