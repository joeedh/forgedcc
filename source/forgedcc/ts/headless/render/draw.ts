/** Draws what `render` asks for, and what it asks to compare. */
import {dirname} from 'node:path'

import type {OpenDocument} from '../document.ts'
import {Refusal} from '../errors.ts'
import type {KeptRender, PictureSpec} from './kept.ts'
import {check, compareRenders, newSettings, render, renderSheet, type RenderResult, type RenderSettings} from './native.ts'
import {activeScene, toHide} from './objects.ts'

/** The view through the scene's own camera. The others are the renderer's named views. */
export const cameraView = 'camera'
export const views = ['iso', 'front', 'back', 'left', 'right', 'top', 'bottom', cameraView]

/** How many cut objects, and how many overlaps, a cut lists: the largest. */
const cutLimit = 200

/** The settings of a picture but for its camera. */
function settingsOf({ctx, file}: OpenDocument, spec: PictureSpec, repeated: boolean): RenderSettings {
  const hidden = toHide(ctx, spec, repeated)
  const s = newSettings(spec.width, spec.height)
  try {
    check(s.usePreset(spec.preset))
    s.accumulate = spec.samples
    if (spec.bouncedLight !== undefined) s.bouncedLight.on = spec.bouncedLight
    if (spec.rays !== undefined) s.bouncedLight.rays = spec.rays
    if (spec.sunShadowSplit !== undefined) s.sunShadowSplit = spec.sunShadowSplit
    if (spec.pointShadowSize !== undefined) s.pointShadowSize = spec.pointShadowSize
    /* inspect's light is its own, so a camera's exposure would only change what emits light. */
    s.sceneExposure = spec.preset === 'studio'
    if (spec.ev100 !== undefined) {
      s.ev100 = spec.ev100
      s.forceEv100 = true
    }
    if (file !== null) s.imageFolder = dirname(file)
    if (spec.cut) cutBy(s, spec.cut)
    for (const object of hidden) s.hide(object)
    return s
  } catch (e) {
    s[Symbol.dispose]()
    throw e
  }
}

function cutBy(s: RenderSettings, cut: NonNullable<PictureSpec['cut']>) {
  s.cut.most = cutLimit
  if ('side' in cut) return check(s.cutAt(cut.side, cut.at))
  s.cut.on = true
  for (let i = 0; i < 3; i++) {
    s.cut.point.vec[i] = cut.point[i]
    s.cut.normal.vec[i] = cut.normal[i]
  }
}

/** What compareRenders needs of both renders. */
function comparable(s: RenderSettings, on: boolean) {
  s.ids = on
  s.depth = on
  s.normals = on
  s.faces = on
}

/** A perspective camera of the client's own, with z up. */
export interface Camera {
  eye: number[]
  target: number[]
  /** Vertical, in radians. Undefined: the settings' own. */
  fov?: number
}

/** The clip planes follow the distance, so that a model of any size is drawn whole. */
function lookFrom(s: RenderSettings, {eye, target, fov}: Camera) {
  const distance = Math.hypot(...eye.map((v, i) => v - target[i]))
  s.lookFrom(eye[0], eye[1], eye[2], target[0], target[1], target[2])
  s.nearClip = distance / 1000
  s.farClip = distance * 1000
  if (fov !== undefined) s.fovY = fov
}

/**
 * One view, which can be compared later, or several as the tiles of one picture, or what `camera` sees, which takes the
 * place of `given`. The caller owns the result.
 */
export function draw(
  document: OpenDocument,
  spec: PictureSpec,
  given: readonly string[],
  file: string,
  camera?: Camera
): RenderResult {
  using s = settingsOf(document, spec, false)
  s.displayPath = file
  comparable(s, given.length === 1)
  if (given.length > 1) return renderSheet(document.ctx, s, given)
  if (camera) lookFrom(s, camera)
  else if (given[0] === cameraView) s.cameraFrom = 'scene'
  else s.view = given[0]
  return render(document.ctx, s)
}

/** The picture of an earlier render, of the document as it is now. */
export function drawAgain(document: OpenDocument, {id, spec, result, scene}: KeptRender, file: string): RenderResult {
  if (activeScene(document.ctx) !== scene) {
    throw new Refusal('FailedPrecondition', `${id} shows another scene than the one that is active now`)
  }
  using s = settingsOf(document, spec, true)
  s.displayPath = file
  comparable(s, true)
  check(s.useCameraOf(result))
  /* Otherwise it follows the size of the scene. */
  s.ao.radius = result.aoRadius
  /* And an edit could split the sun's shadow map, or join it, which changes the light on what wasn't edited. */
  if (result.sunShadowMaps > 0) s.sunShadowSplit = result.sunShadowMaps > 1 ? 'always' : 'never'
  return render(document.ctx, s)
}

export interface Changes {
  same: boolean
  changedPixels: number
  shadedPixels: number
  objects: string[]
  faces: string[]
  /** Whether the picture with the changes marked was written. */
  marked: boolean
}

/** What changed between two renders. If a pixel did, @p file gets the later picture with the changes marked. */
export function changesBetween(before: RenderResult, after: RenderResult, file: string): Changes {
  using d = compareRenders(before, after)
  const {same, changedPixels, shadedPixels} = d
  const marked = changedPixels + shadedPixels > 0
  if (marked) check(d.writePicture(file))
  return {same, changedPixels, shadedPixels, objects: Array.from(d.objects()), faces: Array.from(d.faces()), marked}
}

/** Where each view is in a sheet: the pixels of its top left corner. */
export function tilesOf(result: RenderResult, width: number, height: number) {
  const tiles: {view: string; x: number; y: number}[] = []
  for (let y = 0; y < result.height; y += height) {
    for (let x = 0; x < result.width; x += width) {
      const view = result.tileAt(x, y)
      if (view) tiles.push({view, x, y})
    }
  }
  return tiles
}
