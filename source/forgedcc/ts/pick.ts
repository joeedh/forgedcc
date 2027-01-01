/**
 * Picking an element of a complex or a face of a generated object as a key (docs/plans/2026-12-22-script-geometry.md §3.9,
 * docs/plans/2026-12-25-generated-output.md).
 *
 * `cdcc.pick` names an element by its row, which means something only at the version it saw. `pickKey` picks and reads the
 * key with nothing in between, through a current view of a complex, and natively for a generated object. A script that picks
 * by itself must do the same, as an edit between the two would make the row name another element.
 */
import * as cdcc from 'coredcc-script'
import type {Context, PickOptions, PickedObject, ViewSpec} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import {DOMAIN_FACE, keyOfPick} from 'ubertopo-dcc'

import {readText, updateGenerated} from './generated.ts'
import {topology} from './geometry.ts'

const COMPLEX = 'ubertopo.Complex'
const GENERATED = 'ubertopo.Generated'

/** A Ref's block part: its text without the struct name. */
const blockOf = (ref: cdcc.Ref) => ref.text.split(' : ')[0]

/** What `pickKey` found. */
export interface PickedKey {
  /** The element's key. Of a generated object's face it is `PLACEMENT/FACE`: the ids of the placed part and of its face. */
  key: string
  domain: 'vert' | 'edge' | 'face'
  /** The name of the complex. '' for a face of a generated object. */
  complex: string
  /** The name of the generated block, whose faces are `generated["<name>"].faces["<key>"]`. '' for an element of a complex. */
  generated: string
  /** The element's path, for `cdcc.get`: of a generated face, `${path}.class` is what the face is. */
  path: string
  object: cdcc.Ref
  pick: PickedObject
}

/** The path of an object of the active scene, such as `scene.objects[0]`, for its Ref; undefined if it isn't there. O(objects): it
 * walks `scene.objects`. */
export function objectPath(ctx: Context, object: cdcc.Ref): string | undefined {
  const want = blockOf(object)
  const n = Number(cdcc.get(ctx, 'scene.objects.length'))
  for (let i = 0; i < n; i++) {
    const o = cdcc.get(ctx, `scene.objects[${i}]`)
    if (o instanceof cdcc.Ref && blockOf(o) === want) return `scene.objects[${i}]`
  }
  return undefined
}

/** The name of an object's data, if it is of the type @p type. */
function dataNameOf(ctx: Context, object: cdcc.Ref, type: string): string | undefined {
  const path = objectPath(ctx, object)
  if (path === undefined) return undefined
  const data = cdcc.get(ctx, `${path}.data`)
  if (!(data instanceof cdcc.Ref) || !data.text.endsWith(` : ${type}`)) return undefined
  return String(cdcc.get(ctx, `${path}.data.name`))
}

/** The name of the complex that a scene object shows, or undefined when its data isn't a complex. */
export function complexOf(ctx: Context, object: cdcc.Ref): string | undefined {
  return dataNameOf(ctx, object, COMPLEX)
}

/**
 * The path of what a Ref names in a complex or a generated block, such as `complexes["Wall"].faces["<key>"]` for a face that a
 * render's `faceAt` or a comparison gave. A Ref itself can't be the start of a path, and `${elementPath(ctx, ref)}.class` can.
 *
 * Undefined if the document has no such block, and for a Ref to anything else. It doesn't check that the element is still
 * there. If another block has the name too, the path goes by index. O(blocks of the type).
 */
export function elementPath(ctx: Context, ref: cdcc.Ref | string): string | undefined {
  const [, block, rest] = /^(@block\([^)]*\))(\.\w+\[.*\]) : /.exec(typeof ref === 'string' ? ref : ref.text) ?? []
  if (block === undefined) return undefined
  const isIt = (path: string) => blockOf(cdcc.get(ctx, path) as cdcc.Ref) === block
  for (const collection of ['complexes', 'generated']) {
    const count = Number(cdcc.get(ctx, `${collection}.length`))
    for (let i = 0; i < count; i++) {
      const at = `${collection}[${i}]`
      if (!isIt(at)) continue
      const named = `${collection}[${JSON.stringify(cdcc.get(ctx, `${at}.name`))}]`
      return `${isIt(named) ? named : at}${rest}`
    }
  }
  return undefined
}

/** The collections of a complex with its elements, by a pick's domain. */
const ELEMENTS = [
  {domain: 'vert', collection: 'verts'},
  {domain: 'edge', collection: 'edges'},
  {domain: 'face', collection: 'faces'},
] as const

/** The key and the path of the face of a generated object that @p hit is on; undefined if it has none, and on a wire.
 * A body that is drawn as a copy has the keys that its faces would have in the object's mesh. */
function faceOfGenerated(ctx: Context, hit: PickedObject): {key: string; path: string} | undefined {
  if (hit.domain !== DOMAIN_FACE) return undefined
  const data = cdcc.get(ctx, `${objectPath(ctx, hit.object)}.data`) as cdcc.Ref
  const key = readText(fd.generatedHitKey(ctx, data.text, hit.instance, hit.element))
  /* By the block and not by its name, which another block can have too. */
  const path = key && elementPath(ctx, `${blockOf(data)}.faces["${key}"] : `)
  return path ? {key, path} : undefined
}

/**
 * The key of the vertex, edge or face nearest the pixel (x, y): the best hit that is an element of a complex, or a face of a
 * generated object. Returns undefined when there is no such hit (on a light, for example).
 *
 * - A wire of a generated object has no key. When the best hit is on one, the result is undefined, as the wire hides what is
 *   behind it. `cdcc.pick` says which object the wire is in.
 * - A repeated body that is drawn as a copy (an insulator, for example) has keys like any other body.
 * - A key of a generated object's face stays right after its graph has changed, as long as the graph still makes the face.
 * - Two faces of a generated object can have the same key, if its block shows several outputs. When the best hit is on such a
 *   face, the result is undefined.
 * - With `opts.domains` that leaves out faces, nothing hides what is behind. Then a vertex or an edge of a complex behind a
 *   building can be the result.
 */
export function pickKey(ctx: Context, view: ViewSpec, x: number, y: number, opts: PickOptions = {}): PickedKey | undefined {
  updateGenerated(ctx)
  for (const hit of cdcc.pick(ctx, view, x, y, opts)) {
    if (hit.element < 0) continue
    const found = {object: hit.object, pick: hit}
    const generated = dataNameOf(ctx, hit.object, GENERATED)
    if (generated !== undefined) {
      /* The hit's numbers mean something only in what the block shows now: no graph may run before this. */
      const face = faceOfGenerated(ctx, hit)
      return face && {...face, domain: 'face', complex: '', generated, ...found}
    }
    const complex = complexOf(ctx, hit.object)
    if (complex === undefined) continue
    const key = keyOfPick(topology(ctx, complex), hit)
    if (key === undefined) continue
    const {domain, collection} = ELEMENTS[hit.domain]
    return {key, domain, complex, generated: '', path: `complexes[${JSON.stringify(complex)}].${collection}["${key}"]`, ...found}
  }
  return undefined
}
