/** What a method is, and how its parameters are checked. */
import type {OpenDocument} from '../document.ts'
import {ParamsError} from '../errors.ts'
import type {Server} from '../server.ts'
import type {Style} from '../style.ts'

/** A value's JSON Schema: only what `checkValue` knows. Without a type, any value. */
export interface ValueSchema {
  type?: 'string' | 'boolean' | 'object' | 'array' | 'number' | 'integer'
  description?: string
  enum?: readonly string[]
  minimum?: number
  maximum?: number
  /** Of an array. */
  items?: ValueSchema
  minItems?: number
  maxItems?: number
  /** Of an object: no others are allowed. Without it, any object. */
  properties?: Record<string, ValueSchema>
}
/** A parameter's. */
export interface ParamSchema extends ValueSchema {
  description: string
}
/** The JSON Schema of a method's parameters. */
export interface ParamsSchema {
  type: 'object'
  properties: Record<string, ParamSchema>
  required: string[]
  additionalProperties: false
}
export type Params = Record<string, unknown>

/** One entry of the table. The MCP server offers each as a tool (mcp/tools.ts). */
export interface Method {
  name: string
  description: string
  params: ParamsSchema
  /** What it returns is the result, as JSON; undefined is null. */
  run(server: Server, params: Params): unknown
}

interface MethodSpec<Run> {
  name: string
  description: string
  params?: Record<string, ParamSchema>
  required?: string[]
  run: Run
}

/** A method that doesn't need an open document. */
export function method(spec: MethodSpec<(server: Server, params: Params) => unknown>): Method {
  const {name, description, params = {}, required = [], run} = spec
  return {name, description, params: {type: 'object', properties: params, required, additionalProperties: false}, run}
}

/** A method about the open document, which every request names. `changes`: it may change the document. */
export function documentMethod(
  style: Style,
  spec: MethodSpec<(document: OpenDocument, params: Params, server: Server) => unknown> & {changes?: boolean}
): Method {
  const {name, description, params, required = [], run, changes} = spec
  return method({
    name,
    description,
    params: {document: {type: 'string', description: `The open document's id, from ${style.name('document.new')} or ${style.name('document.open')}.`}, ...params},
    required: ['document', ...required],
    run(server, given) {
      const document = server.documentNamed(given.document as string)
      try {
        return run(document, given, server)
      } finally {
        /* A refused command may have changed something too, such as a version. */
        if (changes) document.touched()
      }
    },
  })
}

const typeName = (x: unknown) => (x === null ? 'null' : Array.isArray(x) ? 'array' : typeof x)

const fits = (value: unknown, type: NonNullable<ValueSchema['type']>) =>
  type === 'integer' ? Number.isInteger(value) : typeName(value) === type

/** Throws a ParamsError unless @p value fits @p schema. @p at names it: `cut.at`. */
function checkValue(name: string, at: string, schema: ValueSchema, value: unknown) {
  const refuse = (what: string) => {
    throw new ParamsError(`${name}: '${at}' must ${what}`)
  }
  const {type, items, properties, minimum = -Infinity, maximum = Infinity, minItems = 0, maxItems = Infinity} = schema
  if (type && !fits(value, type)) {
    if (type === 'integer' && typeof value === 'number') refuse('be a whole number')
    refuse(`be of type ${type}, not ${typeName(value)}`)
  }
  if (schema.enum && !schema.enum.includes(value as string)) refuse(`be one of ${schema.enum.join(', ')}, not ${JSON.stringify(value)}`)
  if (typeof value === 'number') {
    if (value < minimum) refuse(`be at least ${minimum}`)
    if (value > maximum) refuse(`be at most ${maximum}`)
  }
  if (Array.isArray(value)) {
    if (value.length < minItems) refuse(`have at least ${minItems} item${minItems === 1 ? '' : 's'}`)
    if (value.length > maxItems) refuse(`have at most ${maxItems} items`)
    if (items) value.forEach((item, i) => checkValue(name, `${at}[${i}]`, items, item))
  }
  if (type === 'object' && properties) {
    for (const [key, field] of Object.entries(value as object)) {
      if (!Object.hasOwn(properties, key)) refuse(`have only ${Object.keys(properties).join(', ')}, not '${key}'`)
      checkValue(name, `${at}.${key}`, properties[key], field)
    }
  }
}

/** Throws a ParamsError unless @p params fit @p schema. */
export function checkParams(name: string, schema: ParamsSchema, params: Params) {
  const known = Object.keys(schema.properties)
  for (const [key, value] of Object.entries(params)) {
    if (!known.includes(key)) {
      const takes = known.length > 0 ? `it takes ${known.join(', ')}` : 'it takes none'
      throw new ParamsError(`${name} has no parameter '${key}': ${takes}`)
    }
    checkValue(name, key, schema.properties[key], value)
  }
  for (const key of schema.required) {
    if (!Object.hasOwn(params, key)) throw new ParamsError(`${name} needs the parameter '${key}'`)
  }
}
