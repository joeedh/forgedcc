/**
 * A row of posts by script, for the tests of repeated bodies that are drawn as copies: round posts, detailed enough to be
 * copies when there are 8 or more. Each stands in another turn and leans another way, and every second one is mirrored.
 */
import * as cdcc from 'coredcc-script'
import type {Context, Ref} from 'coredcc-script'

import {ColumnMaker, type Output} from './graph_maker.ts'

/** The object, its block, and the paths of two inputs: the number of posts, where the other posts stay as they are when it
 * changes, and the number of sides of each, which gives every face another number. */
export interface Posts {
  object: Ref
  block: Ref
  count: string
  sides: string
}

/** `count` posts of 2 m, one every 1.5 m along x. `inside` is what their graph says of the space in them. */
export function makePosts(ctx: Context, name: string, count: number, inside = 'solid'): Posts {
  const {object, block} = cdcc.run(ctx, 'ubertopo.generated.new', {name}) as {object: Ref; block: Ref}
  const g = new ColumnMaker(ctx, `graphs["${name}"]`)
  let corners: Output | undefined
  for (const [key, x, y, part] of [['foot', 0, 0, 'foot'], ['edge', 0.2, 0, 'post'], ['top', 0.12, 2, 'top'], ['end', 0, 2, '']] as const) {
    corners = g.add('section_corner.add', 'items', {key, x, y, class: part, ...(corners && {before: corners})})
  }
  const section = g.add('section.make', 'section', {before: corners as Output, closed: false})
  const shape = g.add('revolve', 'shape', {section, segments: 32, material: 'steel'})
  const body = g.add('body.finish', 'body', {shape, inside}, {check: 'quick'})
  const prototype = g.add('proto.make.body', 'prototype', {content: body})

  const rows = g.add('series', 'items', {first: 0, count})
  const row = g.get(rows, 'number')
  const math = (a: Output, op: string, number: number) => g.add('column.math', 'values', {a, number}, {op})
  /** a + b · row */
  const line = (a: number, b: number) => math(math(row, 'mul', b), 'add', a)
  const vectors = (x: Output, y: Output, z: Output) => g.add('column.vec3', 'values', {x, y, z})
  const frame = g.add('column.frame', 'values', {
    at: vectors(line(0, 1.5), line(0, 0.25), line(0, 0)),
    x: vectors(line(1, 0), line(0, 0.4), line(0, 0)),
    z: vectors(line(0.15, 0), line(0.2, -0.05), line(1, 0)),
  })
  const half = math(row, 'div', 2)
  const rest = g.add('column.math', 'values', {a: half, b: g.add('column.floor', 'values', {a: half})}, {op: 'sub'})
  const mirrored = g.add('column.compare', 'flags', {a: rest, number: 0.25}, {op: 'greater'})
  const frames = g.put(g.put(rows, 'frame', frame), 'mirrored', mirrored)
  g.addOutput('items', 'proc.coll', g.add('place.at', 'items', {frames, prototype}))
  const input = (of: Output, name: string) => `${g.path}.nodes[#${of.node}].inputs.${name}`
  return {object, block, count: input(rows, 'count'), sides: input(shape, 'segments')}
}
