/**
 * Shapes that a procedural graph twists and bends, made by script: a tower, a terrace of houses, and bars. The test
 * (bent_shapes.test.ts) and the pictures (pictures/bent_shapes.ts) share it. Both ops are explained in UberTopo's
 * docs/design/procedural-buildings.md, and what scripts have to know about them in docs/scripting/procedural-graphs.md.
 */
import * as cdcc from 'coredcc-script'
import type {Context, Ref} from 'coredcc-script'

import {ColumnMaker, Output, type Input} from './graph_maker.ts'
import {paint, type Vec} from './stand_maker.ts'

/** What `shape.twist` or `shape.bend` does to a shape. */
export interface Turn {
  op: 'twist' | 'bend'
  /** Degrees over the whole `extent`. */
  angle: Input
  extent?: Input
  /** 0 lets the op choose, which makes the keys of the faces depend on the angle. */
  bands?: Input
  /** The frame along the shape. Without it, the origin with z up. */
  axis?: Output | {at?: Vec; x?: Vec; z?: Vec}
}
/** Makes the parts that follow a shape. @p change is what the shape got, for `follow`. */
export type Followers = (g: ColumnMaker, change: Turn) => Output[]
export interface Shaped {
  shape: Output
  /** The frame at the end of the axis. */
  end: Output
  /** The paths of the op's inputs, such as `angle`. */
  at(input: string): string
}
/** An object with a graph of its own. */
export interface Made {
  name: string
  object: Ref
  /** The path of an input of the last twist or bend. */
  at(input: string): string
}

const frameOf = (g: ColumnMaker, axis: Turn['axis']) => (!axis || axis instanceof Output ? axis : g.add('frame.make', 'frame', {at: [0, 0, 0], ...axis}))

/** Adds the op to a graph. */
export function turn(g: ColumnMaker, shape: Output, {op, axis, ...values}: Turn): Shaped {
  const frame = frameOf(g, axis)
  const turned = g.add(`shape.${op}`, 'shape', {shape, ...values, ...(frame && {axis: frame})})
  return {shape: turned, end: new Output(turned.node, 'end'), at: (input) => `${g.path}.nodes[#${turned.node}].inputs.${input}`}
}
/** Makes the values of a twist or a bend inputs of the graph, so that the shape and its parts can be linked to the same ones. */
export function shared(g: ColumnMaker, {op, axis, ...values}: Turn): Turn {
  const inputs = Object.entries(values).map(([name, value]) => {
    const input = g.addInput(name, name === 'bands' ? 'int' : 'float')
    cdcc.set(g.ctx, sharedAt(g, name), value as number)
    return [name, input]
  })
  return {op, axis: frameOf(g, axis), ...Object.fromEntries(inputs)}
}
/** The path of a value that `shared` made. */
export const sharedAt = (g: ColumnMaker, input: string) => `${g.path}.inputs["${input}"].default`
/** Moves placed parts as `turn` moves a shape. The output `end` of the result's node is the same as that of the shape. */
export const follow = (g: ColumnMaker, items: Output, {op, axis, ...values}: Turn) =>
  g.add(`place.${op}`, 'items', {items, ...values, ...(axis && {axis: frameOf(g, axis) as Output})})

/** An upright block on an outline, given by its corners counter-clockwise, with storeys of one height. */
export function block(g: ColumnMaker, outline: [number, number][], storeys: number, height: number, parapet = 0): Output {
  let before: Output | undefined
  outline.forEach(([x, y], i) => (before = g.add('corner.add', 'items', {key: 'abcdefgh'[i], x, y, ring: 0, ...(before && {before})})))
  return raise(g, g.add('profile.make', 'profile', {before: before as Output}), storeys, height, {parapet})
}
/** An upright block on a finished outline, a `profile`. Its lowest floor is at the height `base`. */
export function raise(g: ColumnMaker, profile: Output, storeys: number, height: number, {base = 0, parapet = 0} = {}): Output {
  const rows = g.add('series', 'items', {first: 0, count: storeys})
  const same = g.add('column.math', 'values', {a: g.get(rows, 'number'), number: 0}, {op: 'mul'})
  const heights = g.add('column.math', 'values', {a: same, number: height}, {op: 'add'})
  return g.add('extrude', 'shape', {profile, storeys: g.put(rows, 'height', heights), base, parapet})
}
/** A rectangle with its middle at (x, y). */
export const rectangle = (width: number, depth: number, x = 0, y = 0): [number, number][] =>
  [[x - width / 2, y - depth / 2], [x + width / 2, y - depth / 2], [x + width / 2, y + depth / 2], [x - width / 2, y + depth / 2]]

/** The material of each face by its class. `others` is that of a class without one. */
export function painted(g: ColumnMaker, shape: Output, others: string, byClass: Record<string, Input>): Output {
  const faces = g.add('shape.faces', 'faces', {shape})
  const classes = g.get(faces, 'class')
  let material = g.add('column.text', 'values', {rows: faces, text: others})
  for (const [name, value] of Object.entries(byClass)) {
    material = g.choose(g.is(classes, name), {no: material}, value instanceof Output ? {yes: value} : {yes_text: value})
  }
  return g.add('shape.set_faces', 'shape', {shape, faces: g.put(faces, 'material', material)})
}

/** Finishes a shape and makes a part of it. */
export function finish(g: ColumnMaker, shape: Output, inside: 'empty' | 'solid', check: 'quick' | 'full' = 'full'): Output {
  return g.add('proto.make.body', 'prototype', {content: g.add('body.finish', 'body', {shape, inside}, {check})})
}
export const place = (g: ColumnMaker, prototype: Output, frame: Output) => g.add('place.set', 'items', {prototype, frame})

/** An object with an empty graph, which `build` fills. What it returns are the outputs, and the object shows all of them. */
export function makeObject(ctx: Context, name: string, build: (g: ColumnMaker) => {items: Output[]; at: Shaped['at']}): Made {
  const {object} = cdcc.run(ctx, 'ubertopo.generated.new', {name}) as {object: Ref}
  const g = new ColumnMaker(ctx, `graphs["${name}"]`)
  const {items, at} = build(g)
  items.forEach((output, i) => g.addOutput(`part ${i + 1}`, 'proc.coll', output))
  const problems = cdcc.graphDiagnostics(ctx, g.path)
  if (problems.length > 0) throw new Error(`${name}: ${JSON.stringify(problems)}`)
  return {name, object, at}
}

/** Materials by the names that these graphs give their faces. */
export function paintBent(ctx: Context) {
  paint(ctx, 'plaster', [0.62, 0.56, 0.47], 0.9)
  paint(ctx, 'brick', [0.36, 0.13, 0.08], 0.9)
  paint(ctx, 'glass', [0.03, 0.07, 0.11], 0.12)
  paint(ctx, 'frame', [0.75, 0.75, 0.72], 0.6)
  paint(ctx, 'wood', [0.2, 0.09, 0.035], 0.6)
  paint(ctx, 'concrete', [0.42, 0.41, 0.39], 0.9)
  paint(ctx, 'bitumen', [0.05, 0.05, 0.055], 0.95)
  paint(ctx, 'tiles', [0.2, 0.09, 0.06], 0.85)
  paint(ctx, 'iron', [0.09, 0.09, 0.1], 0.45, 0.6)
}

/** Cuts a window into every bay of every wall. `change` can give the rows other values first. */
function withWindows(g: ColumnMaker, shape: Output, sizes: Record<string, number>, depth: number, change = (rows: Output, _walls: Output) => rows) {
  const faces = g.add('shape.faces', 'faces', {shape})
  const walls = g.filter(faces, g.is(g.get(faces, 'class'), 'wall'))
  const openings = change(g.add('layout.grid', 'openings', {walls, ...sizes}), walls)
  return g.add('face.openings', 'shape', {shape, openings, depth})
}

/** A tower of 12 by 9 m about z, with storeys of 3 m and a band for each, so that no floor and no window is cut. */
export const TOWER = {storeys: 8, height: 3}
interface TowerOptions {
  name?: string
  angle?: number
  at?: Vec
  lean?: number
  /** Only for a tower at the origin that doesn't lean. */
  followers?: Followers
}
export function makeTower(ctx: Context, {name = 'Tower', angle = 60, at = [0, 0, 0] as Vec, lean = 0, followers}: TowerOptions = {}): Made {
  return makeObject(ctx, name, (g) => {
    const {storeys, height} = TOWER
    const windows = withWindows(g, block(g, rectangle(12, 9), storeys, height), {spacing: 2, margin: 0.4, width: 1.2, height: 1.7, sill: 0.75}, 0.2)
    let change: Turn = {op: 'twist', angle, extent: storeys * height, bands: storeys}
    if (followers) change = shared(g, change)
    const twist = turn(g, windows, change)
    const bent = lean ? turn(g, twist.shape, {op: 'bend', angle: lean, extent: storeys * height, bands: storeys}) : twist
    const shape = painted(g, bent.shape, 'concrete', {wall: 'plaster', pane: 'glass', reveal: 'frame', roof: 'bitumen'})
    const tower = place(g, finish(g, shape, 'empty'), g.add('frame.make', 'frame', {at}))
    if (followers) return {items: [tower, ...followers(g, change)], at: (input) => sharedAt(g, input)}
    return {items: [tower], at: twist.at}
  })
}

/** Six houses of 6 by 9 m along x, with the street at y = 0, and a band for each window. The axis lies along the street side. */
export const TERRACE = {length: 36, depth: 9, storeys: 3, bands: 12}
interface TerraceOptions {
  angle?: number
  at?: Vec
  roof?: boolean
  /** Only for a terrace at the origin. */
  followers?: Followers
}
export function makeTerrace(ctx: Context, {angle = 60, at = [0, 0, 0] as Vec, roof = false, followers}: TerraceOptions = {}): Made {
  return makeObject(ctx, 'Terrace', (g) => {
    const {length, depth, storeys, bands} = TERRACE
    let shape = block(g, [[0, 0], [length, 0], [length, depth], [0, depth]], storeys, 3, roof ? 0 : 0.6)
    if (roof) shape = g.add('roof.pitched', 'shape', {shape, kind: 'gable', pitch: 0.7})
    /* Put a ground-floor door in every second bay on the street side. */
    shape = withWindows(g, shape, {spacing: 3, margin: 0, width: 1.2, height: 1.5, sill: 0.9}, 0.15, (rows, walls) => {
      const wall = g.add('attr.join', 'items', {items: rows, from: walls}, {by: 'wall', prefix: 'wall_'})
      const street = g.logic('and', g.is(g.get(wall, 'wall_corner'), 'a'), g.equal(g.get(wall, 'wall_number'), 0))
      const half = g.add('column.math', 'values', {a: g.get(rows, 'number'), number: 0.5}, {op: 'mul'})
      const door = g.logic('and', street, g.add('column.compare', 'flags', {a: half, b: g.add('column.floor', 'values', {a: half})}, {op: 'equal'}))
      const none = g.add('column.text', 'values', {rows, text: 'window'})
      let doors = g.put(rows, 'class', g.choose(door, {no: none}, {yes_text: 'door'}))
      doors = g.put(doors, 'y', g.choose(door, {no: g.get(rows, 'y')}, {yes_number: 0.05}))
      return g.put(doors, 'height', g.choose(door, {no: g.get(rows, 'height')}, {yes_number: 2.35}))
    })
    let change: Turn = {op: 'bend', angle, extent: length, bands, axis: {x: [0, 1, 0], z: [1, 0, 0]}}
    if (followers) change = shared(g, change)
    const bend = turn(g, shape, change)
    /* The houses are brick and plaster in turns. Four bands are a pair of them. */
    const pairs = g.add('column.math', 'values', {a: g.get(g.add('shape.faces', 'faces', {shape: bend.shape}), 'band'), number: 0.25}, {op: 'mul'})
    const rest = g.add('column.math', 'values', {a: pairs, b: g.add('column.floor', 'values', {a: pairs})}, {op: 'sub'})
    const wall = g.choose(g.add('column.compare', 'flags', {a: rest, number: 0.4}, {op: 'less'}), {no_text: 'plaster'}, {yes_text: 'brick'})
    const done = painted(g, bend.shape, 'concrete', {
      wall, parapet: wall, gable: wall, window: 'glass', door: 'wood', reveal: 'frame', roof: roof ? 'tiles' : 'bitumen',
    })
    const terrace = place(g, finish(g, done, 'empty'), g.add('frame.make', 'frame', {at}))
    if (followers) return {items: [terrace, ...followers(g, change)], at: (input) => sharedAt(g, input)}
    return {items: [terrace], at: bend.at}
  })
}

/** An upright iron bar. Its outline can lie beside the axis, which makes a corkscrew of it. */
export function makeBar(ctx: Context, name: string, outline: [number, number][], length: number, change: Turn, at: Vec = [0, 0, 0]): Made {
  return makeObject(ctx, name, (g) => {
    const turned = turn(g, block(g, outline, 1, length), change)
    const part = finish(g, painted(g, turned.shape, 'iron', {}), 'solid')
    return {items: [place(g, part, g.add('frame.make', 'frame', {at}))], at: turned.at}
  })
}
