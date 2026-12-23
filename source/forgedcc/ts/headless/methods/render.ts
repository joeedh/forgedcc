/** Pictures of the active scene, and what changed since an earlier one. */
import {readFileSync, rmSync, writeFileSync} from 'node:fs'
import {join, resolve} from 'node:path'

import {fileError, type OpenDocument} from '../document.ts'
import {ParamsError} from '../errors.ts'
import {changesBetween, cameraView, draw, drawAgain, tilesOf, views, type Changes} from '../render/draw.ts'
import type {Cut, PictureSpec} from '../render/kept.ts'
import {warningsOf, type RenderResult} from '../render/native.ts'
import {activeScene, blockOf, objectNames, objectsGiven} from '../render/objects.ts'
import type {Server} from '../server.ts'
import {documentMethod, type Params, type ParamSchema, type ValueSchema} from './method.ts'

/** The largest side of one view, in pixels, and of several together. */
const sizeLimit = 2048
const sheetLimit = 4096
/** How many changed faces a comparison lists. */
const faceLimit = 100

const vector: ValueSchema = {type: 'array', items: {type: 'number'}, minItems: 3, maxItems: 3}
const objects = (description: string): ParamSchema => ({
  type: 'array',
  description: `${description} Each is {"ref": "..."} or {"path": "scene.objects[0]"}; its children aren't included.`,
})

const params: Record<string, ParamSchema> = {
  views: {
    type: 'array',
    items: {type: 'string', enum: views},
    minItems: 1,
    maxItems: views.length - 1,
    description: `What to look from: iso by default. Several make one picture with a tile for each. ${cameraView} is the scene's camera, and only works alone.`,
  },
  size: {type: 'integer', minimum: 16, maximum: sizeLimit, description: 'The width and height of each view in pixels: 768 by default.'},
  preset: {
    type: 'string',
    enum: ['inspect', 'studio'],
    description: "inspect, the default, shows shapes, in even light with lines at the edges. studio uses the scene's lights.",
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
  compareWith: {
    type: 'string',
    description:
      'The id of an earlier render: draws the same picture of the document as it is now and says what changed. Only path can be given with it.',
  },
  path: {
    type: 'string',
    description:
      "A .png file to write instead of returning the picture. A relative path starts at the session's working folder. The picture with the changes marked goes beside it, as <name>-changes.png.",
  },
}

function cutOf(cut: Record<string, unknown> | undefined): Cut | undefined {
  if (!cut) return undefined
  const given = Object.keys(cut).sort().join(' ')
  if (given !== 'at side' && given !== 'normal point') {
    throw new ParamsError('render: \'cut\' takes either "side" and "at", or "point" and "normal"')
  }
  return cut as unknown as Cut
}

function specOf({ctx}: OpenDocument, p: Params): PictureSpec {
  const isolate = p.isolate as unknown[] | undefined
  if (isolate?.length === 0) throw new ParamsError("render: 'isolate' is empty. Leave it out to draw every object")
  return {
    size: (p.size as number | undefined) ?? 768,
    preset: (p.preset as string | undefined) ?? 'inspect',
    cut: cutOf(p.cut as Record<string, unknown> | undefined),
    hide: objectsGiven(ctx, 'hide', (p.hide as unknown[] | undefined) ?? []),
    isolate: isolate && objectsGiven(ctx, 'isolate', isolate),
  }
}

function viewsOf(p: Params, size: number): string[] {
  const given = (p.views as string[] | undefined) ?? ['iso']
  if (given.length === 1) return given
  if (given.includes(cameraView)) throw new ParamsError(`render: the view '${cameraView}' can't be combined with others`)
  /* As the renderer lays them out. */
  const columns = given.length <= 3 ? given.length : Math.ceil(Math.sqrt(given.length))
  if (columns * size > sheetLimit) {
    const most = Math.floor(sheetLimit / columns)
    throw new ParamsError(
      `render: ${given.length} views of ${size} pixels make a picture ${columns * size} pixels wide, over the limit of ${sheetLimit}: use a size of at most ${most}`
    )
  }
  return given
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

/* ---- the two ways to render ---- */

interface Files {
  /** The worker's own, for the renderer to write. */
  picture: string
  marked: string
  /** The client's. */
  path: string | undefined
}

function renderNew(document: OpenDocument, p: Params, files: Files) {
  const scene = activeScene(document.ctx)
  const size = (p.size as number | undefined) ?? 768
  const given = viewsOf(p, size)
  const spec = specOf(document, p)
  const digest = document.current()?.digest
  const result = draw(document, spec, given, files.picture)
  let kept = false
  try {
    const out = {...common(result, spec, namesOf(document)), ...deliver(files.picture, files.path)}
    if (given.length > 1) return {...out, tiles: tilesOf(result, size)}
    kept = true
    return {id: document.renders.add({spec, result, scene, digest}), ...out}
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

function run(document: OpenDocument, p: Params, {options}: Server) {
  const path = p.path as string | undefined
  if (path !== undefined && !/\.png$/i.test(path)) throw new ParamsError("render: 'path' must end in .png")
  const files: Files = {
    picture: join(options.scratch, 'picture.png'),
    marked: join(options.scratch, 'marked.png'),
    path: path === undefined ? undefined : resolve(path),
  }
  try {
    if (p.compareWith === undefined) return renderNew(document, p, files)
    const others = Object.keys(p).filter((k) => !['document', 'compareWith', 'path'].includes(k))
    if (others.length > 0) {
      throw new ParamsError(`render: '${others[0]}' can't be given with 'compareWith', which draws the same picture again`)
    }
    return renderAgain(document, p.compareWith as string, files)
  } finally {
    rmSync(files.picture, {force: true})
    rmSync(files.marked, {force: true})
  }
}

export const renderMethods = [
  documentMethod({
    name: 'render',
    description:
      'Draws the active scene as a PNG: from any side, cut open, or with only some objects. Gives an id to compare a later render with, which shows what an edit changed.',
    params,
    run,
  }),
]
