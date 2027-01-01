/**
 * The MCP server over HTTP, on 127.0.0.1, for a parent process that shows the document: the viewer
 * (docs/viewer.md). Clients share one session. The parent's stdin and stdout carry JSON-RPC lines of their own, with
 * the headless mode's method names, and these notifications:
 * - `listening` with the server's `url`, or `failed` with a `message`;
 * - `changed` after each call that may have changed the document, and `shot` with the `aspect` of a picture through the scene's camera;
 * - `crashed` when forgedcc's process ended and was started again, with the `nodes` for graphs that come from C++ plugins. One of
 *   them may end the process again in every request that shows the document, so a parent that asks by itself should then wait;
 * - `plugins` when a plugin was loaded, replaced or removed, after which it can ask again.
 *
 * Both of the last come before the answer to the request, and before `changed`.
 */
import {createHash, timingSafeEqual} from 'node:crypto'
import {createServer, type IncomingMessage, type ServerResponse} from 'node:http'
import {createInterface} from 'node:readline'
import {Readable} from 'node:stream'
import {pipeline} from 'node:stream/promises'

import {
  createMcpHandler,
  localhostAllowedHostnames,
  localhostAllowedOrigins,
  validateHostHeader,
  validateOriginHeader,
  type McpHttpHandler,
  type Server,
} from '@modelcontextprotocol/server'

import {ErrorCode, errorLine, resultLine, type Id} from '../rpc.ts'
import {styleOf, type MethodName} from '../style.ts'
import type {Watcher} from '../supervisor.ts'
import type {Session} from './session.ts'

/** The largest request body, in bytes, as over stdio. */
const bodyLimit = 32 * 1024 * 1024
/** What the parent may ask: it shows the document, and only opens one. */
const parentMethods: readonly string[] = ['info', 'document.open', 'document.summary', 'render']

export const tellParent = (method: string, params?: object) =>
  void process.stdout.write(`${JSON.stringify({jsonrpc: '2.0', method, params})}\n`)

export const parentWatcher: Watcher = {
  crashed: (nodes) => tellParent('crashed', {nodes}),
  plugins: () => tellParent('plugins'),
}

const digest = (text: string) => createHash('sha256').update(text).digest()

/** Why a request is refused before its body is read; undefined if it isn't. */
function refusal(req: IncomingMessage, token: string): [number, string] | undefined {
  /* A web page that had a name of its own resolve to 127.0.0.1 sends that name, and its own origin. */
  if (!validateHostHeader(req.headers.host, localhostAllowedHostnames()).ok) return [403, 'the Host is not localhost']
  if (!validateOriginHeader(req.headers.origin, localhostAllowedOrigins()).ok) return [403, 'the Origin is not localhost']
  if (!timingSafeEqual(digest(req.headers.authorization ?? ''), digest(`Bearer ${token}`))) {
    return [401, 'the Authorization header does not have the token']
  }
  if (req.url !== '/mcp') return [404, 'the server is at /mcp']
  return undefined
}

async function answer(handler: McpHttpHandler, req: IncomingMessage, res: ServerResponse) {
  const gone = new AbortController()
  res.on('close', () => {
    if (!res.writableFinished) gone.abort()
  })
  const body = req.method === 'GET' || req.method === 'HEAD' ? undefined : (Readable.toWeb(req) as ReadableStream)
  const request = new Request(`http://127.0.0.1${req.url}`, {
    method: req.method,
    headers: req.headers as Record<string, string>,
    signal: gone.signal,
    ...(body && {body, duplex: 'half'}),
  })
  const response = await handler.fetch(request)
  const headers: Record<string, string> = {}
  response.headers.forEach((value, name) => (headers[name] = value))
  res.writeHead(response.status, headers)
  if (!response.body) return void res.end()
  await pipeline(Readable.fromWeb(response.body as Parameters<typeof Readable.fromWeb>[0]), res)
}

async function parentRequest(session: Session, line: string) {
  const {id, method, params = {}} = JSON.parse(line) as {id: Id; method: string; params?: Record<string, unknown>}
  if (!parentMethods.includes(method)) {
    return process.stdout.write(errorLine(id, {code: ErrorCode.refused, message: `the parent has no method '${method}'`}))
  }
  const name = styleOf('mcp').name(method as MethodName)
  const answer = await session.call(name, JSON.stringify(params), new AbortController().signal, true)
  if (!answer) return
  if (answer.ok && method === 'document.open') {
    session.replaced(
      `The person at the viewer opened ${JSON.stringify(params.path)}, in place of the document that was open. Use info for its id.`
    )
  }
  process.stdout.write(answer.ok ? resultLine(id, answer.body) : errorLine(id, answer.body))
}

/** Serves until the parent closes stdin. Resolves with the exit code. */
export async function serveHttp(
  session: Session,
  makeServer: () => Server,
  {port, token}: {port: number; token: string},
  say: (text: string) => void,
  sayLast: (text: string) => Promise<unknown>
): Promise<number> {
  /* Streamed, so that a call which waits long for its turn isn't taken for a dead connection. */
  const handler = createMcpHandler(makeServer, {responseMode: 'sse', maxRequestBodySize: bodyLimit, onerror: (e) => say(e.message)})
  const server = createServer((req, res) => {
    const refused = refusal(req, token)
    if (refused) return void res.writeHead(refused[0], {'content-type': 'text/plain'}).end(refused[1])
    answer(handler, req, res).catch((e: Error) => {
      say(e.message)
      res.destroy()
    })
  })
  server.requestTimeout = 0

  const failed = await new Promise<Error | undefined>((done) => {
    server.once('error', done)
    server.listen(port, '127.0.0.1', () => done(undefined))
  })
  if (failed) {
    tellParent('failed', {message: `the MCP server can't listen on port ${port}: ${failed.message}`})
    return 1
  }
  tellParent('listening', {url: `http://127.0.0.1:${(server.address() as {port: number}).port}/mcp`})

  const lines = createInterface({input: process.stdin})
  lines.on('line', (line) => void parentRequest(session, line).catch((e: Error) => say(e.message)))
  await new Promise((done) => lines.once('close', done))
  /* Before the connections are closed, which would look like cancelled calls. */
  session.stop()
  await handler.close()
  server.close()
  server.closeAllConnections()
  const unsaved = await session.end()
  if (unsaved) await sayLast(unsaved)
  return 0
}
