/**
 * The renderer as TypeScript sees it: only what the headless mode uses of forgedcc::render's settings and results
 * (docs/rendering.md). They are bound only with FORGEDCC_GPU, so they are declared here.
 */
import {getBindingBackend} from '@litestl/typescript-runtime'

import {ScriptError, type Context} from 'coredcc-script'
import type {Status} from 'coredcc-gen/coredcc/Status'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'

import {Refusal} from '../errors.ts'

type OwnedStatus = Status & Disposable
interface Double3 {
  vec: number[]
}

export interface RenderSettings extends Disposable {
  width: number
  height: number
  picture: boolean
  ids: boolean
  depth: boolean
  normals: boolean
  faces: boolean
  view: string
  cameraFrom: string
  ev100: number
  sceneExposure: boolean
  forceEv100: boolean
  pointShadowSize: number
  fovY: number
  accumulate: number
  imageFolder: string
  displayPath: string
  ao: {radius: number}
  bouncedLight: {on: boolean; rays: number}
  sunShadowSplit: string
  cut: {on: boolean; point: Double3; normal: Double3; most: number}
  usePreset(name: string): OwnedStatus
  cutAt(side: string, at: number): OwnedStatus
  hide(object: string): void
  useCameraOf(r: RenderResult): OwnedStatus
  lookFrom(ex: number, ey: number, ez: number, tx: number, ty: number, tz: number): void
  nearClip: number
  farClip: number
}

export interface RenderResult extends Disposable {
  status: Status
  width: number
  height: number
  cameraEye: Double3
  cameraTarget: Double3
  cameraUp: Double3
  orthographic: boolean
  fovY: number
  orthoHeight: number
  aoRadius: number
  sunShadowMaps: number
  ids(): ArrayLike<number>
  objectOf(id: number): string
  tileAt(x: number, y: number): string
  cutAreaCount: number
  overlapCount: number
  cutAreas(): ArrayLike<string>
  overlaps(): ArrayLike<string>
  warningCount(): number
  warning(i: number): string
}

export interface RenderDifference extends Disposable {
  status: Status
  same: boolean
  changedPixels: number
  shadedPixels: number
  objects(): ArrayLike<string>
  faces(): ArrayLike<string>
  writePicture(path: string): OwnedStatus
}

interface Renderer {
  render(host: Host, settings: RenderSettings): RenderResult
  drawnObjects(host: Host): RenderResult
  renderSheet(host: Host, settings: RenderSettings, views: string): RenderResult
  compareRenders(before: RenderResult, after: RenderResult): RenderDifference
}

function renderer(): Renderer {
  const r = fd as unknown as Partial<Renderer>
  if (!r.render) throw new Refusal('Unsupported', 'this forgedcc.node was built without the renderer (FORGEDCC_GPU)')
  return r as Renderer
}

/** @p r if it went well; else it is disposed of, and its error thrown. */
function good<R extends Disposable & {status: Status}>(r: R): R {
  if (r.status.ok()) return r
  try {
    throw ScriptError.from(r.status)
  } finally {
    r[Symbol.dispose]()
  }
}

/** Throws the error of a status, if it has one. */
export function check(status: OwnedStatus) {
  try {
    if (!status.ok()) throw ScriptError.from(status)
  } finally {
    status[Symbol.dispose]()
  }
}

export function newSettings(width: number, height: number): RenderSettings {
  renderer()
  const s = getBindingBackend().construct('forgedcc::RenderSettings') as RenderSettings
  s.width = width
  s.height = height
  return s
}

/* coredcc's Session keeps the host there. */
const hostOf = (ctx: Context) => (ctx as unknown as {__host: Host}).__host

export const render = (ctx: Context, s: RenderSettings) => good(renderer().render(hostOf(ctx), s))
/** What a render of the whole scene would draw: only `ids` and `objectOf` of the result are set. */
export const drawnObjects = (ctx: Context) => good(renderer().drawnObjects(hostOf(ctx)))
export const renderSheet = (ctx: Context, s: RenderSettings, views: readonly string[]) =>
  good(renderer().renderSheet(hostOf(ctx), s, views.join(',')))
export const compareRenders = (before: RenderResult, after: RenderResult) => good(renderer().compareRenders(before, after))

/** With the settings `accumulate` and `bouncedLight.on` under the names that `render` has for them. */
export const warningsOf = (r: RenderResult) =>
  Array.from({length: r.warningCount()}, (_, i) =>
    r.warning(i).replace(/\baccumulate\b/g, 'samples').replace(/\bbouncedLight\.on\b/g, 'bouncedLight')
  )
