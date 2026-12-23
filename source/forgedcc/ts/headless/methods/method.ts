/** What a method is, and how its parameters are checked. */
import type {OpenDocument} from '../document.ts'
import {ParamsError} from '../errors.ts'
import type {Server} from '../server.ts'

/** A parameter's JSON Schema: only what `checkParams` knows. Without a type, any value. */
export interface ParamSchema {
  type?: 'string' | 'boolean' | 'object'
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

/** One entry of the table. An MCP server can later offer each as a tool. */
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
  spec: MethodSpec<(document: OpenDocument, params: Params) => unknown> & {changes?: boolean}
): Method {
  const {name, description, params, required = [], run, changes} = spec
  return method({
    name,
    description,
    params: {document: {type: 'string', description: "The open document's id, from document.new or document.open."}, ...params},
    required: ['document', ...required],
    run(server, given) {
      const document = server.documentNamed(given.document as string)
      try {
        return run(document, given)
      } finally {
        /* A refused command may have changed something too, such as a version. */
        if (changes) document.touched()
      }
    },
  })
}

const typeName = (x: unknown) => (x === null ? 'null' : Array.isArray(x) ? 'array' : typeof x)

/** Throws a ParamsError unless @p params fit @p schema. */
export function checkParams(name: string, schema: ParamsSchema, params: Params) {
  const known = Object.keys(schema.properties)
  for (const [key, value] of Object.entries(params)) {
    if (!known.includes(key)) {
      const takes = known.length > 0 ? `it takes ${known.join(', ')}` : 'it takes none'
      throw new ParamsError(`${name} has no parameter '${key}': ${takes}`)
    }
    const type = schema.properties[key].type
    if (type && typeName(value) !== type) throw new ParamsError(`${name}: '${key}' must be of type ${type}, not ${typeName(value)}`)
  }
  for (const key of schema.required) {
    if (!Object.hasOwn(params, key)) throw new ParamsError(`${name} needs the parameter '${key}'`)
  }
}
