/**
 * Procedural graphs by script, for the tests: a node with its inputs in one call, and an input that takes a value or
 * another node's output. It uses coredcc's calls alone (docs/plans/2026-12-25-generated-output.md says which of these
 * helpers a library for scripts should have).
 */
import * as cdcc from 'coredcc-script'
import type {Context, Writable} from 'coredcc-script'

/** An output of a node, which an input can be linked to. */
export class Output {
  constructor(
    readonly node: number,
    readonly socket: string
  ) {}
}
/** What an input gets: a link, or a value of its own. */
export type Input = Output | Writable
type Named<T> = Record<string, T>

/** A graph that is being made, or changed. */
export class GraphMaker {
  /** Calls to coredcc so far, by all graphs. */
  static calls = 0
  private readonly inputs = new Map<string, Output>()
  private readonly outputs = new Map<string, string>()
  private input = 0
  private output = 0

  /** @p path is the graph's, such as `graphs["site"]`. */
  constructor(
    readonly ctx: Context,
    readonly path: string
  ) {}

  /** A new graph that no block shows, such as a group. Its name has to be free. */
  static make(ctx: Context, name: string) {
    cdcc.newGraph(ctx, name, 'ubertopo.procedural')
    GraphMaker.calls++
    return new GraphMaker(ctx, `graphs["${name}"]`)
  }

  private node(type: string) {
    GraphMaker.calls++
    return cdcc.addGraphNode(this.ctx, this.path, type)
  }
  private set(path: string, value: Writable) {
    GraphMaker.calls++
    cdcc.set(this.ctx, `${this.path}.${path}`, value)
  }
  private link(from: Output, node: number, socket: string) {
    GraphMaker.calls++
    cdcc.addGraphLink(this.ctx, this.path, from.node, from.socket, node, socket)
  }

  /** The node `proc.<op>` with its inputs and parameters. The result is its output @p output. */
  add(op: string, output: string, inputs: Named<Input>, params: Named<Writable> = {}) {
    const node = this.node(`proc.${op}`)
    for (const [name, value] of Object.entries(params)) this.set(`nodes[#${node}].params.${name}`, value)
    for (const [name, value] of Object.entries(inputs)) {
      if (value instanceof Output) this.link(value, node, name)
      else this.set(`nodes[#${node}].inputs.${name}`, value)
    }
    return new Output(node, output)
  }

  /** A new input of the graph as a group. @p type is a socket type. */
  addInput(name: string, type: string) {
    this.input ||= this.node('graph.input')
    GraphMaker.calls++
    const id = cdcc.addGraphInterface(this.ctx, this.path, 'input', name, type)
    const output = new Output(this.input, `#${id}`)
    this.inputs.set(name, output)
    return output
  }
  /** A new output of the graph, which gives @p value. */
  addOutput(name: string, type: string, value: Output) {
    this.output ||= this.node('graph.output')
    GraphMaker.calls++
    const id = cdcc.addGraphInterface(this.ctx, this.path, 'output', name, type)
    this.outputs.set(name, `#${id}`)
    this.link(value, this.output, `#${id}`)
  }

  /** A node that runs @p group with these inputs, by their names. */
  addGroup(group: GraphMaker, inputs: Named<Input>) {
    const node = this.node('graph.group')
    this.set(`nodes[#${node}].group`, cdcc.get(this.ctx, group.path) as Writable)
    for (const [name, value] of Object.entries(inputs)) {
      if (value instanceof Output) this.link(value, node, group.keyOf(name))
      else this.set(group.valueAt(node, name), value)
    }
    return {
      node,
      output: (name: string) => new Output(node, group.outputs.get(name) as string),
      /** Another value for an input that has no link. */
      set: (name: string, value: Writable) => this.set(group.valueAt(node, name), value),
      /** Its path. */
      at: (name: string) => `${this.path}.${group.valueAt(node, name)}`,
    }
  }
  private keyOf(name: string) {
    const input = this.inputs.get(name)
    if (!input) throw new Error(`${this.path} has no input '${name}'`)
    return input.socket
  }
  private valueAt(node: number, name: string) {
    return `nodes[#${node}].sockets[${this.keyOf(name)}].value`
  }
}

/** The nodes that a graph of columns needs most, each with one output. */
export class ColumnMaker extends GraphMaker {
  get(items: Output, name: string) {
    return this.add('attr.get', 'values', {items}, {name})
  }
  put(items: Output, name: string, values: Output) {
    return this.add('attr.set', 'items', {items, values}, {name})
  }
  is(a: Output, text: Input) {
    return this.add('column.is', 'flags', {a, text})
  }
  equal(a: Output, number: Input) {
    return this.add('column.compare', 'flags', {a, number}, {op: 'equal'})
  }
  logic(kind: string, a: Output, b: Output) {
    return this.add('logic', 'flags', {a, b}, {kind})
  }
  /** The rows whose text is one of these. */
  any(a: Output, texts: string[]) {
    return texts.map((text) => this.is(a, text)).reduce((x, y) => this.logic('or', x, y))
  }
  /** The rows of @p items that have the flag. The others are its output `rest`. */
  filter(items: Output, flags: Output) {
    return this.add('filter', 'match', {items, flags})
  }
  /** A value by row. @p no and @p yes have one key each, which says what it is: `no`, `no_text`, `yes_number`. */
  choose(choice: Output, no: Named<Input>, yes: Named<Input>) {
    return this.add('select', 'values', {choice, ...no, ...yes})
  }
}
