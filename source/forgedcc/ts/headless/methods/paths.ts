/** Reading, describing and writing values by path. */
import * as cdcc from 'coredcc-script'
import {Ref, ScriptError, type CatalogStruct, type Context, type PathMeta, type PropMeta} from 'coredcc-script'

import {fromJson, toJson} from '../values.ts'
import {documentMethod, type ParamSchema} from './method.ts'

const path: ParamSchema = {type: 'string', description: 'Such as scene.objects["Table"].transform.location, or complexes[0].name.'}

/** How many items of a collection `path.describe` lists. */
const itemLimit = 100

/** What a client has no use for: how a window shows the value, and coredcc's internal form of the path. */
function plain(meta: Partial<PathMeta>): Record<string, unknown> {
  const {canonical: _c, struct: _s, members: _m, name: _n, ui: _u, icon: _i, precision: _p, item, fields, items, ...rest} = meta
  const nested = (m: PropMeta) => ({name: m.name, ...plain(m as Partial<PathMeta>)})
  return {
    ...rest,
    ...(items && {items: items.map(({key, value, description}) => ({key, value, description}))}),
    ...(item && {item: plain(item as Partial<PathMeta>)}),
    ...(fields && {fields: fields.map(nested)}),
  }
}

/** The type a ref ends with: `@block(...) : coredcc.Object`. A type with a colon in it is quoted. */
function typeOf(ref: Ref): string | undefined {
  const type = / : ("(?:[^"\\]|\\.)*"|[^\s"]+)$/.exec(ref.text)?.[1]
  return type?.startsWith('"') ? (JSON.parse(type) as string) : type
}

/** What a struct has, those of the structs it extends first. */
function membersOf(ctx: Context, type: string | undefined) {
  const {structs} = cdcc.apiCatalog(ctx)
  const chain: CatalogStruct[] = []
  for (let s = structs.find((x) => x.name === type); s && !chain.includes(s); s = structs.find((x) => x.name === chain[0].parent)) {
    chain.unshift(s)
  }
  /* A struct that has a member of its parent's again replaces it. */
  const members = new Map(chain.flatMap((s) => s.members).map((m) => [m.name, m]))
  return [...members.values()].map(({name, kind, target, targets, readOnly, description, unit}: MemberEntry) => {
    return {name, kind, target: target ?? targets?.join(' | '), readOnly: readOnly || undefined, unit, description}
  })
}
type MemberEntry = CatalogStruct['members'][number] & {unit?: string}

/** A text member of an item, or undefined if it has none. */
function textAt(ctx: Context, at: string): string | undefined {
  try {
    const v = cdcc.get(ctx, at)
    return typeof v === 'string' ? v : undefined
  } catch (e) {
    if (e instanceof ScriptError) return undefined
    throw e
  }
}

function itemsOf(ctx: Context, at: string) {
  const count = Number(cdcc.get(ctx, `${at}.length`))
  const items = Array.from({length: Math.min(count, itemLimit)}, (_, i) => {
    const item = `${at}[${i}]`
    return {path: item, name: textAt(ctx, `${item}.name`), key: textAt(ctx, `${item}.key`), value: toJson(cdcc.get(ctx, item))}
  })
  return {count, contents: items}
}

function describe(ctx: Context, at: string) {
  const meta = cdcc.meta(ctx, at)
  const out = {path: at, ...plain(meta)}
  if (meta.kind === 'Collection') return {...out, ...itemsOf(ctx, at)}
  if (meta.kind === 'Struct') return {...out, type: meta.struct, members: membersOf(ctx, meta.struct)}
  if (meta.kind !== 'Pointer') return out
  const ref = cdcc.get(ctx, at)
  if (!(ref instanceof Ref)) return {...out, value: null}
  const type = typeOf(ref)
  return {...out, value: toJson(ref), type, members: membersOf(ctx, type)}
}

export const pathMethods = [
  documentMethod({
    name: 'path.get',
    description: 'Reads the value at a path.',
    params: {path},
    required: ['path'],
    run({ctx}, params) {
      const at = params.path as string
      return toJson(cdcc.get(ctx, at, {names: true}), cdcc.meta(ctx, at))
    },
  }),
  documentMethod({
    name: 'path.describe',
    description:
      `Describes what is at a path: its kind, range, unit and default; the members of a struct, or of what a pointer points to; how many items a collection has, and the first ${itemLimit} of them.`,
    params: {path},
    required: ['path'],
    run: ({ctx}, params) => describe(ctx, params.path as string),
  }),
  documentMethod({
    name: 'path.set',
    description: 'Writes the value at a path, as one undo step.',
    params: {path, value: {description: 'As path.get returns it. A pointer may also be {"path": "..."}.'}},
    required: ['path', 'value'],
    changes: true,
    run({ctx}, params) {
      cdcc.set(ctx, params.path as string, fromJson(ctx, params.value))
    },
  }),
]
