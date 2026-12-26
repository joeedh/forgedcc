/**
 * Which materials the parts of an object are drawn with (docs/materials.md). A mesh states names, such as `brick`, and what a
 * name means on an object is a rule: `from` says which step of it answered.
 */
import {Ref, ScriptError, type Context} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'

import {updateGenerated} from './generated.ts'

/** Where a material came from: assigned to the object for this name, or to its data; the document's only material with the
 * name; assigned to the object without a name, or to its data. With 'none' the part is drawn in the default grey. */
export type MaterialStep = 'objectPair' | 'dataPair' | 'name' | 'object' | 'data' | 'none'

export interface PartMaterial {
  name: string
  material: Ref | undefined
  from: MaterialStep
  /** Several of the document's materials have the name, so none was taken by it. */
  several: boolean
}

export interface ObjectMaterials {
  /** One for each name that the mesh states, or the object's list of copies, also for one that no triangle has. Empty for an
   * object without names. */
  parts: PartMaterial[]
  /** How many copies of meshes the object has in its list; missing for an object without a list. */
  instances?: number
  /** Why the names can't be told: the object's `materialNames` failed, or its list of copies can't be read. */
  error?: string
}

/** The materials of each of @p objects, in their order. It draws nothing and reads no triangles. It runs procedural graphs
 * that have changed first, so that a generated object has the names of what its graph makes now. */
export function objectMaterials(ctx: Context, objects: readonly Ref[]): ObjectMaterials[] {
  updateGenerated(ctx)
  const host = (ctx as unknown as {__host: Host}).__host /* coredcc's Session keeps it there */
  using found = fd.objectMaterials(host, objects.map((o) => o.text) as never)
  if (!found.status.ok()) throw ScriptError.from(found.status)
  return objects.map((_, i) => {
    const [names, materials, from] = [found.names(i), found.materials(i), found.from(i)].map((list) => Array.from(list as Iterable<string>))
    const several = Array.from(found.several(i) as Iterable<number>)
    const parts = names.map((name, n) => ({
      name,
      material: materials[n] ? new Ref(materials[n]) : undefined,
      from: from[n] as MaterialStep,
      several: several[n] !== 0,
    }))
    const [error, instances] = [found.error(i), Number(found.instances(i))]
    return {parts, ...(instances >= 0 ? {instances} : {}), ...(error ? {error} : {})}
  })
}
