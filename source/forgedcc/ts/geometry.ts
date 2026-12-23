/**
 * forgedcc's geometry helpers for scripts (docs/plans/2026-12-22-script-geometry.md §3.9): UberTopo
 * complexes made, edited and read through commands and the datapath, with typed arrays in and out.
 *
 * Views: `topology(ctx, name)` gives the complex's cached view while it is current, and a new one
 * once the complex has changed. The helpers here that edit a complex drop its view. A script that
 * edits by `cdcc.run` itself gets a stale view, which throws StaleView at its next column load: it
 * never gives wrong answers.
 */
import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'
import {BYTES_CAP, DatapathSource, Topology, keysOf} from 'ubertopo-dcc'

const views = new WeakMap<Context, Map<string, Topology>>()

/** The view of the complex `complexes["<name>"]` at its current version. Throws ViewGone when there
 * is no such complex. */
export function topology(ctx: Context, name: string): Topology {
  let byName = views.get(ctx)
  if (byName === undefined) {
    byName = new Map()
    views.set(ctx, byName)
  }
  const cached = byName.get(name)
  if (cached !== undefined) {
    try {
      if (cached.isCurrent()) return cached
    } catch {
      /* gone or replaced: a new source says which */
    }
  }
  const view = Topology.open(new DatapathSource(ctx, name))
  byName.set(name, view)
  return view
}

/** Forgets the cached view of a complex, after an edit. */
export function dropView(ctx: Context, name: string) {
  views.get(ctx)?.delete(name)
}

/* ---- making a complex (§3.7) ---- */

type Numbers = ArrayLike<number>
type Vec3 = [number, number, number]

/** A mesh as flat arrays: `positions` 3 a vertex, relative to the origin; `loops` the vertex indices of every loop
 * back to back, `loopSizes` the corners of each; `faceLoops` the loops of each face, its outer loop first, when a
 * face has holes (one loop a face without it). */
export interface MeshArrays {
  positions: Float64Array | Numbers
  loops: Uint32Array | Numbers
  loopSizes: Uint32Array | Numbers
  faceLoops?: Uint32Array | Numbers
  /** Explicit ids, 16 bytes each (from a view or an earlier make), in place of ids from `seed`. */
  vertIds?: Uint8Array
  faceIds?: Uint8Array
}

export interface MakeOptions {
  /** The block's and object's name; "Complex" by default. */
  name?: string
  /** What new ids derive from; the name by default, so a regeneration keeps its keys. */
  seed?: string
  /** Where the complex's (0, 0, 0) is; positions are relative to it. */
  origin?: Vec3
  /** Accept faces that aren't exactly planar but project along an axis. */
  projectable?: boolean
  /** Weld vertices whose positions are exactly equal. */
  weld?: boolean
  /** Make an object for it (true by default). */
  object?: boolean
  /** Return the ids (true by default); pass false past 4.19 million vertices or faces and read them from a view. */
  returnIds?: boolean
  parent?: cdcc.Ref
  select?: boolean
  /** Where the object goes in the world; the origin by default. */
  location?: Vec3
}

/** What makeComplex made. Keys are in input order; after a weld, a corner has the key of the vertex kept. */
export interface MadeComplex {
  complex: cdcc.Ref
  /** Undefined with `object: false`. */
  object?: cdcc.Ref
  /** Undefined with `returnIds: false`. */
  vertIds?: Uint8Array
  faceIds?: Uint8Array
  vertKeys(): string[]
  faceKeys(): string[]
  /** The Builder's warnings, such as "RadialTie at edge <key>", which don't stop the build. */
  warnings: string[]
}

const littleEndian = new Uint8Array(new Uint16Array([1]).buffer)[0] === 1

/** A typed array's bytes, without a copy when it already is one (a subarray included), checked against the cap. */
function bytes(who: string, name: string, values: Numbers, Kind: Float64ArrayConstructor | Uint32ArrayConstructor): Uint8Array {
  if (!littleEndian) throw new Error(`${who}: the arrays go to C++ little-endian, and this machine is not`)
  const size = values.length * Kind.BYTES_PER_ELEMENT
  if (size > BYTES_CAP) {
    throw new RangeError(`${who}: ${name} would be ${size} bytes, over the ${BYTES_CAP} a value holds`)
  }
  const typed = values instanceof Kind ? values : Kind.from(values)
  return new Uint8Array(typed.buffer, typed.byteOffset, typed.byteLength)
}

/**
 * Makes a complex from flat arrays with `ubertopo.complex.make`, and an object for it unless `object` is false.
 * One undo step. A refusal (sizes that don't add up, a corner naming no vertex, a non-planar face) throws with the
 * command's message, which names the face or the corner.
 */
export function makeComplex(ctx: Context, mesh: MeshArrays, opts: MakeOptions = {}): MadeComplex {
  const inputs: Record<string, cdcc.Writable | undefined> = {
    positions: bytes('makeComplex', 'positions', mesh.positions, Float64Array),
    loops: bytes('makeComplex', 'loops', mesh.loops, Uint32Array),
    loopSizes: bytes('makeComplex', 'loopSizes', mesh.loopSizes, Uint32Array),
    faceLoops: mesh.faceLoops === undefined ? undefined : bytes('makeComplex', 'faceLoops', mesh.faceLoops, Uint32Array),
    vertIds: mesh.vertIds,
    faceIds: mesh.faceIds,
    name: opts.name,
    seed: opts.seed,
    origin: opts.origin,
    projectable: opts.projectable,
    weld: opts.weld,
    object: opts.object,
    returnIds: opts.returnIds,
    parent: opts.parent,
    select: opts.select,
    location: opts.location,
  }
  for (const k of Object.keys(inputs)) if (inputs[k] === undefined) delete inputs[k]
  const out = cdcc.run(ctx, 'ubertopo.complex.make', inputs)
  const vertIds = out.vertIds instanceof Uint8Array ? out.vertIds : undefined
  const faceIds = out.faceIds instanceof Uint8Array ? out.faceIds : undefined
  return {
    complex: out.complex as cdcc.Ref,
    object: out.object instanceof cdcc.Ref ? out.object : undefined,
    vertIds,
    faceIds,
    vertKeys: () => (vertIds ? keysOf(vertIds) : []),
    faceKeys: () => (faceIds ? keysOf(faceIds) : []),
    warnings: Array.isArray(out.warnings) ? out.warnings.map(String) : [],
  }
}

/* ---- moving vertices (§3.5) ---- */

export interface SetPositionsOptions {
  /** Refuse unless the complex is at this version, such as the `version` of the view the positions came from. */
  expectVersion?: number
}

/**
 * Moves vertices of the complex `complexes["<name>"]` with `ubertopo.complex.setPositions`. Every position is
 * written before any face is checked, so a face's corners move together, which they can't one `co` at a time.
 * `vertices` are keys, or ids 16 bytes a vertex (from a view or a make); `positions` are 3 a vertex, relative to
 * the origin, as `co`. One undo step; drops the cached view. Returns the complex's version after the move.
 *
 * A face the move bends throws, naming the face, unless the complex was made `projectable`. Rounding bends the
 * faces of a rotation by positions, so to turn a complex, turn its object.
 */
export function setPositions(
  ctx: Context,
  name: string,
  vertices: readonly string[] | Uint8Array,
  positions: Float64Array | Numbers,
  opts: SetPositionsOptions = {}
): number {
  let block: unknown
  try {
    block = cdcc.get(ctx, `complexes[${JSON.stringify(name)}]`)
  } catch {
    block = undefined
  }
  if (!(block instanceof cdcc.Ref)) throw new Error(`setPositions: there is no complex named ${JSON.stringify(name)}`)
  const inputs: Record<string, cdcc.Writable | undefined> = {
    block,
    positions: bytes('setPositions', 'positions', positions, Float64Array),
    expectVersion: opts.expectVersion,
  }
  if (vertices instanceof Uint8Array) inputs.ids = vertices
  else inputs.keys = [...vertices]
  for (const k of Object.keys(inputs)) if (inputs[k] === undefined) delete inputs[k]
  const out = cdcc.run(ctx, 'ubertopo.complex.setPositions', inputs)
  dropView(ctx, name)
  return Number(out.version)
}
