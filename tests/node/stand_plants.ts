/**
 * The plants of the graph `stand` (stand_maker.ts) as they are shown: which prototype each is, where it stands and its size.
 * A script can't read a placement's size, so picks measure it: a face's area grows with the square of the size, and the
 * planes of three faces round the tip meet in the tip. The numbers of the graph then say what a cut through a plant is like.
 */
import assert from 'node:assert/strict'

import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'
import {pickKey} from 'forgedcc-script'

import {readNumbers, type Species, type Tile, type Vec} from './stand_maker.ts'
import {values, type RenderResult} from './support.ts'

/** The sides of each plant. */
const SIDES = 16
/** An outline's corners from the foot to the tip: distance from the axis, and height. */
export type Outline = [radius: number, height: number][]
export interface Plant {
  /** The id of its placement, which its faces' keys begin with, and its key as a copy. */
  placement: string
  copy: string
  species: Species
  /** Its prototype, such as `oak 2`. */
  kind: string
  outline: Outline
  /** Where its frame is, on the ground. */
  at: Vec
  size: number
  /** The direction of one of its 16 edges, from 0 to 1/16 of a turn, in radians. */
  turn: number
}

/** The outlines of the nine prototypes by name, from the graph's numbers. */
export function outlines(tile: Tile): Map<string, Outline> {
  const text = readNumbers(tile)
  const found = new Map<string, Outline>()
  for (const [i, species] of ['oak', 'pine', 'hazel'].entries()) {
    for (let shape = 1; shape <= 3; shape++) {
      const [, rows] = new RegExp(`list d9/${6 + i}${shape}\\.corners .*\\n((?:  row .*\\n)+)`).exec(text) as RegExpExecArray
      found.set(`${species} ${shape}`, Array.from(rows.matchAll(/row "\w+" (\S+) (\S+)/g), ([, r, h]) => [Number(r), Number(h)]))
    }
  }
  return found
}

/** A view from above on a square around (x, y), for picks. A pixel is `size / pixels` wide. */
export const viewFromAbove = (x: number, y: number, size: number, pixels: number): cdcc.ViewSpec => ({
  viewport: [0, 0, pixels, pixels],
  view: [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -x, -y, -400, 1],
  proj: [2 / size, 0, 0, 0, 0, 2 / size, 0, 0, 0, 0, -0.0025, 0, 0, 0, 0, 1],
  ortho: true,
})

/** The copies in a picture from above, with the highest pixel of each: its tip, near enough. */
export function tipsIn(r: RenderResult): Map<string, Vec> {
  const tips = new Map<string, Vec>()
  for (let y = 0; y < r.height; y++) {
    for (let x = 0; x < r.width; x++) {
      const copy = r.instanceAt(x, y)
      if (!copy) continue
      const at = values(r.positionAt(x, y)) as Vec
      const best = tips.get(copy)
      if (!best || at[2] > best[2]) tips.set(copy, at)
    }
  }
  return tips
}

const cross = (a: number[], b: number[]) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
const dot = (a: number[], b: number[]) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
/** Where three planes meet, each given by a point and its normal. */
function meeting(planes: {point: number[]; normal: number[]}[]): Vec {
  const [a, b, c] = planes.map((p) => p.normal)
  const across = [cross(b, c), cross(c, a), cross(a, b)]
  const whole = dot(a, across[0])
  assert.ok(Math.abs(whole) > 1e-6, 'three faces of a tip that meet in a line')
  return [0, 1, 2].map((k) => planes.reduce((sum, p, i) => sum + dot(p.point, p.normal) * across[i][k], 0) / whole) as Vec
}
/** The area of one of the 16 faces between two corners of an outline, at the size 1. */
function faceArea([r0, h0]: [number, number], [r1, h1]: [number, number]) {
  const half = Math.PI / SIDES
  return (r0 + r1) * Math.sin(half) * Math.hypot((r1 - r0) * Math.cos(half), h1 - h0)
}

/** Measures the plant whose tip is near `tip`. `copy` is its key, which every pick has to find. */
export function measurePlant(ctx: Context, kinds: Map<string, Outline>, copy: string, tip: Vec): Plant {
  const pickAt = (x: number, y: number) => {
    const found = pickKey(ctx, viewFromAbove(x, y, 2, 100), 50, 50)
    assert.equal(found?.pick.instanceKey, copy, `another plant than ${copy} at ${x} ${y}`)
    const {key, path, pick} = found as NonNullable<typeof found>
    return {placement: key.split('/')[0], area: cdcc.get(ctx, `${path}.area`) as number, path, point: pick.point, normal: pick.normal}
  }
  const around = (center: number[], radius: number, turns: number) =>
    pickAt(center[0] + radius * Math.cos(turns * 2 * Math.PI), center[1] + radius * Math.sin(turns * 2 * Math.PI))
  const near = [0.03, 0.36, 0.7].map((turns) => around(tip, 0.2, turns))
  const top = meeting(near)
  const species = (cdcc.get(ctx, `${near[0].path}.material`) as string).split(' ')[0] as Species
  /* Each of the species' prototypes would have another size. The face that is seen farther out tells which is right. */
  const guesses = [1, 2, 3].map((shape) => {
    const kind = `${species} ${shape}`
    const outline = kinds.get(kind) as Outline
    const size = Math.sqrt(near[0].area / faceArea(outline[5], outline[6]))
    const lower = species === 'pine' ? 3 : 4
    const outer = around(top, ((outline[lower][0] + outline[5][0]) / 2) * size, 0.1)
    return {kind, outline, size, wrong: Math.abs(outer.area / (faceArea(outline[lower], outline[lower + 1]) * size * size) - 1)}
  })
  const {kind, outline, size, wrong} = guesses.reduce((a, b) => (b.wrong < a.wrong ? b : a))
  assert.ok(wrong < 2e-3, `${species} ${copy}: no prototype fits, ${wrong}`)
  /* The middle of a face is half a side beside an edge. */
  const side = (2 * Math.PI) / SIDES
  const turn = (((Math.atan2(near[0].normal[1], near[0].normal[0]) + side / 2) % side) + side) % side
  return {placement: near[0].placement, copy, species, kind, outline, at: [top[0], top[1], top[2] - outline[6][1] * size], size, turn}
}

/** Where the outline crosses a height above the plant's frame: distances from the axis, the largest first. A pine has up to
 * three, because its skirts hang down. The plant is solid inside of the first, hollow inside of the second and so on. */
function crossings({outline, size}: Plant, height: number) {
  const h = height / size
  const found: number[] = []
  for (let i = 1; i < outline.length - 1; i++) {
    const [[r0, h0], [r1, h1]] = [outline[i], outline[i + 1]]
    if (h0 <= h !== h1 <= h) found.push(size * (r0 + ((r1 - r0) * (h - h0)) / (h1 - h0)))
  }
  return found.sort((a, b) => b - a)
}
const alternating = (numbers: number[]) => numbers.reduce((sum, n, i) => sum + (i % 2 ? -n : n), 0)

/** The area in which the level plane at `z` cuts the plant. */
export function levelCut(plant: Plant, z: number) {
  const polygon = (radius: number) => (SIDES / 2) * Math.sin((2 * Math.PI) / SIDES) * radius ** 2
  return alternating(crossings(plant, z - plant.at[2]).map(polygon))
}

/** The area in which the upright plane at `x` cuts the plant, added up from thin strips. */
export function uprightCut(plant: Plant, x: number, strips = 4000) {
  const off = x - plant.at[0]
  /* How long the line at `off` is in the level polygon with this radius. */
  const chord = (radius: number) => {
    const ends: number[] = []
    const corner = (k: number) => [Math.cos, Math.sin].map((f) => radius * f(plant.turn + (k * 2 * Math.PI) / SIDES))
    for (let k = 0; k < SIDES; k++) {
      const [[x0, y0], [x1, y1]] = [corner(k), corner(k + 1)]
      if (x0 <= off !== x1 <= off) ends.push(y0 + ((y1 - y0) * (off - x0)) / (x1 - x0))
    }
    return ends.length === 2 ? Math.abs(ends[0] - ends[1]) : 0
  }
  const [low, high] = [plant.outline[0][1], plant.outline[plant.outline.length - 1][1]].map((h) => h * plant.size)
  const step = (high - low) / strips
  return step * Array.from({length: strips}, (_, i) => alternating(crossings(plant, low + (i + 0.5) * step).map(chord))).reduce((a, b) => a + b)
}
