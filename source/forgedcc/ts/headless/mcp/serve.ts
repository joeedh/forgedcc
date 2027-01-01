/**
 * The MCP server (docs/mcp.md): it offers the headless mode's methods to a language model as tools, over stdin and stdout.
 * It takes the place of front.ts. The SDK speaks the protocol, in its revision of 2026-07-28 and the older ones.
 * tools/headless.mjs --mcp starts it.
 */
import {statSync} from 'node:fs'
import {resolve} from 'node:path'

import {ProtocolError, ProtocolErrorCode, Server, type CallToolResult} from '@modelcontextprotocol/server'
import {serveStdio, StdioServerTransport} from '@modelcontextprotocol/server/stdio'

import type {FrontOptions} from '../front.ts'
import type {Params} from '../methods/method.ts'
import type {RpcError} from '../rpc.ts'
import {parentWatcher, serveHttp, tellParent} from './http.ts'
import {instructions} from './instructions.ts'
import {answerOf, asTool, referenceTools, type Reference} from './reference.ts'
import {errorContent, resultContent, textContent} from './results.ts'
import {Session} from './session.ts'
import {howToShorten, tools} from './tools.ts'

/** The largest message taken, in bytes. A longer one ends the connection. */
const messageLimit = 32 * 1024 * 1024

/** What tools/headless.mjs gives this front end. */
export interface McpOptions extends FrontOptions {
  /** The file with the index of the scripts' libraries, for `script_api`. */
  scriptApi: string
  /** Serve HTTP on this port in place of stdio, with this token (http.ts). */
  http?: {port: number; token: string}
}

/** Tells when the connection is over, whichever side ended it. */
class Transport extends StdioServerTransport {
  readonly closed: Promise<void>
  private readonly done: () => void

  /** @p onEnd is called before the SDK aborts the calls that still run, which it does as if the client had cancelled them. */
  constructor(private readonly onEnd: () => void) {
    super(process.stdin, process.stdout, {maxBufferSize: messageLimit})
    let done = () => {}
    this.closed = new Promise((r) => (done = r))
    this.done = done
  }

  override async close() {
    this.onEnd()
    await super.close()
    this.done()
  }
}

/** Where relative paths start: the project's folder, which Claude Code names, or else the working folder. */
function startFolder(say: (text: string) => void): string {
  const project = process.env.CLAUDE_PROJECT_DIR
  if (!project) return process.cwd()
  if (statSync(project, {throwIfNoEntry: false})?.isDirectory()) return resolve(project)
  say(`CLAUDE_PROJECT_DIR is not a folder: ${project}. Relative paths start at ${process.cwd()}`)
  return process.cwd()
}

/**
 * The arguments as JSON text for forgedcc's process. The SDK has parsed them, and a number that didn't survive that
 * can't be told from one that was meant.
 */
function paramsText(tool: string, args: unknown): string {
  return JSON.stringify(args, (_key, value: unknown) => {
    if (typeof value !== 'number') return value
    if (!Number.isFinite(value)) throw new RangeError(`${tool}: a number is too large`)
    /* From 1e21 on, a number is written with an exponent, and is a float in any case. */
    if (Number.isInteger(value) && Math.abs(value) > 2 ** 53 && Math.abs(value) < 1e21) {
      throw new RangeError(`${tool}: ${value} is a whole number past 2^53, which may not have arrived exactly. Set it with script_run`)
    }
    return value
  })
}

/** Calls a tool that needs neither forgedcc's process nor its turn. */
function explain(reference: Reference, args: Params): CallToolResult {
  try {
    return textContent(answerOf(reference, args))
  } catch (e) {
    return errorContent({message: (e as Error).message})
  }
}

async function call(session: Session, tool: string, args: unknown, signal: AbortSignal): Promise<CallToolResult> {
  let params: string
  try {
    params = paramsText(tool, args)
  } catch (e) {
    return errorContent({message: (e as Error).message})
  }
  try {
    const answer = await session.call(tool, params, signal)
    /* Nobody gets the answer of a cancelled call. */
    if (!answer) return errorContent({message: 'cancelled before it ran'})
    if (answer.ok) return resultContent(answer.body, howToShorten(tool), tool.startsWith('render'))
    return errorContent(JSON.parse(answer.body) as RpcError)
  } catch (e) {
    return errorContent({message: `the server failed: ${(e as Error).message}`, data: {status: 'Internal'}})
  }
}

/** Serves one client until it closes stdin. Resolves with the exit code. */
export async function serve({scriptApi, http, ...options}: McpOptions): Promise<number> {
  process.stderr.on('error', () => {})
  const say = (text: string) => void process.stderr.write(`forgedcc mcp: ${text}\n`)
  /* Written before this process ends, but a client that doesn't read stderr must not keep it from ending. */
  const sayLast = (text: string) =>
    Promise.race([
      new Promise<void>((done) => process.stderr.write(`forgedcc mcp: ${text}\n`, () => done())),
      new Promise<void>((done) => setTimeout(done, 200)),
    ])
  const session = new Session(options, startFolder(say), say, http && parentWatcher)
  const references = referenceTools(scriptApi)
  const all = [...references.map(asTool), ...tools]

  /* Called again when a client that asked for the new protocol goes on with the old one. The session stays. */
  const makeServer = () => {
    const about = {name: 'forgedcc', version: options.versions.forgedcc?.slice(0, 12) ?? 'unknown'}
    const server = new Server(about, {capabilities: {tools: {}}, instructions})
    server.setRequestHandler('tools/list', () => ({tools: all}))
    server.setRequestHandler('tools/call', (request, {mcpReq}) => {
      const {name, arguments: args = {}} = request.params
      const reference = references.find((r) => r.name === name)
      if (reference) return explain(reference, args)
      if (!tools.some((t) => t.name === name)) {
        const names = all.map((t) => t.name).join(', ')
        throw new ProtocolError(ProtocolErrorCode.InvalidParams, `there is no tool '${name}': there are ${names}`)
      }
      const answer = call(session, name, args, mcpReq.signal)
      if (!http) return answer
      /* The parent shows the document, so it is told after whatever may have changed it, */
      const changes = !tools.find((t) => t.name === name)!.annotations?.readOnlyHint
      return answer
        .then((result) => {
          /* and of the shape of a picture through the scene's camera, which the camera doesn't have itself. */
          const {views, width, height} = (args ?? {}) as {views?: string[]; width?: number; height?: number}
          if (!result.isError && views?.[0] === 'camera') tellParent('shot', {aspect: width && height ? width / height : 1})
          return result
        })
        .finally(() => changes && tellParent('changed'))
    })
    return server
  }

  if (http) return serveHttp(session, makeServer, http, say, sayLast)

  const transport = new Transport(() => session.stop())
  serveStdio(makeServer, {transport, onerror: (e) => say(e.message)})
  await transport.closed
  const unsaved = await session.end()
  if (unsaved) await sayLast(unsaved)
  /* Without the end of stdin, it was an error that closed the connection. */
  return process.stdin.readableEnded || process.stdin.destroyed ? 0 : 1
}
