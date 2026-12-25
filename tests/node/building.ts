/**
 * The building G1 by script: the graph `site` with the outline of an L and one group, and the graph `building`, which is
 * the group. It is `building_recipe()` in UberTopo's tests/dcc/proc_building_proof.h, whose nodes
 * docs/design/procedural-buildings.md in that repository explains.
 */
import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'

import {ColumnMaker, GraphMaker, Output, type Input} from './graph_maker.ts'

/** The group's inputs: the type of each, and what the building gets. The outline comes from the graph. */
const INPUTS: Record<string, [type: string, value: number | string]> = {
  storeys: ['int', 3], ground_height: ['float', 3.5], storey_height: ['float', 3], parapet: ['float', 0.9],
  door_corner: ['string', 'a'], door_at: ['float', 0.25], door_width: ['float', 1.1], door_height: ['float', 2.2],
  window_spacing: ['float', 2.5], window_margin: ['float', 0.5], window_width: ['float', 1.2],
  window_height: ['float', 1.4], window_sill: ['float', 0.9], tall_share: ['float', 0.5], tall_height: ['float', 2.1],
  tall_sill: ['float', 0.2], seed: ['int', 1], reveal: ['float', 0.15], open_storey: ['int', -1],
  wall_material: ['string', 'brick'], wall_thickness: ['float', 0.36], floor_thickness: ['float', 0.25],
  detail: ['int', 1],
}

/** The corners of an L, turned by the angle whose cosine is 35/37. */
function addOutline(site: GraphMaker) {
  const corners = {a: [0, 0], b: [12, 0], c: [12, 5], d: [5, 5], e: [5, 11], f: [0, 11]}
  let before: Output | undefined
  for (const [key, [x, y]] of Object.entries(corners)) {
    const at = {x: (35 * x - 12 * y) / 37 + 100.25, y: (12 * x + 35 * y) / 37 - 40.5}
    before = site.add('corner.add', 'items', {key, ...at, ring: 0, ...(before && {before})})
  }
  return before as Output
}

/** The materials and thicknesses of the faces by their class, and the body that is placed. */
function addFinish(g: ColumnMaker, shape: Output, frame: Output, wallMaterial: Input, wallThickness: Input, floorThickness: Input) {
  const faces = g.add('shape.faces', 'faces', {shape})
  const classes = g.get(faces, 'class')
  const wall = g.any(classes, ['wall', 'parapet', 'gable'])
  const reveal = g.is(classes, 'reveal')
  const glass = g.any(classes, ['window', 'tall_window'])
  const door = g.is(classes, 'door')
  const roof = g.is(classes, 'roof')
  let material = g.choose(g.logic('or', wall, reveal), {no_text: 'concrete'}, {yes_text: wallMaterial})
  for (const [rows, name] of [[roof, 'bitumen'], [glass, 'glass'], [door, 'wood']] as const) {
    material = g.choose(rows, {no: material}, {yes_text: name})
  }
  let thickness = g.choose(wall, {no_number: floorThickness}, {yes_number: wallThickness})
  for (const [rows, metres] of [[reveal, 0], [glass, 0.02], [door, 0.05]] as const) {
    thickness = g.choose(rows, {no: thickness}, {yes_number: metres})
  }
  const rows = g.put(g.put(faces, 'material', material), 'thickness', thickness)
  const done = g.add('shape.set_faces', 'shape', {shape, faces: rows})
  const body = g.add('body.finish', 'body', {shape: done}, {check: 'quick'})
  const prototype = g.add('proto.make.body', 'prototype', {content: body})
  g.addOutput('items', 'proc.coll', g.add('place.set', 'items', {prototype, frame}))
  g.addOutput('bent', 'int', new Output(body.node, 'bent'))
}

/** The graph of the group. */
export function makeBuildingGroup(ctx: Context) {
  GraphMaker.make(ctx, 'building')
  const g = new ColumnMaker(ctx, 'graphs["building"]')
  const outline = g.addInput('outline', 'proc.corner')
  const at = Object.fromEntries(Object.entries(INPUTS).map(([name, [type]]) => [name, g.addInput(name, type)]))

  /* the block */
  const plan = g.add('profile.make', 'profile', {before: outline})
  const profile = g.add('frame.fit', 'profile', {profile: plan})
  const frame = new Output(profile.node, 'frame')
  const rows = g.add('series', 'items', {first: 0, count: at.storeys})
  const isGround = g.equal(g.get(rows, 'number'), 0)
  const storeys = g.put(rows, 'height', g.choose(isGround, {no_number: at.storey_height}, {yes_number: at.ground_height}))
  const block = g.add('extrude', 'shape', {profile, storeys, base: 0, parapet: at.parapet})

  /* the walls, and the one with the door */
  const faces = g.add('shape.faces', 'faces', {shape: block})
  const walls = g.filter(faces, g.is(g.get(faces, 'class'), 'wall'))
  const onGround = g.equal(g.get(walls, 'number'), 0)
  const doorWall = g.filter(walls, g.logic('and', onGround, g.is(g.get(walls, 'corner'), at.door_corner)))
  const otherWalls = new Output(doorWall.node, 'rest')

  /* the windows, of two kinds */
  const grid = g.add('layout.grid', 'openings', {
    walls: otherWalls, spacing: at.window_spacing, margin: at.window_margin, width: at.window_width,
    height: at.window_height, sill: at.window_sill,
  })
  const low = g.add('choice.add', 'items', {item: 'window', weight: 1})
  const kinds = g.add('choice.add', 'items', {item: 'tall_window', weight: at.tall_share, before: low})
  const kind = g.add('random.pick', 'values', {items: grid, seed: at.seed, before: kinds}, {name: 'window'})
  const tall = g.is(kind, 'tall_window')
  let windows = g.put(grid, 'class', kind)
  windows = g.put(windows, 'y', g.choose(tall, {no: g.get(grid, 'y')}, {yes_number: at.tall_sill}))
  windows = g.put(windows, 'height', g.choose(tall, {no: g.get(grid, 'height')}, {yes_number: at.tall_height}))
  const ofWall = g.add('attr.join', 'items', {items: grid, from: walls}, {by: 'wall', prefix: 'wall_'})
  windows = g.put(windows, 'open', g.equal(g.get(ofWall, 'wall_number'), at.open_storey))

  /* the door: the first bay of a grid, moved to its place */
  const bays = g.add('layout.grid', 'openings', {
    walls: doorWall, spacing: at.door_width, margin: 0, width: at.door_width, height: at.door_height, sill: 0.02,
  })
  const first = g.filter(bays, g.equal(g.get(bays, 'number'), 0))
  const withWall = g.add('attr.join', 'items', {items: first, from: walls}, {by: 'wall', prefix: 'wall_'})
  const middle = g.add('column.math', 'values', {a: g.get(withWall, 'wall_length'), number: at.door_at}, {op: 'mul'})
  let door = g.put(first, 'x', middle)
  door = g.put(door, 'class', g.add('column.text', 'values', {rows: door, text: 'door'}))

  const withWindows = g.add('face.openings', 'shape', {shape: block, openings: windows, depth: at.reveal})
  const withDoor = g.add('face.openings', 'shape', {shape: withWindows, openings: door, depth: at.reveal})
  const detailed = g.add('math.compare', 'flag', {a: at.detail, b: 0}, {op: 'greater'})
  const shape = g.add('switch.shape', 'value', {choice: detailed, no: block, yes: withDoor})
  addFinish(g, shape, frame, at.wall_material, at.wall_thickness, at.floor_thickness)
  return g
}

/** An object with a block and a graph of its own, all three named @p name, in which one group makes the building. */
export function makeBuilding(ctx: Context, name: string, group: GraphMaker) {
  const made = cdcc.run(ctx, 'ubertopo.generated.new', {name}) as {object: cdcc.Ref; block: cdcc.Ref; graph: cdcc.Ref}
  const site = new GraphMaker(ctx, `graphs["${name}"]`)
  const values = Object.fromEntries(Object.entries(INPUTS).map(([input, [, value]]) => [input, value]))
  const building = site.addGroup(group, {outline: addOutline(site), ...values})
  site.addOutput('items', 'proc.coll', building.output('items'))
  site.addOutput('bent', 'int', building.output('bent'))
  return {...made, site, building}
}
