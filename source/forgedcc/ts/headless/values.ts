/**
 * Values as JSON, both ways.
 *
 * - Numbers, texts, lists and structs are plain JSON, and an absent value is null.
 * - A pointer is `{"ref": "@block(...) : Type"}`. As an input, `{"path": "scene.objects[0]"}` works too.
 * - Bytes are `{"hex": "..."}`.
 * - An enum is its key, and flags are a list of their keys.
 * - Going out, an integer past 2^53, an infinity and NaN are texts. Coming in, they are refused.
 *
 * **An object whose only field is `ref`, `path`, `hex` or `struct` always has the meaning above.** A struct
 * value that has just one such field is written `{"struct": {"path": "..."}}`, in both directions.
 */
import * as cdcc from 'coredcc-script'
import {Ref, type Context, type NamedValue, type Writable} from 'coredcc-script'

import {ParamsError, Refusal} from './errors.ts'

/** What a definition says that matters here: of a member, an input, an output, or a part of one. */
export interface ValueDef {
  kind?: string
  name?: string
  items?: {key: string; value: number | string}[]
  /** Of a list's items. */
  item?: ValueDef
  /** Of a struct value's fields. */
  fields?: ValueDef[]
}

export type Json = null | boolean | number | string | Json[] | {[name: string]: Json}

const tags: ReadonlySet<string> = new Set(['ref', 'path', 'hex', 'struct'])

/** Returns the name of @p x's field if @p x has exactly one field and that field's name is a tag. */
function tagOf(x: object): string | undefined {
  const keys = Object.keys(x)
  return keys.length === 1 && tags.has(keys[0]) ? keys[0] : undefined
}

/** Marks a struct that would otherwise be read as a pointer, a path or bytes. */
export const tagged = (fields: {[name: string]: Json}): Json => (tagOf(fields) ? {struct: fields} : fields)

/** The type a ref ends with: `@block(...) : coredcc.Object`. A type with a colon in it is quoted. */
export function typeOf(ref: Ref): string | undefined {
  const type = / : ("(?:[^"\\]|\\.)*"|[^\s"]+)$/.exec(ref.text)?.[1]
  return type?.startsWith('"') ? (JSON.parse(type) as string) : type
}

/* ---- out ---- */

function numberOut(x: number | bigint, def: ValueDef | undefined): Json {
  if (def?.items) {
    if (def.kind === 'Flags') {
      const bits = BigInt(x)
      return def.items.filter((i) => BigInt(i.value) !== 0n && (bits & BigInt(i.value)) === BigInt(i.value)).map((i) => i.key)
    }
    const item = def.items.find((i) => String(i.value) === String(x))
    if (item) return item.key
  }
  return typeof x === 'bigint' || !Number.isFinite(x) ? String(x) : x
}

/** @p v as JSON. @p def gives enums their keys; a value whose def isn't known stays a number. */
export function toJson(v: NamedValue, def?: ValueDef): Json {
  if (v === undefined) return null
  if (typeof v === 'number' || typeof v === 'bigint') return numberOut(v, def)
  if (typeof v === 'string' || typeof v === 'boolean') return v
  if (v instanceof Ref) return {ref: v.text}
  if (v instanceof Uint8Array) return {hex: Buffer.from(v.buffer, v.byteOffset, v.byteLength).toString('hex')}
  if (Array.isArray(v)) return (v as NamedValue[]).map((item) => toJson(item, def?.item))
  /* Without a prototype, so that a field named __proto__ is data. */
  const out: {[name: string]: Json} = Object.create(null)
  for (const [name, field] of Object.entries(v)) out[name] = toJson(field, def?.fields?.find((f) => f.name === name))
  return tagged(out)
}

/* ---- in ---- */

/* More than coredcc takes, so that its own message comes first. */
const maxDepth = 64

/**
 * JSON text as a value, refusing numbers that wouldn't arrive as they were written: whole numbers past 2^53, and
 * numbers too large for a double.
 */
export function parseJson(text: string): unknown {
  return JSON.parse(text, (_key, value: unknown, context?: {source?: string}) => {
    if (typeof value !== 'number') return value
    if (!Number.isFinite(value)) throw new ParamsError(`${context?.source ?? 'a number'} is too large`)
    const source = context?.source
    if (source !== undefined && source.length > 15 && /^-?\d+$/.test(source)) {
      if (Math.abs(value) > 2 ** 53 || BigInt(source) !== BigInt(value)) {
        throw new ParamsError(`${source} is a whole number past 2^53, which JSON can't carry exactly: write ${value.toExponential()} if a float is meant`)
      }
    }
    return value
  })
}

function pointerAt(ctx: Context, path: string): Ref {
  const v = cdcc.get(ctx, path)
  if (v instanceof Ref) return v
  const what = v === undefined ? 'is empty' : 'is a value, not something to point to'
  throw new Refusal('TypeMismatch', `{"path": ${JSON.stringify(path)}}: it ${what}`)
}

function taggedIn(ctx: Context, tag: string, x: unknown, depth: number): Writable {
  if (tag === 'struct') {
    if (typeof x !== 'object' || x === null || Array.isArray(x)) throw new ParamsError('{"struct": ...} takes an object, the fields')
    return fieldsIn(ctx, x, depth)
  }
  if (typeof x !== 'string') {
    throw new ParamsError(`{"${tag}": ...} takes a text. A struct with the field ${tag} alone is written {"struct": {"${tag}": ...}}`)
  }
  if (tag === 'ref') return new Ref(x)
  if (tag === 'path') return pointerAt(ctx, x)
  if (x.length % 2 !== 0 || !/^[0-9a-f]*$/i.test(x)) throw new ParamsError('{"hex": ...} takes two hex digits for each byte')
  return new Uint8Array(Buffer.from(x, 'hex'))
}

function fieldsIn(ctx: Context, x: object, depth: number): Writable {
  const out: Record<string, Writable> = Object.create(null)
  for (const [name, field] of Object.entries(x)) out[name] = fromJson(ctx, field, depth + 1)
  return out
}

/** A value for coredcc from parsed JSON. */
export function fromJson(ctx: Context, x: unknown, depth = 0): Writable {
  if (depth > maxDepth) throw new ParamsError(`a value nested more than ${maxDepth} levels`)
  if (x === null || typeof x === 'boolean' || typeof x === 'number' || typeof x === 'string') return x
  if (Array.isArray(x)) return x.map((item) => fromJson(ctx, item, depth + 1))
  const tag = tagOf(x as object)
  return tag ? taggedIn(ctx, tag, (x as Record<string, unknown>)[tag], depth) : fieldsIn(ctx, x as object, depth)
}
