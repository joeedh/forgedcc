/**
 * A house with an outline of its own, made by script: a ground floor, an upper floor that is set back from it, and a pitched
 * roof. The nodes are `profile.pick`, `profile.inset` and `roof.pitched`, which docs/scripting/procedural-graphs.md explains.
 */
import type {Context} from 'coredcc-script'

import {finish, makeObject, painted, place, raise, type Made} from './bent_maker.ts'
import type {Output} from './graph_maker.ts'
import type {Vec} from './stand_maker.ts'

/** A corner's name, x and y, and the number of its courtyard, or 0 for the outer edge. */
export type Corner = [name: string, x: number, y: number, ring?: number]
/** One wing of 12 by 5 m along x, and one of 6 by 11 m along y. Both begin at the corner `a`. */
export const L_SHAPE: Corner[] = [['a', 0, 0], ['b', 12, 0], ['c', 12, 5], ['d', 6, 5], ['e', 6, 11], ['f', 0, 11]]
/** The height of each of the two floors. */
export const FLOOR = 3

export interface HouseOptions {
  name?: string
  outline?: Corner[]
  /** Metres from the walls of the ground floor to those of the upper one. */
  setback?: number
  kind?: 'gable' | 'hip'
  /** How far the roof rises in 1 m. */
  pitch?: number
  at?: Vec
}
/** `at` of the result takes `distance`, `kind` and `pitch`. */
export function makeOutlinedHouse(ctx: Context, options: HouseOptions = {}): Made {
  const {name = 'House', outline = L_SHAPE, setback = 1, kind = 'gable', pitch = 0.75, at = [0, 0, 0]} = options
  return makeObject(ctx, name, (g) => {
    const corners = outline.map(([corner, x, y, ring = 0]) => ({key: `house ${corner}`, outline: 'house', corner, x, y, ring}))
    const ground = g.add('profile.pick', 'profile', {name: 'house'}, {corners: corners as never})
    const upper = g.add('profile.inset', 'profile', {profile: ground, distance: setback})
    const roofed = g.add('roof.pitched', 'shape', {shape: raise(g, upper, 1, FLOOR, {base: FLOOR}), kind, pitch})
    const frame = g.add('frame.make', 'frame', {at})
    const part = (shape: Output, roof: string) =>
      place(g, finish(g, painted(g, shape, 'concrete', {wall: 'brick', gable: 'brick', roof}), 'empty'), frame)
    return {
      items: [part(raise(g, ground, 1, FLOOR), 'bitumen'), part(roofed, 'tiles')],
      at: (input) => `${g.path}.nodes[#${(input === 'distance' ? upper : roofed).node}].inputs.${input}`,
    }
  })
}
