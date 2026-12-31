/** What is in a document, in lists that stay short for a large one. */
import * as cdcc from 'coredcc-script'
import {Ref, type Context, type SceneResults} from 'coredcc-script'
import {updateGenerated} from 'forgedcc-script'

import {generatedCopies} from '../generated.ts'
import {objectMaterials} from '../materials.ts'
import type {OpenDocument} from './document.ts'
import {blockOf} from './render/objects.ts'
import {toJson, typeOf, type Json} from './values.ts'

export const listNames = ['scenes', 'objects', 'complexes', 'graphs', 'generated', 'materials', 'lights', 'cameras'] as const
export type ListName = (typeof listNames)[number]

/** The most items that a list gives at once. */
export const itemLimit = 200
/** The most names of parts that it gives for one object. */
const nameLimit = 50

type Item = {[name: string]: Json}
interface List {
  count: number
  /** The item at @p i. */
  item(i: number): Item
  /** Adds to items what is found faster for all of them at once. */
  complete?(items: Item[]): void
}

const numbers = (values: ArrayLike<number>, from: number, count: number) => Array.from({length: count}, (_, i) => values[from + i])

/** Null for an empty box: its minimum is above its maximum. An evaluation makes boxes a little too large; that is rounded away. */
function boundsOut(min: number[], max: number[]): Json {
  if (min.some((x, i) => x > max[i])) return null
  const least = Math.max(...[...min, ...max].map(Math.abs)) * 1e-9
  const rounded = (x: number) => (Math.abs(x) < least ? 0 : Number(x.toPrecision(9)))
  return {min: min.map(rounded), max: max.map(rounded)}
}

/* ---- the lists ---- */

/** The block of the active scene; undefined without one. */
function activeScene(ctx: Context): string | undefined {
  const scene = cdcc.get(ctx, 'scene')
  return scene instanceof Ref ? blockOf(scene.text) : undefined
}

/** Where the last evaluation put each object of the active scene. */
function evaluated(ctx: Context): {results: SceneResults; places: Map<string, number>} {
  updateGenerated(ctx)
  cdcc.evaluateScene(ctx)
  const places = new Map<string, number>()
  cdcc.sceneObjects(ctx).forEach((ref, place) => ref && places.set(blockOf(ref.text), place))
  return {results: cdcc.sceneResults(ctx), places}
}

function objects({ctx}: OpenDocument): List {
  if (!(cdcc.get(ctx, 'scene') instanceof Ref)) return {count: 0, item: () => ({})}
  const {results, places} = evaluated(ctx)
  return {
    count: Number(cdcc.get(ctx, 'scene.objects.length')),
    complete: (items) => addMaterials(ctx, items),
    item(i) {
      const path = `scene.objects[${i}]`
      const ref = cdcc.get(ctx, path) as Ref
      const data = cdcc.get(ctx, `${path}.data`)
      const place = places.get(blockOf(ref.text))
      const box = (from: number) => numbers(results.bounds, (place as number) * 6 + from, 3)
      return {
        path,
        ref: ref.text,
        name: toJson(cdcc.get(ctx, `${path}.name`)),
        type: data instanceof Ref ? (typeOf(data) ?? null) : null,
        parent: toJson(cdcc.get(ctx, `${path}.parent`)),
        position: place === undefined ? null : numbers(results.matrices, place * 16 + 12, 3),
        bounds: place === undefined ? null : boundsOut(box(0), box(3)),
        data: toJson(data),
        hidden: place !== undefined && (results.flags[place] & 1) !== 0,
      }
    },
  }
}

/** The materials that the names of the objects' parts mean (docs/materials.md), and how many copies of meshes each object has, wires and bodies together;
 * nothing for an object without names or copies. */
function addMaterials(ctx: Context, items: Item[]) {
  objectMaterials(ctx, items.map((item) => new Ref(item.ref as string))).forEach(({parts, instances, error}, i) => {
    if (instances) items[i].instances = instances
    if (error !== undefined) items[i].materialsError = error
    if (parts.length === 0) return
    items[i].materials = parts.slice(0, nameLimit).map(({name, material, from, several}) => ({
      name,
      material: toJson(material),
      from,
      ...(several ? {several} : {}),
    }))
    if (parts.length > nameLimit) items[i].materialCount = parts.length
  })
}

/** The document's blocks of one kind, with some of their members. */
function blocks({ctx}: OpenDocument, collection: ListName, members: readonly string[], more: (path: string) => Item = () => ({})): List {
  return {
    count: Number(cdcc.get(ctx, `${collection}.length`)),
    item(i) {
      const path = `${collection}[${i}]`
      const valueOf = (member: string) => {
        const at = `${path}.${member}`
        return toJson(cdcc.get(ctx, at, {names: true}), cdcc.meta(ctx, at))
      }
      return {
        path,
        ref: (cdcc.get(ctx, path) as Ref).text,
        ...Object.fromEntries(['name', ...members].map((m) => [m, valueOf(m)])),
        ...more(path),
      }
    },
  }
}

/** The box around a complex's vertices, in its own coordinates. Null without any, or for more than coredcc can read at once. */
function complexBounds(ctx: Context, path: string): Json {
  const bytes = cdcc.get(ctx, `${path}.topology.vertPositions`)
  const live = cdcc.get(ctx, `${path}.topology.vertLive`)
  if (!(bytes instanceof Uint8Array && live instanceof Uint8Array)) return null
  const min = [Infinity, Infinity, Infinity]
  const max = [-Infinity, -Infinity, -Infinity]
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  for (let row = 0; row < live.length; row++) {
    if (live[row] === 0) continue
    for (let i = 0; i < 3; i++) {
      const x = view.getFloat64(row * 24 + i * 8, true)
      if (x < min[i]) min[i] = x
      if (x > max[i]) max[i] = x
    }
  }
  return boundsOut(min, max)
}

function listOf(document: OpenDocument, name: ListName): List {
  const {ctx} = document
  switch (name) {
    case 'scenes':
      return blocks(document, name, [], (path) => ({active: blockOf((cdcc.get(ctx, path) as Ref).text) === activeScene(ctx)}))
    case 'objects':
      return objects(document)
    case 'complexes':
      return blocks(document, name, [], (path) => ({
        verts: Number(cdcc.get(ctx, `${path}.verts.length`)),
        edges: Number(cdcc.get(ctx, `${path}.edges.length`)),
        faces: Number(cdcc.get(ctx, `${path}.faces.length`)),
        bounds: complexBounds(ctx, path),
      }))
    case 'graphs':
      return blocks(document, name, [], (path) => ({nodes: Number(cdcc.get(ctx, `${path}.nodes.length`))}))
    case 'generated':
      updateGenerated(ctx)
      return blocks(document, name, ['graph', 'output', 'state', 'error', 'materials', 'wires'], (path) => {
        const warnings = cdcc.get(ctx, `${path}.warnings`) as string[]
        return {
          ...(warnings.length > 0 && {warnings}),
          ...generatedCopies(ctx, cdcc.get(ctx, path) as Ref),
        }
      })
    case 'materials':
      return blocks(document, name, ['baseColor', 'metallic', 'roughness', 'network'])
    case 'lights':
      return blocks(document, name, ['kind', 'color'])
    case 'cameras':
      return blocks(document, name, ['projection', 'fieldOfView'])
  }
}

/** At most @p limit items of a list, from the item @p from on, and how many it has. */
export function part(document: OpenDocument, name: ListName, from: number, limit: number) {
  const {count, item, complete} = listOf(document, name)
  const items = Array.from({length: Math.max(0, Math.min(count - from, limit))}, (_, i) => item(from + i))
  complete?.(items)
  return {count, from, items}
}
