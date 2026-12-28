/**
 * What the suites share: forgedcc.node loaded through coredcc's TS layer, a document's session, and
 * forgedcc::render's types, which are bound only with FORGEDCC_GPU and so are declared here.
 */
import assert from 'node:assert/strict'
import {appendFileSync} from 'node:fs'
import {createRequire} from 'node:module'
import {beforeEach} from 'node:test'

import {getBindingBackend} from '@litestl/typescript-runtime'

import * as cdcc from 'coredcc-script'
import {Session, type Context} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'

export {pngPixels} from './png.ts'

/* Where each suite is, for run.mjs to print if it hangs. Written at once: node:test's own report of a case can
 * stay unwritten while native code blocks the process. */
const progress = (what: string) => {
  const file = process.env.FORGEDCC_PROGRESS
  if (file) appendFileSync(file, `${new Date().toISOString()} pid ${process.pid}: ${what}\n`)
}
progress('loading the addon')
beforeEach((t) => progress(`case: ${'name' in t ? t.name : '?'}`))
process.on('exit', () => progress('exiting'))

export const addonPath = process.env.FORGEDCC_ADDON as string
export const addon = createRequire(import.meta.url)(addonPath) as {kind: string; bindingKeys(): string[]}
cdcc.load(addon)

export const open = () => {
  const host = fd.newDocument() as Host
  return new Session(host, fd.context(host) as Context)
}
export const hostOf = (ctx: Context) => (ctx as unknown as {__host: Host}).__host
export const ok = (st: {ok(): boolean; message(): string} & Disposable) => {
  try {
    assert.ok(st.ok(), st.message())
  } finally {
    st[Symbol.dispose]()
  }
}

/* S2 (docs/plans/2026-12-01-s2-slang-wgsl-dawn.md): set when forgedcc is built with FORGEDCC_GPU. */
export const shaders = process.env.FORGEDCC_S2_SHADERS
export const gpu = shaders ? false : 'FORGEDCC_GPU is off'

/** litestl's double3 as bound: its values are in `vec`. */
export interface Double3 extends Disposable {
  vec: number[]
}
/** @p v's values as an array, @p v disposed. */
export const values = (v: Double3) => {
  try {
    return Array.from(v.vec)
  } finally {
    v[Symbol.dispose]()
  }
}
export interface RenderSettings extends Disposable {
  width: number
  height: number
  ids: boolean
  depth: boolean
  normals: boolean
  frameAll: boolean
  cameraFrom: string
  ev100: number
  displayPath: string
  hdrPath: string
  transparent: boolean
  idPath: string
  idPngPath: string
  idColorsPath: string
  depthPngPath: string
  view: string
  frameOn: string
  backFaces: string
  environmentIntensity: number
  ao: {on: boolean; radius: number; strength: number}
  bouncedLight: {on: boolean; rays: number}
  cut: {on: boolean; point: Double3; normal: Double3; colorFrom: string; color: Double3; overlapColor: Double3}
  outline: {on: boolean; strength: number; width: number; smoothAngle: number}
  cavity: {on: boolean; ridge: number; valley: number; width: number}
  sharpen: {on: boolean; strength: number}
  scatter: {on: boolean; colorAfter: boolean}
  environmentShadows: boolean
  sunShadowSplit: string
  faces: boolean
  faceColorsPath: string
  toneMap: string
  lightsFrom: string
  accumulate: number
  imageFolder: string
  usePreset(name: string): {ok(): boolean; message(): string} & Disposable
  cutAt(side: string, at: number): {ok(): boolean; message(): string} & Disposable
  hide(object: string): void
  isolate(object: string): void
  showAll(): void
  lookFrom(ex: number, ey: number, ez: number, tx: number, ty: number, tz: number): void
  useCameraOf(r: RenderResult): {ok(): boolean; message(): string} & Disposable
}
export interface RenderResult extends Disposable {
  status: {ok(): boolean; message(): string}
  adapter: string
  objectsDrawn: number
  objectsWritten: number
  meshesBuilt: number
  bundlesEncoded: number
  castGroups: number
  castersDrawn: number
  shadowMaps: number
  sunShadowMaps: number
  shadowedLights: number
  samples: number
  bytesUploaded: number
  programsCompiled: number
  programsPending: number
  programsFailed: number
  scatterObjects: number
  compileMs: number
  gatherMs: number
  gatherRays: number
  networksKept: number
  networksRefilled: number
  networksCompiled: number
  imagesUploaded: number
  generateMs: number
  extractMs: number
  renderMs: number
  startMs: number
  totalMs: number
  ids(): ArrayLike<number>
  idAt(x: number, y: number): number
  depthAt(x: number, y: number): number
  colorAt(x: number, y: number): number
  width: number
  height: number
  cameraFrom: string
  lightsFrom: string
  lights: number
  cameras: number
  objectOf(id: number): string
  idColor(id: number): string
  legend(): ArrayLike<string>
  normalAt(x: number, y: number): Double3
  positionAt(x: number, y: number): Double3
  hit(x: number, y: number): boolean
  cameraEye: Double3
  cameraTarget: Double3
  cameraUp: Double3
  orthographic: boolean
  fovY: number
  orthoHeight: number
  nearClip: number
  farClip: number
  ev100: number
  hdrToNits: number
  depthPngNear: number
  depthPngFar: number
  backFacePixels: number
  aoRadius: number
  tileAt(x: number, y: number): string
  faceAt(x: number, y: number): string
  instanceAt(x: number, y: number): string
  isCut(x: number, y: number): boolean
  cutAreas(): ArrayLike<string>
  overlaps(): ArrayLike<string>
  passes(): ArrayLike<string>
  warningCount(): number
  warning(i: number): string
}
/** forgedcc::compareRenders's result (stage 3c). */
export interface RenderDifference extends Disposable {
  status: {ok(): boolean; message(): string}
  same: boolean
  changedPixels: number
  left: number
  top: number
  right: number
  bottom: number
  shadedPixels: number
  objects(): ArrayLike<string>
  faces(): ArrayLike<string>
  writePicture(path: string): {ok(): boolean; message(): string} & Disposable
}
export const renderer = () => (fd as unknown as {render: (h: Host, s: RenderSettings) => RenderResult}).render
export const comparer = () =>
  (fd as unknown as {compareRenders: (a: RenderResult, b: RenderResult) => RenderDifference}).compareRenders
export const sheetRenderer = () =>
  (fd as unknown as {renderSheet: (h: Host, s: RenderSettings, views: string) => RenderResult}).renderSheet
export const settings = (width: number, height: number) => {
  const s = getBindingBackend().construct('forgedcc::RenderSettings') as RenderSettings
  s.width = width
  s.height = height
  s.ids = true
  return s
}
/** @p r, after checking that it rendered with no warnings. */
export const rendered = (r: RenderResult) => {
  const warnings = Array.from({length: r.warningCount()}, (_, i) => r.warning(i))
  assert.ok(r.status.ok(), r.status.message())
  assert.deepEqual(warnings, [])
  return r
}
/** In how many pixels of two pictures the color differs at all. */
export function differing(a: RenderResult, b: RenderResult) {
  let n = 0
  for (let y = 0; y < a.height; y++) for (let x = 0; x < a.width; x++) n += +(a.colorAt(x, y) !== b.colorAt(x, y))
  return n
}
/** The members of the face that a render's `faceAt` gave. */
export function faceOf(ctx: Context, block: string, ref: string) {
  const key = (/faces\["([^"]+)"\]/.exec(ref) as RegExpExecArray)[1]
  const path = `generated["${block}"].faces["${key}"]`
  const [part, material, area] = ['class', 'material', 'area'].map((name) => cdcc.get(ctx, `${path}.${name}`))
  return {placement: key.split('/')[0], path, part, material, area: area as number}
}
