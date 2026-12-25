/**
 * Picking an element of a complex as a key (docs/plans/2026-12-22-script-geometry.md §3.9).
 *
 * `cdcc.pick` names an element of a complex by its row, which means something only at the version
 * it saw. `pickKey` picks and reads the key through a current view, with nothing in between: a
 * script that picks by itself must do the same, as an edit between the two would make the row name
 * another element.
 */
import * as cdcc from 'coredcc-script'
import type {Context, PickOptions, PickedObject, ViewSpec} from 'coredcc-script'
import {keyOfPick} from 'ubertopo-dcc'

import {updateGenerated} from './generated.ts'
import {topology} from './geometry.ts'

const COMPLEX = 'ubertopo.Complex'
const GENERATED = 'ubertopo.Generated'

/** A Ref's block part: its text without the struct name. */
const blockOf = (ref: cdcc.Ref) => ref.text.split(' : ')[0]

/** What `pickKey` found: the element's key, its domain, the complex's name, and the pick. */
export interface PickedKey {
  key: string
  domain: 'vert' | 'edge' | 'face'
  complex: string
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
 * The key of the vertex, edge or face of a complex nearest the pixel (x, y): the best hit that is an
 * element of a complex. Undefined when no such hit is there, such as on a light.
 *
 * A face of a generated object has no key yet, so the result is also undefined when one is the best hit. With
 * `opts.domains` that leaves out faces, nothing hides what is behind, for complexes too: then a vertex or an edge of a
 * complex behind the building can be the result.
 */
export function pickKey(ctx: Context, view: ViewSpec, x: number, y: number, opts: PickOptions = {}): PickedKey | undefined {
  updateGenerated(ctx)
  for (const hit of cdcc.pick(ctx, view, x, y, opts)) {
    if (hit.element < 0) continue
    const complex = complexOf(ctx, hit.object)
    if (complex === undefined) {
      if (dataNameOf(ctx, hit.object, GENERATED) !== undefined) return undefined
      continue
    }
    const key = keyOfPick(topology(ctx, complex), hit)
    if (key === undefined) continue
    const domain = hit.domain === 0 ? 'vert' : hit.domain === 1 ? 'edge' : 'face'
    return {key, domain, complex, object: hit.object, pick: hit}
  }
  return undefined
}
