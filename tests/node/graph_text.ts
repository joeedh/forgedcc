/**
 * Reads the graph texts of UberTopo's proc/ (tests/data/proc/*.graph.txt and *.values.txt) and makes the same graphs in a
 * document, one for each definition. Only what the wanted outputs need is made, so a text may name ops that aren't built
 * yet, as long as no wanted output uses them. The texts come from UberTopo's own writer, so mistakes in them aren't explained.
 */
import * as cdcc from 'coredcc-script'
import type {Context, Ref, Writable} from 'coredcc-script'

import {GraphMaker, Output, type Input} from './graph_maker.ts'

/** Where an input gets its value: `none`, `value` (the values text has it), `in 3`, or `101 shape`. */
type Source = {kind: 'none' | 'value'} | {kind: 'in'; id: string} | {kind: 'node'; id: string; output: string}
interface Node {
  id: string
  /** The op's name, or the label of the definition that a group runs. */
  op: string
  isGroup: boolean
  params: Map<string, Writable>
  inputs: Map<string, Source>
}
interface Socket {
  type: string
  name: string
}
interface Definition {
  label: string
  isRoot: boolean
  ins: Map<string, Socket>
  outs: Map<string, Socket>
  nodes: Map<string, Node>
  results: Map<string, Source>
}

/** The words of a line. A text in quotes is one word and keeps its first quote, which tells it from a name or a number. */
function words(line: string): string[] {
  return Array.from(line.matchAll(/"((?:[^"\\]|\\.)*)"|\S+/g), ([all, quoted]) =>
    quoted === undefined ? all : '"' + (JSON.parse(all) as string)
  )
}
const unquoted = (word: string) => (word.startsWith('"') ? word.slice(1) : word)
/** A number, a flag, a text or the name of an enum's item. Several words are a vector. */
function valueOf(list: string[]): Writable {
  if (list.length > 1) return list.map(Number)
  const [word] = list
  if (word === 'true' || word === 'false') return word === 'true'
  return word.startsWith('"') || Number.isNaN(Number(word)) ? unquoted(word) : Number(word)
}
function sourceOf(list: string[]): Source {
  if (list[0] === 'none' || list[0] === 'value') return {kind: list[0]}
  return list[0] === 'in' ? {kind: 'in', id: list[1]} : {kind: 'node', id: list[0], output: list[1]}
}

function readGraph(text: string): Map<string, Definition> {
  const all = new Map<string, Definition>()
  let def: Definition | undefined
  let node: Node | undefined
  for (const line of text.split(/\r?\n/)) {
    const w = words(line)
    if (w[0] === 'def') {
      def = {label: w[1], isRoot: w[2] === 'root', ins: new Map(), outs: new Map(), nodes: new Map(), results: new Map()}
      all.set(w[1], def)
    } else if (!def || w.length < 2) {
      continue
    } else if (line.startsWith('    ')) {
      if (w[0] === 'param') node?.params.set(w[1], valueOf(w.slice(2)))
      else node?.inputs.set(w[0], sourceOf(w.slice(2)))
    } else if (w[0] === 'in' || w[0] === 'out') {
      def[w[0] === 'in' ? 'ins' : 'outs'].set(w[1], {type: w[2], name: unquoted(w[3])})
    } else if (w[0] === 'node') {
      node = {id: w[1], op: w[w.length - 1], isGroup: w[2] === 'group', params: new Map(), inputs: new Map()}
      def.nodes.set(w[1], node)
    } else if (w[0] === 'result') {
      def.results.set(w[1], sourceOf(w.slice(3)))
    }
  }
  return all
}

/** The members of a list's rows that are three numbers, by the type of the row. */
const VECTORS: Record<string, string[]> = {connector: ['at', 'x', 'z']}

/** The heights of a grid in a values text, by its place, such as `d3/11.heights`: its rows from the south, one after the other. */
export function readGrid(text: string, place: string) {
  const lines = text.split(/\r?\n/)
  const first = lines.findIndex((line) => line.startsWith(`grid ${place} `))
  if (first < 0) throw new Error(`no grid at ${place}`)
  const [rows, columns] = lines[first].split(' ').slice(-2).map(Number)
  const heights = lines.slice(first + 1, first + 1 + rows).flatMap((line) => words(line).slice(1).map(Number))
  if (heights.length !== rows * columns) throw new Error(`${heights.length} heights, and not ${rows} x ${columns}`)
  return {rows, columns, heights: Float64Array.from(heights)}
}

/** By place, such as `d4/101.size`. A list is an array with an object for each row. A grid isn't in it: see readGrid. */
function readValues(text: string) {
  const values = new Map<string, Writable>()
  let rows: Record<string, Writable>[] = []
  let fields: string[] = []
  let vectors: string[] = []
  let inGrid = false
  for (const line of text.split(/\r?\n/)) {
    const w = words(line)
    if (w[0] !== 'row') inGrid = w[0] === 'grid'
    if (inGrid) continue
    if (w[0] === 'value') values.set(w[1], valueOf(w.slice(2)))
    else if (w[0] === 'list') {
      rows = []
      fields = w.slice(4)
      vectors = VECTORS[w[2]] ?? []
      if (w[3] !== '0') values.set(w[1], rows as unknown as Writable)
    } else if (w[0] === 'row') {
      let next = 1
      const take = (count: number) => valueOf(w.slice(next, (next += count)))
      rows.push(Object.fromEntries(fields.map((f) => [f, take(vectors.includes(f) ? 3 : 1)])))
      if (next !== w.length) throw new Error(`a row of another length than its list: ${line}`)
    }
  }
  return values
}

/** What is used of each definition: nodes, and sockets as `in 3`. Goes on until nothing is added. */
function findUsed(all: Map<string, Definition>, root: Definition, outputs: string[]) {
  const used = new Map(Array.from(all.keys(), (label) => [label, new Set<string>()]))
  let added = true
  const mark = (label: string, what: string) => {
    const set = used.get(label) as Set<string>
    if (set.has(what)) return
    set.add(what)
    added = true
  }
  const follow = (def: Definition, from: Source | undefined) => {
    if (from?.kind === 'in') mark(def.label, `in ${from.id}`)
    if (from?.kind !== 'node') return
    mark(def.label, from.id)
    const node = def.nodes.get(from.id) as Node
    if (node.isGroup) mark(node.op, `out ${from.output}`)
  }
  for (const [id, socket] of root.outs) if (outputs.includes(socket.name)) mark(root.label, `out ${id}`)
  while (added) {
    added = false
    for (const def of all.values()) {
      const set = used.get(def.label) as Set<string>
      for (const [id, from] of def.results) if (set.has(`out ${id}`)) follow(def, from)
      for (const node of def.nodes.values()) {
        if (!set.has(node.id)) continue
        for (const [name, from] of node.inputs) {
          if (!node.isGroup || used.get(node.op)?.has(`in ${name}`)) follow(def, from)
        }
      }
    }
  }
  return used
}

export interface TextGraphOptions {
  graph: string
  values: string
  /** The names of the root's outputs that are made. */
  outputs: string[]
  /** The path of an empty graph for the root. */
  into: string
  /** The blocks with heights, by the place of the parameter, such as `d9/16.heights`. */
  grids?: Record<string, Ref>
  /** Names of the definitions' graphs. Another one is called after the root's path and its label. */
  names?: Record<string, string>
}

export interface TextGraph {
  /** The path of a value by its place in the values text, such as `d9/102.6`. */
  at(place: string): string
  /** The root, to add nodes to it, and what one of its made outputs gives. */
  root: GraphMaker
  output(name: string): Output
}

/** Makes the graphs. */
export function makeGraphFromText(ctx: Context, options: TextGraphOptions): TextGraph {
  const all = readGraph(options.graph)
  const values = readValues(options.values)
  const root = [...all.values()].find((d) => d.isRoot) as Definition
  const used = findUsed(all, root, options.outputs)
  const makers = new Map<string, GraphMaker>()
  const paths = new Map<string, string>()
  const results = new Map<string, Output>()

  /* A group's definition always comes before those that use it. */
  for (const def of all.values()) {
    const has = (what: string) => used.get(def.label)?.has(what)
    if (used.get(def.label)?.size === 0) continue
    const g = def.isRoot
      ? new GraphMaker(ctx, options.into)
      : GraphMaker.make(ctx, options.names?.[def.label] ?? `${options.into.split('"')[1]} ${def.label}`)
    makers.set(def.label, g)
    /* coredcc's own socket types have the same names in both. */
    const typeOf = (s: Socket) => (/^(bool|int|float|string|vec[234])$/.test(s.type) ? s.type : `proc.${s.type}`)
    const ins = new Map<string, Output>()
    for (const [id, socket] of def.ins) if (has(`in ${id}`)) ins.set(id, g.addInput(socket.name, typeOf(socket)))

    /* A node's outputs, by the names or numbers that the text has for them. */
    const made = new Map<string, (output: string) => Output>()
    const resolve = (from: Source): Output => {
      if (from.kind === 'node') return outputsOf(from.id)(from.output)
      if (from.kind === 'in') return ins.get(from.id) as Output
      throw new Error(`${def.label}: a result without a node`)
    }
    const outputsOf = (id: string) => made.get(id) ?? add(def.nodes.get(id) as Node)
    const add = (node: Node) => {
      const place = `${def.label}/${node.id}`
      const group = node.isGroup ? (all.get(node.op) as Definition) : undefined
      const inputs: Record<string, Input> = {}
      for (const [key, from] of node.inputs) {
        if (from.kind === 'none' || (group && !used.get(node.op)?.has(`in ${key}`))) continue
        const name = group ? (group.ins.get(key) as Socket).name : key
        if (from.kind !== 'value') inputs[name] = resolve(from)
        else if (values.has(`${place}.${key}`)) inputs[name] = values.get(`${place}.${key}`) as Writable
      }
      let outputs: (output: string) => Output
      if (group) {
        const run = g.addGroup(makers.get(node.op) as GraphMaker, inputs)
        for (const [key, socket] of group.ins) if (inputs[socket.name] !== undefined) paths.set(`${place}.${key}`, run.at(socket.name))
        outputs = (output) => run.output((group.outs.get(output) as Socket).name)
      } else {
        const params = Object.fromEntries(node.params)
        for (const [key, value] of [...values, ...Object.entries(options.grids ?? {})]) {
          const [of, name] = key.split('.')
          if (of === place && !node.inputs.has(name)) params[name] = value
        }
        const {node: id} = g.add(node.op, '', inputs, params)
        for (const name of node.inputs.keys()) paths.set(`${place}.${name}`, `${g.path}.nodes[#${id}].inputs.${name}`)
        for (const name of Object.keys(params)) paths.set(`${place}.${name}`, `${g.path}.nodes[#${id}].params.${name}`)
        outputs = (output) => new Output(id, output)
      }
      made.set(node.id, outputs)
      return outputs
    }
    for (const id of def.nodes.keys()) if (has(id)) outputsOf(id)
    for (const [id, socket] of def.outs) {
      if (!has(`out ${id}`)) continue
      const result = resolve(def.results.get(id) as Source)
      g.addOutput(socket.name, typeOf(socket), result)
      if (def.isRoot) results.set(socket.name, result)
    }
    const problems = cdcc.graphDiagnostics(ctx, g.path)
    if (problems.length > 0) throw new Error(`${g.path}: ${JSON.stringify(problems)}`)
  }
  return {
    at(place) {
      const path = paths.get(place)
      if (!path) throw new Error(`no value at ${place}`)
      return path
    },
    root: makers.get(root.label) as GraphMaker,
    output(name) {
      const result = results.get(name)
      if (!result) throw new Error(`no output ${name}`)
      return result
    },
  }
}
