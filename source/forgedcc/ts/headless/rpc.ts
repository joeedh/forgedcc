/**
 * JSON-RPC 2.0 as the headless mode speaks it (docs/plans/2026-12-23-headless-mode.md): one message a line, no
 * batches, parameters by name. The front process reads requests with this; the worker shares the error codes.
 */

/** Error codes. The first five are JSON-RPC's own. */
export const ErrorCode = {
  parse: -32700,
  invalidRequest: -32600,
  unknownMethod: -32601,
  invalidParams: -32602,
  /** A mistake in forgedcc, not in the request. */
  internal: -32603,
  /** forgedcc refused the request; `data.status` says how, such as NotFound. */
  refused: -32000,
  /** The session ended before the request was answered. */
  sessionEnded: -32001,
  /**
   * forgedcc's process ended and was started again: the document is back at an earlier state, and its undo history is
   * gone. `data.status` is `Ended` if that was during this request, and `NotRun` if it was before it: that is how a
   * client hears of a process that ended between two requests, so the request is not run.
   */
  restarted: -32002,
} as const

export interface RpcError {
  code: number
  message: string
  data?: {status: string; [more: string]: unknown}
}

export type Id = string | number | null

/** The largest line taken, in bytes, without its line end. */
export const lineLimit = 16 * 1024 * 1024

/** One line of input: a request to run, or one that is already answered because it was no valid request. */
export type Incoming =
  /* `parent`: from the program that runs an MCP server over HTTP, not from its client (mcp/http.ts). */
  | {kind: 'request'; id: Id | undefined; method: string; text: string; parent?: true}
  | {kind: 'answered'; answer: string}

/** The answer's line, from JSON texts, so that a large result isn't parsed and written again. */
export const resultLine = (id: Id, result: string) => `{"jsonrpc":"2.0","id":${JSON.stringify(id)},"result":${result}}\n`
export const errorLine = (id: Id, error: string | RpcError) =>
  `{"jsonrpc":"2.0","id":${JSON.stringify(id)},"error":${typeof error === 'string' ? error : JSON.stringify(error)}}\n`

const refuse = (id: Id, code: number, message: string): Incoming => ({kind: 'answered', answer: errorLine(id, {code, message})})

export const tooLong = () =>
  refuse(null, ErrorCode.invalidRequest, `a line may have at most ${lineLimit / 1024 / 1024} MB; this one was not read`)

/* A number is an id only while it comes back as it was sent. */
const isId = (x: unknown): x is Id =>
  x === null || typeof x === 'string' || (typeof x === 'number' && Number.isFinite(x) && Math.abs(x) <= Number.MAX_SAFE_INTEGER)

const utf8 = new TextDecoder('utf-8', {fatal: true})

/** Reads one line, without its line end. Undefined for an empty one. */
export function readLine(line: Uint8Array): Incoming | undefined {
  let text: string
  let message: unknown
  try {
    text = utf8.decode(line)
    if (text.trim() === '') return undefined
    message = JSON.parse(text)
  } catch (e) {
    return refuse(null, ErrorCode.parse, `not valid JSON: ${(e as Error).message}`)
  }
  if (Array.isArray(message)) return refuse(null, ErrorCode.invalidRequest, 'batches are not supported: send one request a line')
  if (typeof message !== 'object' || message === null) {
    return refuse(null, ErrorCode.invalidRequest, 'a request is an object: {"jsonrpc": "2.0", "id": 1, "method": "info"}')
  }
  const {jsonrpc, id, method, params} = message as Record<string, unknown>
  if (id !== undefined && !isId(id)) {
    return refuse(null, ErrorCode.invalidRequest, 'id must be a text, or a number no larger than 2^53')
  }
  if (jsonrpc !== '2.0') return refuse(id ?? null, ErrorCode.invalidRequest, 'jsonrpc must be "2.0"')
  if (typeof method !== 'string') return refuse(id ?? null, ErrorCode.invalidRequest, 'method must be a text')
  if (params !== undefined && (typeof params !== 'object' || params === null || Array.isArray(params))) {
    const answer = refuse(id ?? null, ErrorCode.invalidParams, 'params must be an object: parameters are given by name')
    return id === undefined ? undefined : answer
  }
  return {kind: 'request', id, method, text}
}
