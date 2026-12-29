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

/**
 * The faces, edges and vertices of the complex `complexes["<name>"]` as they are now: `for (const f of
 * topology(ctx, 'Walls').faces()) f.key()`. It is a copy, so ask for it again after an edit. The same one is returned as
 * long as the complex doesn't change. Throws ViewGone when there is no such complex.
 */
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

/** Forgets the view that `topology` keeps of the complex `name`. The functions here that edit do it themselves. A script needs
 * it only to free the memory: after `cdcc.run`, `topology` finds by itself that the complex changed. */
export function dropView(ctx: Context, name: string) {
  views.get(ctx)?.delete(name)
}

/* ---- making a complex (§3.7) ---- */

type Numbers = ArrayLike<number>
/** x, y and z, as an array: `[1, 2, 3]`. */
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

/** The options of makeComplex, box and prism. All can be left out. */
export interface MakeOptions {
  /** The block's and object's name; "Complex" by default. */
  name?: string
  /** What new ids derive from; the name by default, so a regeneration keeps its keys. */
  seed?: string
  /** Where the complex's (0, 0, 0) is; positions are relative to it. */
  origin?: Vec3
  /** Accept bent faces that project along an axis. A face that is flat except for rounding needs no option. */
  projectable?: boolean
  /** Weld vertices whose positions are exactly equal. */
  weld?: boolean
  /** Make an object for it (true by default). */
  object?: boolean
  /** Return the ids (true by default); pass false past 4.19 million vertices or faces and read them from a view. */
  returnIds?: boolean
  /** The object to put the new one under, such as another complex's `object`. */
  parent?: cdcc.Ref
  /** Select the new object, and only that. */
  select?: boolean
  /** Where the object goes in the world; the origin by default. */
  location?: Vec3
}

/** The options of makeComplex: those of box and prism, and `crossing`. All can be left out. */
export interface MakeComplexOptions extends MakeOptions {
  /** Let the faces that bound no solid cross each other, as `allowCrossing` does. For leaves, grass and cloth. The whole mesh is
   * checked then: it is refused if a face crosses a solid, or if every face bounds one. */
  crossing?: boolean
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
  /** What is wrong with the mesh, though it was made: the first faces that cross, as "FaceIntersection at faces <key> and <key>"
   * with what to do, or "RadialTie at edge <key>". Also says if faces that cross weren't looked for everywhere. */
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
 *
 * Faces that cross don't stop it, but the next edit near them is refused. `warnings` names the first few, in meshes of up to
 * 100,000 triangles. Sheets that are meant to cross, such as leaves, need `crossing: true`.
 */
export function makeComplex(ctx: Context, mesh: MeshArrays, opts: MakeComplexOptions = {}): MadeComplex {
  const inputs: Record<string, cdcc.Writable | undefined> = {
    positions: bytes('makeComplex', 'positions', mesh.positions, Float64Array),
    loops: bytes('makeComplex', 'loops', mesh.loops, Uint32Array),
    loopSizes: bytes('makeComplex', 'loopSizes', mesh.loopSizes, Uint32Array),
    faceLoops: mesh.faceLoops === undefined ? undefined : bytes('makeComplex', 'faceLoops', mesh.faceLoops, Uint32Array),
    vertIds: mesh.vertIds,
    faceIds: mesh.faceIds,
    crossing: opts.crossing,
    ...makeInputs(opts),
  }
  return madeFrom(run(ctx, 'ubertopo.complex.make', inputs))
}

/** A command's outputs (cdcc.run leaves out the inputs that are undefined). */
function run(ctx: Context, command: string, inputs: Record<string, cdcc.Writable | undefined>): Record<string, cdcc.Value> {
  return cdcc.run(ctx, command, inputs)
}

function madeFrom(out: Record<string, cdcc.Value>): MadeComplex {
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

/** makeComplex's options as the inputs of make, box and prism. */
function makeInputs(opts: MakeOptions): Record<string, cdcc.Writable | undefined> {
  return {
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
}

/**
 * Makes a box, and an object for it: `box(ctx, [4, 3, 2.5], {name: 'Walls', location: [0, 0, 1]})`. `size` is its lengths along
 * x, y and z, not two corners. It goes from the origin to the origin + `size`, so it isn't centered. Its name is "Box" by default.
 *
 * With `ubertopo.complex.box`: makeComplex with six quads, so the same options, ids and undo step. The faces are bottom,
 * top, y = 0, y = size, x = 0, x = size, and corner i is at x = i & 1, y = i >> 1 & 1, z = i >> 2 & 1 of the size.
 */
export function box(ctx: Context, size: Vec3, opts: MakeOptions = {}): MadeComplex {
  return madeFrom(run(ctx, 'ubertopo.complex.box', {size, ...makeInputs(opts)}))
}

/** What `prism` makes. */
export interface PrismShape {
  /** 3 or more; a cylinder for many. */
  sides: number
  /** Of the circle the corners are on; 1 by default. */
  radius?: number
  /** 1 by default. */
  height?: number
}

/**
 * Makes an upright prism, or a cylinder, and an object for it: `prism(ctx, {sides: 32, radius: 0.5, height: 2}, {name: 'Post'})`.
 *
 * It is around the origin's z axis, from the origin up to `height`, with `ubertopo.complex.prism`:
 * makeComplex with its sides, a bottom and a top, every face exactly planar. Its name is "Prism" by default.
 */
export function prism(ctx: Context, shape: PrismShape, opts: MakeOptions = {}): MadeComplex {
  return madeFrom(
    run(ctx, 'ubertopo.complex.prism', {sides: shape.sides, radius: shape.radius, height: shape.height, ...makeInputs(opts)})
  )
}

/** The block `complexes["<name>"]`, or a throw naming @p who. For the library's own files. */
export function complexRef(ctx: Context, who: string, name: string): cdcc.Ref {
  let block: unknown
  try {
    block = cdcc.get(ctx, `complexes[${JSON.stringify(name)}]`)
  } catch {
    block = undefined
  }
  if (!(block instanceof cdcc.Ref)) throw new Error(`${who}: there is no complex named ${JSON.stringify(name)}`)
  return block
}

/** Keys, or ids 16 bytes an element, as the commands' `keys` or `ids`. For the library's own files. */
export function elementInputs(inputs: Record<string, cdcc.Writable | undefined>, elements: readonly string[] | Uint8Array) {
  if (elements instanceof Uint8Array) inputs.ids = elements
  else inputs.keys = [...elements]
}

/** elementInputs for a command that takes every face when none are given. */
function faceInputs(who: string, inputs: Record<string, cdcc.Writable | undefined>, faces?: readonly string[] | Uint8Array) {
  if (faces === undefined) return
  if (faces.length === 0) throw new RangeError(`${who}: the list of faces is empty. Leave it out for every face`)
  elementInputs(inputs, faces)
}

/* ---- dividing faces, and moving vertices (§3.5; UberTopo's plans 2026-12-27-bent-faces and -mesh-bands) ---- */

/** Faces that were divided. A divided face's key is gone, and its pieces have new ones. */
export interface DividedFaces {
  /** The complex's version after it. */
  version: number
  /** The new faces, 16 bytes a face. */
  faceIds: Uint8Array
  /** The old face that each of them came from. */
  sourceIds: Uint8Array
  faceKeys(): string[]
  /** From the key of each divided face to the keys of its pieces. Faces that weren't divided aren't in it. */
  pieces(): Map<string, string[]>
}

function dividedFrom(out: Record<string, cdcc.Value>): DividedFaces {
  const ids = (k: string) => (out[k] instanceof Uint8Array ? (out[k] as Uint8Array) : new Uint8Array(0))
  const [faceIds, sourceIds] = [ids('faceIds'), ids('sourceIds')]
  return {
    version: Number(out.version),
    faceIds,
    sourceIds,
    faceKeys: () => keysOf(faceIds),
    pieces: () => {
      const made = new Map<string, string[]>()
      const sources = keysOf(sourceIds)
      keysOf(faceIds).forEach((key, i) => {
        const pieces = made.get(sources[i])
        if (pieces) pieces.push(key)
        else made.set(sources[i], [key])
      })
      return made
    },
  }
}

export interface TriangulateOptions {
  /** Refuse unless the complex is at this version. */
  expectVersion?: number
}

/**
 * Splits faces of the complex `complexes["<name>"]` into triangles with `ubertopo.complex.triangulate`, all of them
 * without `faces` (keys, or ids 16 bytes a face). A triangle can't be bent, so its corners can then be moved anywhere. To bend or
 * twist a mesh, `setPositions` with `split` does this in the same call, and only for the faces that need it.
 *
 * The shape, the vertices and the old edges stay, and so do materials and other values. Triangles are left alone, and aren't
 * in the result. One undo step, or none if there was nothing to split; drops the cached view.
 */
export function triangulate(
  ctx: Context,
  name: string,
  faces?: readonly string[] | Uint8Array,
  opts: TriangulateOptions = {}
): DividedFaces {
  const inputs: Record<string, cdcc.Writable | undefined> = {
    block: complexRef(ctx, 'triangulate', name),
    expectVersion: opts.expectVersion,
  }
  faceInputs('triangulate', inputs, faces)
  const out = run(ctx, 'ubertopo.complex.triangulate', inputs)
  dropView(ctx, name)
  return dividedFrom(out)
}

/** A place along a direction: a distance from the mesh's origin, or a point, which means its distance along the direction. */
export type Place = number | Vec3

/** Where cutBands cuts: `along`, and either `count` or `at`. */
export interface BandOptions {
  /** The direction in which the bands follow each other, such as [0, 0, 1] to twist about z. The cuts are square to it.
   * Its length doesn't matter. */
  along: Vec3
  /** The number of bands of equal width. */
  count?: number
  /** Where the bands begin and end; the two ends of the faces by default. There are cuts at both. Only with `count`. */
  from?: Place
  to?: Place
  /** Instead of `count`: the place of each cut, in any order, such as [0.1, 0.5]. For one cut, a list of one. */
  at?: readonly Place[]
  /** The faces to cut, as keys or as ids 16 bytes a face; all by default. */
  faces?: readonly string[] | Uint8Array
  /** Refuse unless the complex is at this version. */
  expectVersion?: number
}

/** What cutBands made. The pieces of a face are listed from its lowest band to its highest. */
export interface CutBands extends DividedFaces {
  /** How many cuts met a face, also where there were corners already. */
  cuts: number
  /** The two ends of the faces along the direction. */
  reach: [number, number]
  /** The new corners, 16 bytes a vertex. */
  vertIds: Uint8Array
  vertKeys(): string[]
  /** The keys of the faces that were to be cut as they are now: the pieces, and the faces that no cut crossed. Give them as `faces`
   * to a second call, in another direction. */
  faces: string[]
}

/** The distance that the command takes. */
function distanceOf(what: string, place: Place, along: Vec3): number {
  if (typeof place === 'number') return place
  if (!Array.isArray(place) || place.length !== 3 || !place.every(Number.isFinite)) {
    throw new TypeError(`cutBands: ${what} must be a distance along the direction, or a point [x, y, z]`)
  }
  const length = Math.hypot(...along)
  /* without a length, the command refuses the direction */
  return length > 0 ? (place[0] * along[0] + place[1] * along[1] + place[2] * along[2]) / length : 0
}

/**
 * Cuts the finished mesh `complexes["<name>"]` into bands with `ubertopo.complex.cutBands`, so that it can be bent, twisted, curved
 * or smoothed: a shape bends only where it has corners, and a box has them only at its ends.
 * `cutBands(ctx, 'Box', {along: [0, 0, 1], count: 32})` prepares a box to be twisted about z, and
 * `cutBands(ctx, 'Plate', {along: [1, 0, 0], count: 16, from: 4, to: 6})` a plate to be bent between x = 4 and x = 6.
 * Then give the corners their new places with one `setPositions` with `split: true`.
 *
 * Distances are in the mesh's own coordinates, before the object's transform, as a vertex's `position()`: a `box` begins at 0
 * and isn't centered. The shape doesn't change. Every face that a cut crosses is divided, and its pieces keep its values and
 * materials. Cut holes before the bands. One undo step; drops the cached view. The same call again changes nothing and
 * adds no undo step.
 *
 * Refused, saying how far the faces reach: a place outside them. At most 1,000 cuts in one call.
 */
export function cutBands(ctx: Context, name: string, opts: BandOptions): CutBands {
  const {along, count, from, to, at, faces, expectVersion} = opts
  const distance = (what: string, place?: Place) => (place === undefined ? undefined : distanceOf(what, place, along))
  const inputs: Record<string, cdcc.Writable | undefined> = {
    block: complexRef(ctx, 'cutBands', name),
    along,
    count,
    from: distance('from', from),
    to: distance('to', to),
    at: at?.map((place, i) => distanceOf(`at[${i}]`, place, along)),
    expectVersion,
  }
  faceInputs('cutBands', inputs, faces)
  const out = run(ctx, 'ubertopo.complex.cutBands', inputs)
  dropView(ctx, name)
  const divided = dividedFrom(out)
  const vertIds = out.vertIds instanceof Uint8Array ? out.vertIds : new Uint8Array(0)
  let now: string[]
  if (faces === undefined) now = Array.from(topology(ctx, name).faces(), (f) => f.key())
  else {
    const pieces = divided.pieces()
    now = (faces instanceof Uint8Array ? keysOf(faces) : faces).flatMap((key) => pieces.get(key) ?? [key])
  }
  const reach = Array.from(out.reach as ArrayLike<number>) as [number, number]
  return {...divided, cuts: Number(out.cuts), reach, vertIds, vertKeys: () => keysOf(vertIds), faces: now}
}

export interface SetPositionsOptions {
  /** Refuse unless the complex is at this version, such as the `version` of the view the positions came from. */
  expectVersion?: number
  /** Split the faces that the move would bend into triangles first, and no others. Without it, such a move is refused. */
  split?: boolean
}

/**
 * Moves vertices of the complex `complexes["<name>"]` with `ubertopo.complex.setPositions`. Every position is
 * written before any face is checked, so a face's corners move together, which they can't one `co` at a time.
 * `vertices` are keys, or ids 16 bytes a vertex (from a view or a make); `positions` are 3 a vertex, relative to
 * the origin, as `co`. One undo step, or none if every vertex is there already; drops the cached view. Returns the complex's
 * version after the move, and the triangles that `split` made: none without it.
 *
 * To bend, twist or smooth a mesh, first give it corners where it should bend, with `cutBands`, and then move the vertices here
 * with `split: true`. Without `split` a move that bends a face throws, naming the face, unless the complex was made
 * `projectable`. Rounding doesn't count as bending, so a shape can be turned by its corners.
 */
export function setPositions(
  ctx: Context,
  name: string,
  vertices: readonly string[] | Uint8Array,
  positions: Float64Array | Numbers,
  opts: SetPositionsOptions = {}
): DividedFaces {
  const inputs: Record<string, cdcc.Writable | undefined> = {
    block: complexRef(ctx, 'setPositions', name),
    positions: bytes('setPositions', 'positions', positions, Float64Array),
    expectVersion: opts.expectVersion,
    split: opts.split,
  }
  elementInputs(inputs, vertices)
  const out = run(ctx, 'ubertopo.complex.setPositions', inputs)
  dropView(ctx, name)
  return dividedFrom(out)
}

/* ---- operators (§3.7) ---- */

/** The options of extrude, cutHole and addFace. */
export interface OperatorOptions {
  /** What new ids derive from, with the inputs; "" by default. One seed on two touching regions, one after the
   * other, collides, and is refused as DuplicateId. */
  seed?: string
  /** Refuse unless the complex is at this version. A refused edit changes nothing but still moves the version (its
   * rollback writes the columns back), so read it again after catching one. */
  expectVersion?: number
}

/** What extrude made. Ids are 16 bytes an element; each list is parallel to the one it names. */
export interface Extruded {
  version: number
  /** The moved corners, in the order of vertSourceIds. */
  vertIds: Uint8Array
  /** The corners they were copied from, which stay with the faces around. */
  vertSourceIds: Uint8Array
  /** The side quads, in the order of sideEdgeIds. */
  sideIds: Uint8Array
  /** The edges the sides rise from. */
  sideEdgeIds: Uint8Array
  vertKeys(): string[]
  sideKeys(): string[]
}

/**
 * Moves faces of the complex `complexes["<name>"]` by `offset` with `ubertopo.complex.extrude`, joining them to where
 * they were with side quads. `faces` are keys, or ids 16 bytes a face: from the result of a make, or `key()` of a face of
 * `topology`. Faces that share edges move as one region; the moved faces keep their keys and values.
 * The offset can have any direction. One undo step; drops the cached view.
 *
 * Refused, naming the element: an offset parallel to an edge of the region's outline (a side of no area), a face
 * that the move bends (split the faces next to it with `triangulate` first, unless the complex is `projectable`), a seed
 * that collides.
 */
export function extrude(
  ctx: Context,
  name: string,
  faces: readonly string[] | Uint8Array,
  offset: Vec3,
  opts: OperatorOptions = {}
): Extruded {
  const inputs: Record<string, cdcc.Writable | undefined> = {
    block: complexRef(ctx, 'extrude', name),
    offset,
    seed: opts.seed,
    expectVersion: opts.expectVersion,
  }
  elementInputs(inputs, faces)
  const out = run(ctx, 'ubertopo.complex.extrude', inputs)
  dropView(ctx, name)
  const ids = (k: string) => (out[k] instanceof Uint8Array ? (out[k] as Uint8Array) : new Uint8Array(0))
  const made: Extruded = {
    version: Number(out.version),
    vertIds: ids('vertIds'),
    vertSourceIds: ids('vertSourceIds'),
    sideIds: ids('sideIds'),
    sideEdgeIds: ids('sideEdgeIds'),
    vertKeys: () => keysOf(made.vertIds),
    sideKeys: () => keysOf(made.sideIds),
  }
  return made
}

/**
 * Cuts a hole in the face `face` (a key) of the complex `complexes["<name>"]` with `ubertopo.complex.cutHole`.
 * `polygon` is one flat list, 3 numbers a corner, such as `[1, 0, 1, 2, 0, 1, 2, 0, 2, 1, 0, 2]`. They are relative to
 * the origin as `co`, in the face's plane except for rounding, inside its outline and clear of its other holes. A bent
 * face can't have a new hole. One undo step; drops the cached view. Returns the corners' ids and the complex's version.
 */
export function cutHole(
  ctx: Context,
  name: string,
  face: string,
  polygon: Float64Array | Numbers,
  opts: OperatorOptions = {}
): {version: number; vertIds: Uint8Array; vertKeys(): string[]} {
  const out = run(ctx, 'ubertopo.complex.cutHole', {
    block: complexRef(ctx, 'cutHole', name),
    key: face,
    polygon: bytes('cutHole', 'polygon', polygon, Float64Array),
    seed: opts.seed,
    expectVersion: opts.expectVersion,
  })
  dropView(ctx, name)
  const vertIds = out.vertIds instanceof Uint8Array ? out.vertIds : new Uint8Array(0)
  return {version: Number(out.version), vertIds, vertKeys: () => keysOf(vertIds)}
}

export interface AddFaceOptions extends OperatorOptions {
  /** The corners of each loop, the outer one first, if the face has holes. One loop by default. */
  loopSizes?: readonly number[]
  /** Let the new face cross others that may cross too (`allowCrossing`). It does nothing if the face closes a solid. */
  crossing?: boolean
}

/**
 * Adds a face over corners that exist to the complex `complexes["<name>"]` with `ubertopo.complex.addFace`, such as one
 * that closes a hole. `corners` are keys of vertices, or ids 16 bytes a corner, in order round the face; for a face
 * with holes, loop after loop. The `vertKeys` of one of `openLoops`, an output of `ubertopo.complex.validate`, can be
 * passed as they are. The face is turned to fit its neighbours; `turned` says if that is against the order given.
 * One undo step; drops the cached view. Returns the face's key and the complex's version.
 *
 * Refused, naming the element: corners that don't lie in one plane (use several faces, such as triangles), and a face
 * that lies on another or runs through one, unless `crossing` is set and the other may cross too.
 */
export function addFace(
  ctx: Context,
  name: string,
  corners: readonly string[] | Uint8Array,
  opts: AddFaceOptions = {}
): {version: number; faceKey: string; turned: boolean} {
  const inputs: Record<string, cdcc.Writable | undefined> = {
    block: complexRef(ctx, 'addFace', name),
    loopSizes: opts.loopSizes && [...opts.loopSizes],
    crossing: opts.crossing,
    seed: opts.seed,
    expectVersion: opts.expectVersion,
  }
  elementInputs(inputs, corners)
  const out = run(ctx, 'ubertopo.complex.addFace', inputs)
  dropView(ctx, name)
  return {version: Number(out.version), faceKey: String(out.faceKey), turned: Boolean(out.turned)}
}

/* ---- columns (§3.6) ---- */

/** The domains a script writes: their elements have keys. */
export type ColumnDomain = 'verts' | 'edges' | 'faces'
/** The domains readColumn reads; coedges, loops and regions whole only. */
export type ReadDomain = ColumnDomain | 'coedges' | 'loops' | 'regions'
/** The types addColumn makes: litestl's type keys. */
export type ColumnType = 'f32' | 'f64' | 'i32' | 'u32' | 'f32x2' | 'f32x3' | 'f64x2' | 'f64x3' | 'bool'

/** A column as listColumns gives it. */
export interface ColumnInfo {
  domain: ReadDomain
  name: string
  /** litestl's type key, such as "f32x2"; builtins have others too ("h128", "u8"). */
  type: string
  /** Bytes a value. */
  size: number
  /** Whether setColumn may write it: not a builtin, topology, a UV layout's or one UberTopo keeps for itself. */
  writable: boolean
  /** A UV layout's column: the layout's name, decoded ("UVMap.001"), and the role ("coord", "seam", ...). */
  layout?: string
  role?: string
}

/** The typed array a column's values come in, and how many of its elements make one value. */
type Values = Float32Array | Float64Array | Int32Array | Uint32Array | Uint8Array
type ValuesKind = Float32ArrayConstructor | Float64ArrayConstructor | Int32ArrayConstructor | Uint32ArrayConstructor | Uint8ArrayConstructor

function valuesOf(type: string): {Kind: ValuesKind; width: number} {
  const m = /^(f32|f64|i32|u32)(?:x([234]))?$/.exec(type)
  if (m === null) return {Kind: Uint8Array, width: 1} /* bool, and the raw bytes of any other type */
  const Kind = {f32: Float32Array, f64: Float64Array, i32: Int32Array, u32: Uint32Array}[m[1] as 'f32']
  return {Kind, width: m[2] === undefined ? 1 : Number(m[2])}
}

/** Every column of the complex `complexes["<name>"]`, builtins too, with `ubertopo.complex.listColumns`. A column holds one
 * value for each vertex, edge or face, such as a weight. */
export function listColumns(ctx: Context, name: string): ColumnInfo[] {
  const out = cdcc.run(ctx, 'ubertopo.complex.listColumns', {block: complexRef(ctx, 'listColumns', name)})
  const col = (k: string) => (Array.isArray(out[k]) ? (out[k] as unknown[]) : [])
  const [domains, names, types, sizes, writable, layouts, roles] = ['domains', 'names', 'types', 'sizes', 'writable', 'layouts', 'roles'].map(col)
  return domains.map((d, i) => {
    const info: ColumnInfo = {
      domain: String(d) as ReadDomain,
      name: String(names[i]),
      type: String(types[i]),
      size: Number(sizes[i]),
      writable: Boolean(writable[i]),
    }
    if (layouts[i] !== '') {
      info.layout = String(layouts[i])
      info.role = String(roles[i])
    }
    return info
  })
}

/** The column, or a throw naming @p who. */
function columnInfo(ctx: Context, who: string, name: string, domain: ReadDomain, column: string): ColumnInfo {
  const info = listColumns(ctx, name).find((c) => c.domain === domain && c.name === column)
  if (info === undefined) throw new Error(`${who}: the complex ${JSON.stringify(name)} has no ${domain} column ${JSON.stringify(column)}`)
  return info
}

/**
 * Makes sure the complex `complexes["<name>"]` has the column, with `ubertopo.complex.addColumn`: true if it was
 * added (its own undo step), false if one of that name and type was there already (no step). `defaultValue` is one
 * value, components for a vector type; zero by default. A column of that name and another type throws.
 */
export function ensureColumn(
  ctx: Context,
  name: string,
  domain: ColumnDomain,
  column: string,
  type: ColumnType,
  defaultValue?: ArrayLike<number>
): boolean {
  const inputs: Record<string, cdcc.Writable | undefined> = {block: complexRef(ctx, 'ensureColumn', name), domain, name: column, type}
  if (defaultValue !== undefined) {
    const {Kind, width} = valuesOf(type)
    if (defaultValue.length !== width) throw new RangeError(`ensureColumn: a ${type} default has ${width} components, not ${defaultValue.length}`)
    const typed = Kind.from(defaultValue)
    inputs.default = new Uint8Array(typed.buffer, typed.byteOffset, typed.byteLength)
  }
  try {
    cdcc.run(ctx, 'ubertopo.complex.addColumn', inputs)
  } catch (e) {
    if (e instanceof cdcc.ScriptError && e.code === cdcc.StatusCode.AlreadyExists) return false
    throw e
  }
  dropView(ctx, name)
  return true
}

export interface SetColumnOptions {
  /** Refuse unless the complex is at this version. */
  expectVersion?: number
}

/**
 * Writes a column of the complex `complexes["<name>"]` on the elements given (keys, or ids 16 bytes each), with
 * `ubertopo.complex.setColumn`. `values` is the column's typed array (Float32Array for f32 and f32xN, Float64Array
 * for f64 and f64xN, Int32Array, Uint32Array, Uint8Array for bool), N components an element in input order; another
 * typed array throws, as one twice as long would pass the byte count. One undo step, or none if the column has all these
 * values already. Returns the version after it.
 */
export function setColumn(
  ctx: Context,
  name: string,
  domain: ColumnDomain,
  column: string,
  elements: readonly string[] | Uint8Array,
  values: Values,
  opts: SetColumnOptions = {}
): number {
  const info = columnInfo(ctx, 'setColumn', name, domain, column)
  const {Kind, width} = valuesOf(info.type)
  if (!(values instanceof Kind)) {
    throw new TypeError(`setColumn: the ${info.type} column ${JSON.stringify(column)} takes a ${Kind.name}, not a ${values.constructor.name}`)
  }
  const count = elements instanceof Uint8Array ? elements.length / 16 : elements.length
  if (values.length !== count * width) {
    throw new RangeError(`setColumn: ${values.length} values for ${count} elements of ${width} component${width === 1 ? '' : 's'}`)
  }
  const inputs: Record<string, cdcc.Writable | undefined> = {
    block: complexRef(ctx, 'setColumn', name),
    domain,
    name: column,
    values: new Uint8Array(values.buffer, values.byteOffset, values.byteLength),
    expectVersion: opts.expectVersion,
  }
  elementInputs(inputs, elements)
  for (const k of Object.keys(inputs)) if (inputs[k] === undefined) delete inputs[k]
  const out = cdcc.run(ctx, 'ubertopo.complex.setColumn', inputs)
  dropView(ctx, name)
  return Number(out.version)
}

export interface ReadColumnOptions {
  /** Keys, or ids 16 bytes each: the values of these, in this order. The whole column, in row order, otherwise. */
  elements?: readonly string[] | Uint8Array
  /** Refuse unless the complex is at this version, such as a view's, whose rows a whole column then matches. */
  expectVersion?: number
}

/** A column's values (see setColumn for the typed array of each type) and the version they are of. */
export interface ColumnValues {
  version: number
  type: string
  values: Values
}

/**
 * Reads a column of the complex `complexes["<name>"]` with `ubertopo.complex.readColumn`: of the elements given, in
 * their order, or whole, one value a row in row order with dead rows, as a view's columns are (its `live` columns
 * say which rows count). Coedge, loop and region columns are read whole.
 */
export function readColumn(ctx: Context, name: string, domain: ReadDomain, column: string, opts: ReadColumnOptions = {}): ColumnValues {
  const inputs: Record<string, cdcc.Writable | undefined> = {
    block: complexRef(ctx, 'readColumn', name),
    domain,
    name: column,
    expectVersion: opts.expectVersion,
  }
  if (opts.elements !== undefined) elementInputs(inputs, opts.elements)
  for (const k of Object.keys(inputs)) if (inputs[k] === undefined) delete inputs[k]
  const out = cdcc.run(ctx, 'ubertopo.complex.readColumn', inputs)
  const type = String(out.type)
  const raw = out.values instanceof Uint8Array ? out.values : new Uint8Array(0)
  const {Kind} = valuesOf(type)
  /* a copy, aligned for the typed array */
  const copy = new Uint8Array(raw)
  return {version: Number(out.version), type, values: new Kind(copy.buffer, 0, copy.byteLength / Kind.BYTES_PER_ELEMENT)}
}

/**
 * The UVs of a layout of the complex `complexes["<name>"]`, by the layout's name as a script knows it ("UVMap.001"):
 * two floats a coedge in row order, dead coedges too, NaN where a corner has none. A coedge's UV is its start
 * vertex's corner of its face.
 */
export function uvCoords(ctx: Context, name: string, layout: string): {version: number; coords: Float32Array} {
  const col = listColumns(ctx, name).find((c) => c.layout === layout && c.role === 'coord')
  if (col === undefined) throw new Error(`uvCoords: the complex ${JSON.stringify(name)} has no UV layout ${JSON.stringify(layout)}`)
  const r = readColumn(ctx, name, 'coedges', col.name)
  return {version: r.version, coords: r.values as Float32Array}
}
