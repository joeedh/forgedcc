/**
 * What pictures of a line of masts (mast_line_maker.ts) show: which wires reach a mast, at which insulators they end, and which
 * of them an edit moved. Each mast is drawn from below, where no arm hides its insulators, and at an angle, or a wire would hide
 * the one above it.
 */
import assert from 'node:assert/strict'

import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'
import {pickKey} from 'forgedcc-script'

import {LINE, NAME, type MastLine} from './mast_line_maker.ts'
import {viewFromAbove} from './stand_plants.ts'
import type {Vec} from './stand_maker.ts'
import {hostOf, rendered, renderer, settings, values, type RenderSettings} from './support.ts'

const minus = (a: number[], b: number[]) => a.map((v, i) => v - b[i])
const dot = (a: number[], b: number[]) => a.reduce((sum, v, i) => sum + v * b[i], 0)
const unit = (a: number[]) => a.map((v) => v / Math.hypot(...a))

/** What is made on top of a mast, clicked from above. */
export function clickOn({ctx}: MastLine, index: number) {
  const {x, y, key} = LINE[index]
  const hit = pickKey(ctx, viewFromAbove(x, y, 1, 33), 16.5, 16.5)
  assert.ok(hit, `nothing on the mast ${index} "${key}"`)
  return hit
}

/** The objects of the wires between two masts, clicked from above in the middle of the span. Along the arms the clicks are 2 cm apart. */
export function clickWires({ctx}: MastLine, index: number) {
  const [a, b] = [LINE[index], LINE[index + 1]]
  const [x, y] = [(a.x + b.x) / 2, (a.y + b.y) / 2]
  const [ahead, across] = unit([b.x - a.x, b.y - a.y])
  const view = (i: number) => viewFromAbove(x - across * (i * 0.02 - 2), y + ahead * (i * 0.02 - 2), 1, 33)
  return Array.from({length: 201}, (_, i) => cdcc.pick(ctx, view(i), 16.5, 16.5)[0]?.object).filter((hit) => hit)
}

/** A pixel: which wire or which other part is there, where it is, and how far away. */
interface Seen {
  wire: string
  part: string
  at: Vec
  far: number
}
/** The placements that are insulators, by whether their smallest face has 0.01 m². */
const insulators = new Map<string, boolean>()
function isInsulator(ctx: Context, placement: string): boolean {
  const known = insulators.get(placement)
  if (known !== undefined) return known
  const count = Number(cdcc.get(ctx, `generated["${NAME}"].faces.length`))
  for (let i = 0; i < count; i++) {
    const [of, area] = ['placement', 'area'].map((m) => cdcc.get(ctx, `generated["${NAME}"].faces[${i}].${m}`))
    insulators.set(of as string, insulators.get(of as string) || (area as number) < 0.011)
  }
  return insulators.get(placement) as boolean
}

export type View = (Seen | undefined)[]
/** The top of a mast, 6 m wide. */
function viewMast(line: MastLine, index: number): View {
  const {ctx} = line
  const {x, y} = LINE[index]
  const top = (clickOn(line, index).pick.point as number[])[2]
  const [from, to] = [LINE[Math.max(index - 1, 0)], LINE[Math.min(index + 1, LINE.length - 1)]]
  const [ahead, across] = unit([to.x - from.x, to.y - from.y])
  /* Along the line, half as much to the side, and upwards. */
  const look = unit([ahead - 0.5 * across, across + 0.5 * ahead, 1.2])
  const target = [x, y, top - 1]
  const eye = target.map((v, i) => v - 60 * look[i])
  using s = settings(200, 200) as RenderSettings & {orthographic: boolean; orthoHeight: number; farClip: number}
  s.cameraFrom = 'settings'
  s.faces = s.depth = true
  s.lookFrom(eye[0], eye[1], eye[2], target[0], target[1], target[2])
  s.orthographic = true
  s.orthoHeight = 6
  s.farClip = 500
  using r = rendered(renderer()(hostOf(ctx), s))
  return Array.from({length: r.width * r.height}, (_, i) => {
    const [px, py] = [i % r.width, Math.floor(i / r.width)]
    if (!r.hit(px, py)) return undefined
    const face = r.faceAt(px, py)
    const at = values(r.positionAt(px, py)) as Vec
    const part = face && (/faces\["([^/]+)\//.exec(face) as RegExpExecArray)[1]
    return {wire: face ? '' : r.instanceAt(px, py), part: part && isInsulator(ctx, part) ? part : '', at, far: dot(minus(at, eye), look)}
  })
}
export const viewAll = (line: MastLine) => LINE.map((_, i) => viewMast(line, i))
export const wiresIn = (view: View) => [...new Set(view.flatMap((p) => p?.wire || []))].sort()

/** Where each wire ends at a mast: the middle of the insulator that it touches. */
export function endsIn(view: View): Map<string, Vec> {
  const pointsBy = (name: 'wire' | 'part') => {
    const all = new Map<string, Vec[]>()
    for (const p of view) if (p?.[name]) all.set(p[name], [...(all.get(p[name]) ?? []), p.at])
    return all
  }
  const parts = [...pointsBy('part').values()]
  return new Map([...pointsBy('wire')].map(([wire, points]) => {
    const gaps = parts.map((part) => Math.min(...part.map((a) => Math.min(...points.map((b) => Math.hypot(...minus(a, b)))))))
    const gap = Math.min(...gaps)
    assert.ok(gap < 0.08, `the wire ${wire} ends ${gap} m from the nearest insulator`)
    const part = parts[gaps.indexOf(gap)]
    return [wire, [0, 1, 2].map((k) => part.reduce((sum, p) => sum + p[k], 0) / part.length) as Vec]
  }))
}

/** The wires that aren't where they were. A wire has not moved if the only change is that another wire now hides it (or no longer hides it). */
export function wiresMoved(before: View[], after: View[]): string[] {
  const moved = new Set<string>()
  const check = (p: Seen | undefined, other: Seen | undefined) => {
    if (p?.wire && (!other || other.far > p.far + 1e-3 || (other.wire === p.wire && other.far < p.far - 1e-3))) moved.add(p.wire)
  }
  before.forEach((view, mast) => view.forEach((p, i) => (check(p, after[mast][i]), check(after[mast][i], p))))
  return [...moved].sort()
}

/** The area, the normal and the mast's key of each face, by its key. */
export function facesOfAll({ctx}: MastLine) {
  return new Map(Array.from({length: Number(cdcc.get(ctx, `generated["${NAME}"].faces.length`))}, (_, i) => {
    const [key, mast, area, normal] = ['key', 'copyRowKey', 'area', 'normal'].map((m) => cdcc.get(ctx, `generated["${NAME}"].faces[${i}].${m}`))
    return [key as string, {mast: mast as string, shape: JSON.stringify([area, normal])}] as const
  }))
}
