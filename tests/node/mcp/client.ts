/** Clients of the MCP server: the SDK's, as language model programs use it, in both of the protocol's eras. */
import assert from 'node:assert/strict'
import {existsSync, readFileSync} from 'node:fs'
import {join} from 'node:path'

import {Client as McpClient, type CallToolResult} from '@modelcontextprotocol/client'
import {StdioClientTransport} from '@modelcontextprotocol/client/stdio'

import {methodTable} from '../../../source/forgedcc/ts/headless/methods/index.ts'
import {styleOf} from '../../../source/forgedcc/ts/headless/style.ts'
import {addon, inWorker, launcher, out, type Any} from '../headless/client.ts'

const dotted = [...methodTable(styleOf('headless')).keys()].filter((name) => name.includes('.'))
/** The names of the headless mode that a text for a model must not have. */
export const dottedNames = (text: string) => dotted.filter((name) => text.includes(name))

export type Mode = 'legacy' | 'auto' | {pin: string}
export const eras = [['2025-11-25', 'legacy'], ['2026-07-28', {pin: '2026-07-28'}]] as const

export interface ToolsOptions {
  mode?: Mode
  args?: string[]
  env?: Record<string, string>
}

/** The environment of a server whose process can't open a document again after it ended. */
export const spoils = () => inWorker('spoils', '', "if (m.type === 'restore' && m.document) m.document.bytes.fill(0)")

let servers = 0
/** Those that have not ended. */
export const running = new Set<Tools>()

/** A connected client and its server. */
export class Tools {
  readonly log = join(out, `mcp-${process.pid}-${++servers}.log`)
  readonly client: McpClient
  private readonly transport: StdioClientTransport
  document = ''
  stderr = ''

  constructor({mode = 'legacy', args = [], env = {}}: ToolsOptions = {}) {
    this.transport = new StdioClientTransport({
      command: process.execPath,
      args: [launcher, '--mcp', '--addon', addon, '--bundles', join(out, 'bundles'), '--log', this.log, ...args],
      env: {...(process.env as Record<string, string>), ...env},
      cwd: out,
      stderr: 'pipe',
    })
    this.transport.stderr!.on('data', (s: Buffer) => (this.stderr += s))
    this.client = new McpClient({name: 'test', version: '1'}, {versionNegotiation: {mode}})
  }

  static async start(options?: ToolsOptions): Promise<Tools> {
    const tools = new Tools(options)
    running.add(tools)
    await tools.client.connect(tools.transport)
    return tools
  }

  /** The server's process. */
  get pid(): number {
    return this.transport.pid as number
  }
  /** Those of forgedcc's processes so far, from the log. There is no log before the first call. */
  workerPids(): number[] {
    const log = existsSync(this.log) ? readFileSync(this.log, 'utf8') : ''
    return [...log.matchAll(/worker (\d+) started/g)].map((m) => Number(m[1]))
  }

  /** Calls a tool with exactly the given arguments, so a caller must name the document in `args` if the tool needs it. */
  async raw(name: string, args: Any = {}, signal?: AbortSignal): Promise<CallToolResult> {
    const r = (await this.client.callTool({name, arguments: args}, {signal, timeout: 120_000})) as CallToolResult
    const [text, ...pictures] = r.content
    assert.ok(text.type === 'text' && pictures.every((p) => p.type === 'image'), 'one text, and pictures after it')
    assert.equal(r.structuredContent, undefined, 'nothing is said twice')
    assert.deepEqual(dottedNames(text.text), [])
    return r
  }
  about(name: string, args: Any = {}, signal?: AbortSignal): Promise<CallToolResult> {
    return this.raw(name, {document: this.document, ...args}, signal)
  }

  /** What a call gives, whose text must be whole. */
  async call(name: string, args: Any = {}): Promise<Any> {
    const r = await this.about(name, args)
    assert.ok(!r.isError, textOf(r))
    return JSON.parse(textOf(r))
  }
  /** The text of a call that must fail. */
  async fails(name: string, args: Any, message: RegExp): Promise<string> {
    const r = await this.about(name, args)
    assert.equal(r.isError, true, textOf(r))
    assert.match(textOf(r), message)
    return textOf(r)
  }

  async open(params: Any = {}) {
    const r = await this.raw('document_new', params)
    assert.ok(!r.isError, textOf(r))
    this.document = JSON.parse(textOf(r)).document
  }
  async script(code: string): Promise<Any> {
    return (await this.call('script_run', {code})).result
  }
  get(path: string): Promise<Any> {
    return this.call('path_get', {path})
  }

  async close() {
    await this.client.close()
    running.delete(this)
  }
}

export const textOf = (r: CallToolResult): string => {
  const [first] = r.content
  assert.ok(first.type === 'text')
  return first.text
}
export const picturesOf = (r: CallToolResult): Buffer[] =>
  r.content.flatMap((c) => (c.type === 'image' ? [Buffer.from(c.data, 'base64')] : []))
