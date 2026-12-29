/** Pictures of the active scene, and what changed since an earlier one. */
import {readFileSync, rmSync, writeFileSync} from 'node:fs'
import {join, resolve} from 'node:path'

import {fileError, type OpenDocument} from '../document.ts'
import {ParamsError} from '../errors.ts'
import {changesBetween, cameraView, draw, drawAgain, tilesOf, views, type Camera, type Changes} from '../render/draw.ts'
import type {Cut, PictureSpec} from '../render/kept.ts'
import {warningsOf, type RenderResult} from '../render/native.ts'
import {activeScene, blockOf, objectNames, objectsGiven} from '../render/objects.ts'
import type {Server} from '../server.ts'
import type {Style} from '../style.ts'
import {documentMethod, type Params, type ParamSchema, type ValueSchema} from './method.ts'

/** The MCP server's tool that writes a file. The headless mode has no method of its own for that. */
export const renderToFile = 'render_to_file'

/** The largest side of one view, in pixels, and of several together. */
const sizeLimit = 2048
const sheetLimit = 4096
/** The most samples of one picture. The software adapter takes 20 seconds for so many at 768 pixels. */
const sampleLimit = 256
/** How many changed faces a comparison lists. */
const faceLimit = 100

const vector: ValueSchema = {type: 'array', items: {type: 'number'}, minItems: 3, maxItems: 3}
const objects = (description: string): ParamSchema => ({
  type: 'array',
  description: `${description} Each is {"ref": "..."} or {"path": "scene.objects[0]"}; its children aren't included.`,
})

/** What every way to render takes. */
const params: Record<string, ParamSchema> = {
  views: {
    type: 'array',
    items: {type: 'string', enum: views},
    minItems: 1,
    maxItems: views.length - 1,
    description: `What to look from: iso by default. Several make one picture with a tile for each. ${cameraView} is the scene's camera, and only works alone.`,
  },
  eye: {
    ...vector,
    description:
      'With target, in place of views: where a perspective camera of your own is, as [x, y, z], with z up. Views frame the scene for you, so give one of those unless you need this angle or distance.',
  },
  target: {...vector, description: 'With eye: the point that the camera looks at.'},
  fov: {type: 'number', minimum: 0.01, maximum: 3, description: "With eye: the camera's vertical field of view in radians, 0.8 by default."},
  size: {type: 'integer', minimum: 16, maximum: sizeLimit, description: 'The width and height of each view in pixels: 768 by default.'},
  width: {type: 'integer', minimum: 16, maximum: sizeLimit, description: 'With height, in place of size: a view that is not square.'},
  height: {type: 'integer', minimum: 16, maximum: sizeLimit, description: 'With width.'},
  ev100: {
    type: 'number',
    minimum: -20,
    maximum: 30,
    description:
      "The exposure for the scene's lights and what emits light. Left out: the scene camera's, for studio and for the view camera; else 15, a sunny day. A lamp-lit room is near 6.",
  },
  pointShadowSize: {
    type: 'integer',
    minimum: 128,
    maximum: 2048,
    description:
      "The sides of point lights' and spots' shadow maps: 512 by default. A warning about coarse shadows asks for more. 2048 can take over a gigabyte of the GPU's memory.",
  },
  preset: {
    type: 'string',
    enum: ['inspect', 'studio'],
    description:
      "inspect, the default, shows shapes, in even light with lines at the edges. studio is for how it looks: it uses the scene's lights, or a plain light if it has none, and light bounces between surfaces.",
  },
  samples: {
    type: 'integer',
    minimum: 1,
    maximum: sampleLimit,
    description: 'For studio: 64 gives soft shadows to lights with a size, and smooth edges. 1 by default.',
  },
  bouncedLight: {
    type: 'boolean',
    description:
      'Whether light bounces between surfaces, and the sky lights only what it reaches: true by default for studio. It takes about a second for a furnished house, for each view. false for a quick look, or to compare colors.',
  },
  rays: {
    type: 'integer',
    minimum: 4,
    maximum: 256,
    description:
      'For bounced light: the rays from each point where light is gathered, 32 by default. Use 128 for the final picture of a room lit through a window, whose walls have blotches with 32. That takes almost three times as long.',
  },
  sunShadowSplit: {
    type: 'string',
    enum: ['auto', 'always', 'never'],
    description:
      "How the sun's shadow map is used. auto, the default, splits it in four where near ground would get coarse shadows, such as on a large terrain. For the pictures of an animation give always or never, so that the shadows don't change their kind on the way.",
  },
  cut: {
    type: 'object',
    properties: {
      side: {type: 'string', enum: views.filter((v) => v !== 'iso' && v !== cameraView)},
      at: {type: 'number'},
      point: vector,
      normal: vector,
    },
    description:
      'Cuts the scene open by a plane, for this picture only. {"side": "front", "at": 1.5} leaves out what is in front of 1.5 there. {"point": [x, y, z], "normal": [x, y, z]} is any other plane, and leaves out the side the normal points to.',
  },
  hide: objects('Objects to leave out.'),
  isolate: objects('The only objects to draw.'),
}

const compareWith = (others: string): ParamSchema => ({
  type: 'string',
  description: `The id of an earlier render: draws the same picture of the document as it is now and says what changed. ${others} can be given with it.`,
})

const pathParam = (style: Style, what: string): ParamSchema => ({
  type: 'string',
  description: `${what} ${style.relativePath} The picture with the changes marked goes beside it, as <name>-changes.png.`,
})

/* These take the name that their errors start with: a method of the headless mode, or one of the two tools. */

function cutOf(name: string, cut: Record<string, unknown> | undefined): Cut | undefined {
  if (!cut) return undefined
  const given = Object.keys(cut).sort().join(' ')
  if (given !== 'at side' && given !== 'normal point') {
    throw new ParamsError(`${name}: 'cut' takes either "side" and "at", or "point" and "normal"`)
  }
  return cut as unknown as Cut
}

function sizeOf(name: string, p: Params): {width: number; height: number} {
  const {size, width, height} = p as {size?: number; width?: number; height?: number}
  if (width === undefined && height === undefined) return {width: size ?? 768, height: size ?? 768}
  if (width === undefined || height === undefined) throw new ParamsError(`${name}: 'width' and 'height' are given together`)
  if (size !== undefined) throw new ParamsError(`${name}: 'size' can't be given with 'width' and 'height'`)
  return {width, height}
}

function specOf(name: string, {ctx}: OpenDocument, p: Params): PictureSpec {
  const isolate = p.isolate as unknown[] | undefined
  if (isolate?.length === 0) throw new ParamsError(`${name}: 'isolate' is empty. Leave it out to draw every object`)
  return {
    ...sizeOf(name, p),
    ev100: p.ev100 as number | undefined,
    pointShadowSize: p.pointShadowSize as number | undefined,
    preset: (p.preset as string | undefined) ?? 'inspect',
    samples: (p.samples as number | undefined) ?? 1,
    bouncedLight: p.bouncedLight as boolean | undefined,
    rays: p.rays as number | undefined,
    sunShadowSplit: p.sunShadowSplit as string | undefined,
    cut: cutOf(name, p.cut as Record<string, unknown> | undefined),
    hide: objectsGiven(ctx, 'hide', (p.hide as unknown[] | undefined) ?? []),
    isolate: isolate && objectsGiven(ctx, 'isolate', isolate),
  }
}

function viewsOf(name: string, p: Params, {width, height}: {width: number; height: number}): string[] {
  const given = (p.views as string[] | undefined) ?? ['iso']
  if (given.length === 1) return given
  if (given.includes(cameraView)) throw new ParamsError(`${name}: the view '${cameraView}' can't be combined with others`)
  /* As the renderer lays them out. */
  const columns = given.length <= 3 ? given.length : Math.ceil(Math.sqrt(given.length))
  const rows = Math.ceil(given.length / columns)
  for (const [across, side, name_] of [[columns, width, 'wide'], [rows, height, 'high']] as const) {
    if (across * side <= sheetLimit) continue
    const most = Math.floor(sheetLimit / across)
    throw new ParamsError(
      `${name}: ${given.length} views of ${width} by ${height} pixels make a picture ${across * side} pixels ${name_}, over the limit of ${sheetLimit}: each can be at most ${most} ${name_}`
    )
  }
  return given
}

function cameraOf(name: string, p: Params): Camera | undefined {
  const {eye, target, fov} = p as {eye?: number[]; target?: number[]; fov?: number}
  if (!eye && !target) {
    if (fov !== undefined) throw new ParamsError(`${name}: 'fov' is given with 'eye' and 'target'`)
    return undefined
  }
  if (!eye || !target) throw new ParamsError(`${name}: 'eye' and 'target' are given together`)
  if (p.views !== undefined) throw new ParamsError(`${name}: 'views' can't be given with 'eye' and 'target'`)
  if (eye.every((v, i) => v === target[i])) throw new ParamsError(`${name}: 'eye' and 'target' are the same point`)
  return {eye, target, fov}
}

/* ---- the result ---- */

/** Where the pictures go: into the answer, or to a file of the client's. */
function deliver(from: string, to: string | undefined) {
  const bytes = readFileSync(from)
  if (to === undefined) return {png: bytes.toString('base64')}
  try {
    writeFileSync(to, bytes)
  } catch (e) {
    throw fileError('write', to, e)
  }
  return {path: to}
}

/** An object of the result: its ref, and its name if the scene still has it. */
type Named = (text: string) => {object: {ref: string}; name: string | null}

function cutFaces(result: RenderResult, named: Named) {
  /* '6.5 <object>', and '0.25 <object> and <object>'. The texts hold ids, never names. */
  const split = (line: string) => [Number(line.slice(0, line.indexOf(' '))), line.slice(line.indexOf(' ') + 1)] as const
  return {
    cutAreaCount: result.cutAreaCount,
    cutAreas: Array.from(result.cutAreas(), (line) => {
      const [area, object] = split(line)
      return {...named(object), area, filled: area > 0}
    }),
    overlapCount: result.overlapCount,
    overlaps: Array.from(result.overlaps(), (line) => {
      const [area, both] = split(line)
      const pair = both.split(' and ').map(named)
      return {objects: pair.map((o) => o.object), names: pair.map((o) => o.name), area}
    }),
  }
}

const changesOut = ({same, changedPixels, shadedPixels, objects: changed, faces}: Changes, named: Named) => ({
  same,
  changedPixels,
  shadedPixels,
  objects: changed.map(named),
  faces: {count: faces.length, first: faces.slice(0, faceLimit).map((ref) => ({ref}))},
})

function namesOf(document: OpenDocument): Named {
  let names: Map<string, string> | undefined
  return (ref) => {
    names ??= objectNames(document.ctx)
    return {object: {ref}, name: names.get(blockOf(ref)) ?? null}
  }
}

function common(result: RenderResult, spec: PictureSpec, named: Named) {
  const {width, height} = result
  return {width, height, warnings: warningsOf(result), ...(spec.cut && cutFaces(result, named))}
}

/** The camera that one view was drawn with. */
const cameraOut = ({cameraEye, cameraTarget, cameraUp, orthographic, fovY, orthoHeight}: RenderResult) => ({
  eye: Array.from(cameraEye.vec),
  target: Array.from(cameraTarget.vec),
  up: Array.from(cameraUp.vec),
  ...(orthographic ? {orthoHeight} : {fov: fovY}),
})

/* ---- rendering anew, and an earlier picture again ---- */

interface Files {
  /** The worker's own, for the renderer to write. */
  picture: string
  marked: string
  /** The client's. */
  path: string | undefined
}

/** @p keep: whether a later render can be compared with this one. */
function renderNew(name: string, document: OpenDocument, p: Params, files: Files, keep: boolean) {
  const scene = activeScene(document.ctx)
  const size = sizeOf(name, p)
  const given = viewsOf(name, p, size)
  const camera = cameraOf(name, p)
  const spec = specOf(name, document, p)
  const digest = document.current()?.digest
  const result = draw(document, spec, given, files.picture, camera)
  let kept = false
  try {
    const out = {...common(result, spec, namesOf(document)), ...deliver(files.picture, files.path)}
    if (given.length > 1) return {...out, tiles: tilesOf(result, size.width, size.height)}
    const one = {...out, camera: cameraOut(result)}
    if (!keep) return one
    kept = true
    return {id: document.renders.add({spec, result, scene, digest}), ...one}
  } finally {
    if (!kept) result[Symbol.dispose]()
  }
}

function renderAgain(document: OpenDocument, id: string, files: Files) {
  const before = document.renders.use(id)
  const {spec, scene} = before
  const digest = document.current()?.digest
  const result = drawAgain(document, before, files.picture)
  let kept = false
  try {
    const named = namesOf(document)
    const changes = changesBetween(before.result, result, files.marked)
    const documentChanged = digest === undefined || before.digest === undefined ? null : digest !== before.digest
    const {marked} = changes
    const out = {
      ...common(result, spec, named),
      ...(marked && deliver(files.picture, files.path)),
      changes: {
        documentChanged,
        ...changesOut(changes, named),
        ...(marked && deliver(files.marked, files.path?.replace(/\.png$/i, '-changes.png'))),
      },
    }
    kept = true
    return {id: document.renders.add({spec, result, scene, digest}), ...out}
  } finally {
    if (!kept) result[Symbol.dispose]()
  }
}

function run(name: string, document: OpenDocument, p: Params, {options, parent}: Server) {
  const path = p.path as string | undefined
  if (path !== undefined && !/\.png$/i.test(path)) throw new ParamsError(`${name}: 'path' must end in .png`)
  const files: Files = {
    picture: join(options.scratch, 'picture.png'),
    marked: join(options.scratch, 'marked.png'),
    path: path === undefined ? undefined : resolve(path),
  }
  try {
    if (p.compareWith === undefined) return renderNew(name, document, p, files, !parent)
    const others = Object.keys(p).filter((k) => !['document', 'compareWith', 'path'].includes(k))
    if (others.length > 0) {
      throw new ParamsError(`${name}: '${others[0]}' can't be given with 'compareWith', which draws the same picture again`)
    }
    return renderAgain(document, p.compareWith as string, files)
  } finally {
    rmSync(files.picture, {force: true})
    rmSync(files.marked, {force: true})
  }
}

const looks = 'from any side, cut open, or with only some objects'
const comparing = 'Gives an id to compare a later render with, which shows what an edit changed.'

type RenderSpec = {name: string; description: string; params: Record<string, ParamSchema>; required?: string[]}

const renderMethod = (style: Style, spec: RenderSpec) =>
  documentMethod(style, {...spec, run: (document, p, server) => run(spec.name, document, p, server)})

/**
 * The headless mode has one method, whose picture goes into the answer or to a file. The MCP server has a tool for each,
 * so that a user can always allow looking without also allowing files to be written.
 */
export function renderMethods(style: Style) {
  const name = style.name('render')
  if (style.frontEnd === 'headless') {
    const path = pathParam(style, 'A .png file to write instead of returning the picture.')
    return [
      renderMethod(style, {
        name,
        description: `Draws the active scene as a PNG: ${looks}. ${comparing}`,
        params: {...params, compareWith: compareWith('Only path'), path},
      }),
    ]
  }
  return [
    renderMethod(style, {
      name,
      description: `Shows the active scene as a picture: ${looks}. ${comparing}`,
      params: {...params, compareWith: compareWith('Nothing else')},
    }),
    renderMethod(style, {
      name: renderToFile,
      description: `Draws the active scene like ${name}, and writes the picture to a .png file instead of showing it. A file that is there is replaced.`,
      params: {...params, compareWith: compareWith('Only path'), path: pathParam(style, 'The .png file to write.')},
      required: ['path'],
    }),
  ]
}
