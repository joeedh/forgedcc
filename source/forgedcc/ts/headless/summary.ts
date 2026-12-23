/** What is in a document, in lists that stay short for a large one. */
import * as cdcc from 'coredcc-script'
import {Ref, type Context, type SceneResults} from 'coredcc-script'

import type {OpenDocument} from './document.ts'
import {blockOf} from './render/objects.ts'
import {scenesIn} from './scenes.ts'
import {toJson, typeOf, type Json} from './values.ts'

export const listNames = ['scenes', 'objects', 'complexes', 'materials', 'lights', 'cameras'] as const
export type ListName = (typeof listNames)[number]

/** How many items a list gives at once. */
export const itemLimit = 200

type Item = {[name: string]: Json}
interface List {
  count: number
  /** The item at @p i. */
  item(i: number): Item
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

function scenes(document: OpenDocument): List {
  const active = cdcc.get(document.ctx, 'scene')
  const at = active instanceof Ref ? blockOf(active.text) : undefined
  const copy = document.current()
  const found = copy ? scenesIn(copy.bytes) : []
  return {
    count: found.length,
    item: (i) => ({ref: found[i].ref, name: found[i].name, active: blockOf(found[i].ref) === at}),
  }
}

/** Where the last evaluation put each object of the active scene. */
function evaluated(ctx: Context): {results: SceneResults; places: Map<string, number>} {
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
      return scenes(document)
    case 'objects':
      return objects(document)
    case 'complexes':
      return blocks(document, name, [], (path) => ({
        verts: Number(cdcc.get(ctx, `${path}.verts.length`)),
        edges: Number(cdcc.get(ctx, `${path}.edges.length`)),
        faces: Number(cdcc.get(ctx, `${path}.faces.length`)),
        bounds: complexBounds(ctx, path),
      }))
    case 'materials':
      return blocks(document, name, ['baseColor', 'metallic', 'roughness', 'network'])
    case 'lights':
      return blocks(document, name, ['kind', 'color'])
    case 'cameras':
      return blocks(document, name, ['projection', 'fieldOfView'])
  }
}

/** At most `itemLimit` items of a list, from the item @p from on, and how many it has. */
export function part(document: OpenDocument, name: ListName, from = 0) {
  const {count, item} = listOf(document, name)
  const items = Array.from({length: Math.max(0, Math.min(count - from, itemLimit))}, (_, i) => item(from + i))
  return {count, from, items}
}
