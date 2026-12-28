/** What the pictures of generated scenes share: a sun and a sky, a camera, and the times of an edit with its frame. */
import assert from 'node:assert/strict'

import * as cdcc from 'coredcc-script'
import type {Context, Ref} from 'coredcc-script'
import {updateGenerated} from 'forgedcc-script'

import {hostOf, renderer, settings, type RenderSettings} from '../support.ts'

export type Vec = [number, number, number]
export type Camera = RenderSettings & {orthographic: boolean; orthoHeight: number; fovY: number; nearClip: number; farClip: number}
export interface Look {
  from: Vec
  to: Vec
  fovY?: number
  /** Metres from the picture's top to its bottom, for a view without perspective. */
  height?: number
  /** The exposure. A lower number is brighter. */
  ev100?: number
}
export const say = (text: string) => console.log(text)

/** A sun in the south-west and a blue sky. */
export function sunAndSky(ctx: Context) {
  const {object: sun} = cdcc.run(ctx, 'render.light.newObject', {name: 'Sun', kind: 'sun', location: [-60, -80, 85]}, {lastUsed: false}) as {object: Ref}
  cdcc.invoke(ctx, `render.lookAt(object='${sun.text}' target=(0.0, 0.0, 0.0))`)
  cdcc.set(ctx, 'lights["Sun"].angle', 0.0093)
  cdcc.run(ctx, 'render.light.newObject', {name: 'Sky', kind: 'environment'}, {lastUsed: false})
  cdcc.set(ctx, 'lights["Sky"].color', [0.6, 0.78, 1])
  cdcc.set(ctx, 'lights["Sky"].luminance', 9000)
}

export function camera(look: Look, width: number, height: number) {
  const s = settings(width, height) as Camera
  s.lookFrom(...look.from, ...look.to)
  s.cameraFrom = 'settings'
  s.ev100 = look.ev100 ?? 13.6
  s.orthographic = look.height !== undefined
  s.orthoHeight = look.height ?? 10
  s.fovY = look.fovY ?? 0.8
  s.farClip = 6000
  s.nearClip = look.height || look.from[2] > 400 ? 5 : 0.1
  return s
}
export function rendered(ctx: Context, s: RenderSettings) {
  const r = renderer()(hostOf(ctx), s)
  assert.ok(r.status.ok(), r.status.message())
  for (let i = 0; i < r.warningCount(); i++) say(`  warning: ${r.warning(i)}`)
  return r
}

/**
 * The middle of five runs, each after `change`: what the blocks' updates take, and then a frame of 1800 x 1200 that draws the
 * result. Blocks that `group` gives the same name are added up.
 */
export function measure(what: string, look: Look, change: (run: number) => Context, group = (block: string) => block) {
  const all: Record<string, number>[] = []
  for (let run = 0; run < 5; run++) {
    const ctx = change(run)
    const start = performance.now()
    const runs = updateGenerated(ctx)
    const row: Record<string, number> = {all: performance.now() - start}
    const add = (key: string, value: number) => (row[key] = (row[key] ?? 0) + value)
    for (const r of runs) {
      assert.equal(r.state, 'Ready', r.error)
      const name = group(r.name)
      add(`${name} read`, r.translateMs)
      add(`${name} graph`, r.runMs)
      add(`${name} mesh`, r.meshMs)
      add(`${name} nodes`, r.opRuns)
    }
    row.rest = row.all - runs.reduce((sum, r) => sum + r.translateMs + r.runMs + r.meshMs, 0)
    using s = camera(look, 1800, 1200)
    using r = rendered(ctx, s)
    Object.assign(row, {'frame: extract': r.extractMs, 'frame: render': r.renderMs - r.compileMs})
    all.push(row)
  }
  const middle = (key: string) => all.map((row) => row[key] ?? 0).sort((a, b) => a - b)[2].toFixed(1)
  say(`${what}: ${Object.keys(all[4]).map((key) => `${key} ${middle(key)}`).join(', ')}`)
}
