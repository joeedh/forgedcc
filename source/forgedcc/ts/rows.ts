/**
 * From a clicked part of a generated object to the rows of the tables that made it (UberTopo's
 * docs/plans/2026-12-29-clicked-rows.md, section 4). The guide is docs/scripting/procedural-graphs.md, "From a clicked
 * part to its row".
 */
import * as cdcc from 'coredcc-script'
import type {CatalogMember, Context, PropMeta} from 'coredcc-script'

import {updateGenerated} from './generated.ts'
import {nodeTypesStamp} from './node_types.ts'

const FACE = 'ubertopo.GeneratedFace'
/** The node that writes a column: the values linked to its input `values` go to the column that its parameter `name` names. */
const WRITER = 'proc.attr.set'
const GROUP = 'graph.group'
/** The nodes in a group where values come in and go out. Their sockets have the names that the group's own node has for them. */
const GROUP_INPUT = 'graph.input'
const GROUP_OUTPUT = 'graph.output'

/** A row of a list in a procedural graph, found by the key of a part. */
export interface PartRow {
  /** The row's path, such as `graphs["compound"].nodes[#5].params.numbers[2]`. `cdcc.get` gives the row as an object, and
   * `cdcc.set(ctx, \`${row.path}.number\`, 15)` writes one of its values. It goes by the row's place in the list, so ask again
   * after rows were added, removed or moved. */
  path: string
  /** The member of the row that has the key, such as `key` or `text`. */
  field: string
  /** The type of the node that has the list, such as `proc.column.by_text`. */
  type: string
  /** The name that the graph's author gave the node. Often empty. */
  label: string
  /** The columns to which the node's values are written, such as `['tilt']`. They tell a part's lists apart. Empty for a list
   * whose values are used in another way, and for a list of places, which is a table itself. */
  columns: string[]
  /** Which members of the face have the row's key: the part's own row, or the row on which its copy stands. Both only if the
   * two have the same text. */
  matches: ('rowKey' | 'copyRowKey')[]
}

/** The lists among the parameters of each node type, and the member of their rows that can have a key. */
type Lists = Map<string, {list: string; field: string}[]>
const listsOfTypes = new WeakMap<Context, {stamp: string; lists: Lists}>()

/** The catalog is read once for each document, and again after a C++ plugin changed the node types. */
function listsOf(ctx: Context): Lists {
  const stamp = nodeTypesStamp(ctx)
  const known = listsOfTypes.get(ctx)
  if (known?.stamp === stamp) return known.lists
  const lists: Lists = new Map()
  const prefix = 'coredcc.GraphParams:'
  for (const {name, members} of cdcc.apiCatalog(ctx).structs) {
    if (!name.startsWith(prefix)) continue
    const found = members.flatMap((m: CatalogMember & {item?: PropMeta}) => {
      if (m.kind !== 'List') return []
      /* The first text. An enum's default is a text too, but an enum has items. */
      const key = m.item?.fields?.find((f) => typeof f.default === 'string' && !f.items)
      return key?.name ? [{list: m.name, field: key.name}] : []
    })
    if (found.length > 0) lists.set(name.slice(prefix.length), found)
  }
  listsOfTypes.set(ctx, {stamp, lists})
  return lists
}

interface Node {
  graph: Graph
  /** As a text, because an id can be too large for a number. */
  id: string
  type: string
  path: string
  /** What a group's node runs. */
  runs?: Graph
}
interface Graph {
  path: string
  nodes: Map<string, Node>
  /** The nodes that run it as a group. */
  users: Node[]
  /** The paths of the links by the id of the node that they come from. Read when they are needed. */
  links?: Map<string, string[]>
}

/** The graph `start` and the groups that it uses, each once: the graph first. */
function readGraphs(ctx: Context, start: cdcc.Ref): Graph[] {
  const paths = new Map<string, string>()
  const names = Array.from({length: Number(cdcc.get(ctx, 'graphs.length'))}, (_, i) => String(cdcc.get(ctx, `graphs[${i}].name`)))
  names.forEach((name, i) => {
    /* Several graphs can have one name. */
    const isOnly = names.indexOf(name) === i && names.lastIndexOf(name) === i
    paths.set((cdcc.get(ctx, `graphs[${i}]`) as cdcc.Ref).text, `graphs[${isOnly ? JSON.stringify(name) : i}]`)
  })

  const read = new Map<string, Graph>()
  const visit = (ref: string): Graph => {
    const known = read.get(ref)
    if (known) return known
    const path = paths.get(ref) as string
    const graph: Graph = {path, nodes: new Map(), users: []}
    read.set(ref, graph)
    const nodes = Number(cdcc.get(ctx, `${path}.nodes.length`))
    for (let i = 0; i < nodes; i++) {
      const id = String(cdcc.get(ctx, `${path}.nodes[${i}].id`))
      const node: Node = {graph, id, type: String(cdcc.get(ctx, `${path}.nodes[${i}].type`)), path: `${path}.nodes[#${id}]`}
      graph.nodes.set(id, node)
      const group = node.type === GROUP && cdcc.get(ctx, `${node.path}.group`)
      if (!(group instanceof cdcc.Ref)) continue
      node.runs = visit(group.text)
      node.runs.users.push(node)
    }
    return graph
  }
  visit(start.text)
  return [...read.values()]
}

/** The paths of the links from a node. */
function linksFrom(ctx: Context, {graph, id}: Node): string[] {
  if (!graph.links) {
    graph.links = new Map()
    const count = Number(cdcc.get(ctx, `${graph.path}.links.length`))
    for (let i = 0; i < count; i++) {
      const path = `${graph.path}.links[${i}]`
      const from = String(cdcc.get(ctx, `${path}.from`))
      graph.links.set(from, [...(graph.links.get(from) ?? []), path])
    }
  }
  return graph.links.get(id) ?? []
}

/** The columns to which the values of a node are written: the links from its outputs to a WRITER, also into groups and out of them. */
function columnsOf(ctx: Context, start: Node): string[] {
  const columns = new Set<string>()
  const seen = new Set<string>()
  /* `inside` has the group nodes through which the values came in, the innermost last. They leave a group by the same node.
   * If they were made in the group, they come out of all nodes that run it. */
  const follow = (node: Node, socket: string | undefined, inside: Node[]) => {
    const place = [node.path, socket, ...inside.map((n) => n.path)].join(' ')
    if (seen.has(place)) return
    seen.add(place)
    for (const link of linksFrom(ctx, node)) {
      if (socket !== undefined && cdcc.get(ctx, `${link}.fromSocket`) !== socket) continue
      const to = node.graph.nodes.get(String(cdcc.get(ctx, `${link}.to`)))
      if (!to) continue
      const toSocket = String(cdcc.get(ctx, `${link}.toSocket`))
      if (to.type === WRITER && toSocket === 'values') columns.add(String(cdcc.get(ctx, `${to.path}.params.name`)))
      if (to.type === GROUP_OUTPUT) {
        const users = inside.length > 0 ? inside.slice(-1) : node.graph.users
        for (const user of users) follow(user, toSocket, inside.slice(0, -1))
      }
      for (const inner of to.runs?.nodes.values() ?? []) if (inner.type === GROUP_INPUT) follow(inner, toSocket, [...inside, to])
    }
  }
  follow(start, undefined, [])
  return [...columns]
}

/**
 * The rows of tables that belong to a clicked part of a generated object. @p path is the path of one of its faces, such as
 * `pickKey` gives: `rowsOf(ctx, hit.path)`. A camera on a mast has a row for its place, one for its pan and one for its tilt, and
 * `columns` tells which is which: `rowsOf(ctx, hit.path).find((row) => row.columns.includes('tilt'))`.
 *
 * It takes the face's `rowKey` and `copyRowKey`, and gives every row with one of these texts as its key, in the block's graph
 * and in the groups that it uses.
 *
 * - **An empty result is normal.** No single row makes a tree, a fence post or the ground. A graph can also change a key on its
 *   way, or have it in a node's input instead of a list, such as in `proc.place_point.add`.
 * - **It compares texts only.** A general key, such as `top`, can be in lists that have nothing to do with the part.
 * - The key of a row is taken to be the first text among its members. It is so in every list of UberTopo's node types whose
 *   rows have a key.
 * - A group that is used several times has its lists once, so each row is there once. A change of it changes all uses.
 * - `columns` has the columns that the node's values go to directly, also through the inputs and outputs of groups. If another
 *   node changes the values first, such as `proc.column.math`, the column isn't found.
 * - If two graphs have the same name, the paths go by index, such as `graphs[3]`.
 *
 * Each call reads the whole graph and its groups, which takes about 60 ms for a graph of 340 nodes. So don't call it for every pixel.
 *
 * It runs the graphs first where they have changed, as `pickKey` does. Throws NotFound if the block doesn't show the face any
 * more, and a TypeError if the path is no face of a generated block, such as that of a complex.
 */
export function rowsOf(ctx: Context, path: string): PartRow[] {
  updateGenerated(ctx)
  const face = cdcc.get(ctx, path)
  if (!(face instanceof cdcc.Ref) || !face.text.endsWith(` : ${FACE}`)) {
    throw new TypeError(`rowsOf: ${path} is not a face of a generated block`)
  }
  const both = (['rowKey', 'copyRowKey'] as const).map((member) => ({member, key: cdcc.get(ctx, `${path}.${member}`)}))
  const keys = both.filter(({key}) => key !== '')
  const start = keys.length > 0 && cdcc.get(ctx, `${path.slice(0, path.lastIndexOf('.faces['))}.graph`)
  if (!(start instanceof cdcc.Ref)) return []

  const lists = listsOf(ctx)
  const found: PartRow[] = []
  for (const graph of readGraphs(ctx, start)) {
    for (const node of graph.nodes.values()) {
      for (const {list, field} of lists.get(node.type) ?? []) {
        const rows = cdcc.get(ctx, `${node.path}.params.${list}`) as unknown as Record<string, unknown>[]
        rows.forEach((row, i) => {
          const matches = keys.filter(({key}) => key === row[field]).map(({member}) => member)
          if (matches.length === 0) return
          const label = String(cdcc.get(ctx, `${node.path}.label`))
          found.push({path: `${node.path}.params.${list}[${i}]`, field, type: node.type, label, columns: columnsOf(ctx, node), matches})
        })
      }
    }
  }
  return found
}
