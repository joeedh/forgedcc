/**
 * What a script returned, as JSON. Values have the forms of values.ts. What has none there becomes a text, or a list,
 * so that any result says something and none is an error:
 *
 * - a typed array is a list of its numbers; a Uint8Array or an ArrayBuffer is `{"hex": "..."}`;
 * - a Set is a list, and a Map a list of `[key, value]`;
 * - a bigint is a text, and a Date its ISO form;
 * - functions, symbols, errors and instances of classes are texts as Node shows them;
 * - an object inside itself is `[Circular]`.
 */
import {inspect} from 'node:util'

import {Ref} from 'coredcc-script'

import {tagged, type Json} from '../values.ts'
import {firstOf} from './printed.ts'

/** About how many characters a result may have. As much as a request. */
export const resultLimit = 16 * 1024 * 1024
/** Deeper than this, a value is its text. */
const maxDepth = 100

export interface ScriptResult {
  result: Json
  /** There was more: `[left out]` stands where it was cut, and long texts and bytes end early. */
  resultCut?: true
}

export function resultJson(value: unknown, limit = resultLimit): ScriptResult {
  const writer = new Writer(limit)
  const result = writer.value(value, 0)
  return writer.cut ? {result, resultCut: true} : {result}
}

const hexOf = (bytes: Uint8Array) => Buffer.from(bytes.buffer, bytes.byteOffset, bytes.byteLength).toString('hex')

function isPlain(x: object): boolean {
  const proto = Object.getPrototypeOf(x)
  return proto === null || proto === Object.prototype
}

/** Text as console.log would show it, in short. */
function show(x: unknown): string {
  if (x instanceof Error) return String(x)
  return inspect(x, {depth: 1, maxArrayLength: 20, maxStringLength: 1000, breakLength: Infinity})
}

class Writer {
  cut = false
  /** The objects this value is in. */
  private readonly within = new Set<object>()

  constructor(private left: number) {}

  value(x: unknown, depth: number): Json {
    if (this.left <= 0) return this.leftOut()
    try {
      return this.any(x, depth)
    } catch (e) {
      /* A getter or a proxy of the script threw. */
      return this.text(`[can't be read: ${thrownText(e)}]`)
    }
  }

  private any(x: unknown, depth: number): Json {
    this.left -= 4
    if (x === undefined || x === null) return null
    if (typeof x === 'boolean') return x
    if (typeof x === 'number') {
      this.left -= 8
      return Number.isFinite(x) ? x : String(x)
    }
    if (typeof x === 'string') return this.text(x)
    if (typeof x === 'bigint') return this.text(String(x))
    if (typeof x !== 'object') return this.text(show(x))
    if (x instanceof Ref) return {ref: this.text(x.text)}
    if (x instanceof Date) return Number.isNaN(x.getTime()) ? 'Invalid Date' : x.toISOString()
    if (x instanceof Uint8Array) return this.hex(x)
    if (x instanceof ArrayBuffer || x instanceof SharedArrayBuffer) return this.hex(new Uint8Array(x))
    if (x instanceof DataView) return this.hex(new Uint8Array(x.buffer, x.byteOffset, x.byteLength))
    if (this.within.has(x)) return this.text('[Circular]')
    if (depth >= maxDepth) {
      this.cut = true
      return this.text(`[more than ${maxDepth} levels deep]`)
    }
    this.within.add(x)
    try {
      if (Array.isArray(x)) return this.list(x, depth)
      /* Any other view is a typed array of numbers or bigints. */
      if (ArrayBuffer.isView(x)) return this.list(x as unknown as ArrayLike<unknown>, depth)
      if (x instanceof Set) return this.list([...x], depth)
      if (x instanceof Map) return this.list([...x], depth)
      return isPlain(x) ? this.fields(x, depth) : this.text(show(x))
    } finally {
      this.within.delete(x)
    }
  }

  private list(x: ArrayLike<unknown>, depth: number): Json[] {
    const out: Json[] = []
    for (let i = 0; i < x.length; i++) {
      if (this.left <= 0) {
        out.push(this.leftOut())
        break
      }
      out.push(this.value(x[i], depth + 1))
    }
    return out
  }

  private fields(x: object, depth: number): Json {
    /* Without a prototype, so that a field named __proto__ is data. */
    const out: {[name: string]: Json} = Object.create(null)
    for (const name of Object.keys(x)) {
      if (this.left <= 0) {
        out['[left out]'] = this.leftOut()
        break
      }
      this.left -= name.length
      let field: unknown
      try {
        field = (x as Record<string, unknown>)[name]
      } catch (e) {
        out[name] = this.text(`[can't be read: ${thrownText(e)}]`)
        continue
      }
      out[name] = this.value(field, depth + 1)
    }
    return tagged(out)
  }

  private text(s: string): string {
    if (s.length > this.left) {
      this.cut = true
      s = firstOf(s, Math.max(this.left, 0))
    }
    this.left -= s.length
    return s
  }

  private hex(bytes: Uint8Array): Json {
    const room = Math.max(this.left, 0) >> 1
    if (bytes.length > room) this.cut = true
    const kept = bytes.subarray(0, room)
    this.left -= kept.length * 2
    return {hex: hexOf(kept)}
  }

  private leftOut(): string {
    this.cut = true
    return '[left out]'
  }
}

/** What was thrown, in one short text, whatever it is. */
export function thrownText(e: unknown): string {
  try {
    return (e instanceof Error ? `${e.name}: ${e.message}` : show(e)).slice(0, 10_000)
  } catch {
    return 'something that has no text'
  }
}
