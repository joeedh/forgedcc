/**
 * Permission for sheets to cross each other (UberTopo's plan docs/plans/2026-12-28-crossing-sheets.md): `allowCrossing` and
 * `forbidCrossing`. The guide is docs/scripting-geometry.md, "Sheets that cross".
 */
import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'

import {complexRef, dropView, elementInputs} from './geometry.ts'

export interface CrossingOptions {
  /** Refuse unless the complex is at this version. */
  expectVersion?: number
}

/** What allowCrossing and forbidCrossing did. */
export interface CrossingChange {
  /** The complex's version after it. */
  version: number
  /** How many faces got the permission, or lost it. Faces that already were as asked don't count. */
  changed: number
}

function setCrossing(
  ctx: Context,
  who: string,
  name: string,
  allowed: boolean,
  faces: readonly string[] | Uint8Array | undefined,
  opts: CrossingOptions
): CrossingChange {
  const inputs: Record<string, cdcc.Writable | undefined> = {
    block: complexRef(ctx, who, name),
    allowed,
    expectVersion: opts.expectVersion,
  }
  if (faces !== undefined) {
    if (faces.length === 0) {
      const all = allowed ? 'every face that bounds no solid' : 'every face that has the permission'
      throw new RangeError(`${who}: the list of faces is empty. Leave it out for ${all}`)
    }
    elementInputs(inputs, faces)
  }
  const out = cdcc.run(ctx, 'ubertopo.complex.setCrossing', inputs)
  dropView(ctx, name)
  return {version: Number(out.version), changed: Number(out.changed)}
}

/**
 * Allows sheets of the complex `complexes["<name>"]` to cross, touch or lie on each other, as leaves, grass and overlapping cloth
 * do, with `ubertopo.complex.setCrossing`. `faces` are keys, or ids 16 bytes a face. Without them it is every face that bounds
 * no solid. For new faces, `makeComplex` and `addFace` have the option `crossing`.
 *
 * - **Two faces may cross only if both have the permission** and neither bounds a solid. It is saved with the complex, and the
 *   pieces of a face that is divided keep it.
 * - A sheet can't cross a solid, such as a leaf in a trunk. Make the sheet an object of its own: objects may cross.
 * - It is for sheets that are meant to cross, not a way round a refusal: an accident is no longer refused then.
 *   `ubertopo.complex.validate` lists the faces that cross.
 * - Sheets that lie flat on each other flicker in pictures. Leave a small gap.
 *
 * Refused, naming the face: one that bounds a solid. One undo step, or none if nothing changed; drops the cached view.
 */
export function allowCrossing(
  ctx: Context,
  name: string,
  faces?: readonly string[] | Uint8Array,
  opts: CrossingOptions = {}
): CrossingChange {
  return setCrossing(ctx, 'allowCrossing', name, true, faces, opts)
}

/**
 * Takes away what `allowCrossing` gave, from `faces`, or without them from every face that has it. Refused while one of the faces
 * crosses or touches another, naming both: move them apart first. One undo step, or none if nothing changed; drops the cached view.
 */
export function forbidCrossing(
  ctx: Context,
  name: string,
  faces?: readonly string[] | Uint8Array,
  opts: CrossingOptions = {}
): CrossingChange {
  return setCrossing(ctx, 'forbidCrossing', name, false, faces, opts)
}
