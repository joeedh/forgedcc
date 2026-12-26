/**
 * The front process of the headless mode: it reads requests from stdin, hands them to the worker one at a time and
 * writes the answers to stdout. It never loads forgedcc, so nothing else can print there. supervisor.ts replaces a
 * worker that dies. tools/headless.mjs starts it.
 */
import {LineReader} from './lines.ts'
import type {WorkerOptions} from './messages.ts'
import {RequestQueue} from './queue.ts'
import {ErrorCode, errorLine, lineLimit, readLine, resultLine, tooLong, type Id, type Incoming, type RpcError} from './rpc.ts'
import {SessionFiles} from './session_files.ts'
import {Supervisor} from './supervisor.ts'

/** What tools/headless.mjs gives a front end: this one, and the MCP server's (mcp/serve.ts). */
export interface FrontOptions extends Omit<WorkerOptions, 'scratch' | 'frontEnd' | 'folder' | 'recovered'> {
  /** The worker's script. */
  worker: string
}

/* False when the client no longer reads. Waiting for the write keeps answers from piling up in memory. */
const write = (stream: NodeJS.WriteStream, text: string) =>
  new Promise<boolean>((done) => stream.write(text, (e) => done(!e)))

/** The id of the request that @p item cancels. Undefined if it is no `cancel`, or a wrong one, which the worker refuses. */
function cancelledId(item: Incoming): Id | undefined {
  if (item.kind !== 'request' || item.method !== 'cancel') return undefined
  const {id, ...rest} = (JSON.parse(item.text) as {params?: {id?: unknown}}).params ?? {}
  return Object.keys(rest).length === 0 && (typeof id === 'string' || typeof id === 'number') ? id : undefined
}

/** Serves one client until it closes stdin or asks for a shutdown. Resolves with the exit code. */
export async function serve(options: FrontOptions): Promise<number> {
  const files = new SessionFiles(options.log)
  const say = (text: string) => write(process.stderr, `forgedcc headless: ${text}\n`)

  const queue = new RequestQueue()
  let current: {id: Id | undefined; ender: AbortController} | undefined
  /** Cancels a request, if it can be. The answer to `cancel`, which doesn't wait for its turn. */
  const cancel = (id: Id): {cancelled: boolean; reason?: string} => {
    if (current?.id === id) {
      if (!session.compiling) return {cancelled: false, reason: "it is running, and can't be stopped"}
      current.ender.abort()
      return {cancelled: true}
    }
    if (!queue.take(id)) return {cancelled: false, reason: 'no request with this id waits or runs'}
    const error: RpcError = {code: ErrorCode.refused, message: 'cancelled before it ran', data: {status: 'Cancelled'}}
    void write(process.stdout, errorLine(id, error))
    return {cancelled: true}
  }
  const arrived = (item: Incoming | undefined) => {
    const id = item && cancelledId(item)
    if (item?.kind !== 'request' || id === undefined) return queue.push(item)
    const result = JSON.stringify(cancel(id))
    if (item.id !== undefined) void write(process.stdout, resultLine(item.id, result))
  }
  /* A closed pipe is found by the write that fails; without a listener it would end the process. */
  process.stdout.on('error', () => queue.close())
  process.stderr.on('error', () => {})
  const reader = new LineReader(lineLimit, (line) => arrived(readLine(line)), () => queue.push(tooLong()))
  process.stdin.on('data', (chunk: Buffer) => reader.push(chunk))
  process.stdin.on('end', () => {
    reader.end()
    queue.close()
  })
  process.stdin.on('error', () => queue.close())

  const {worker: script, ...rest} = options
  const worker: WorkerOptions = {...rest, scratch: files.scratch, frontEnd: 'headless', folder: process.cwd()}
  /* Not waited for: a client that doesn't read stderr must not stop the session. */
  const session = new Supervisor({script, worker, logFile: files.logFile, log: files.log, say: (text) => void say(text)})
  void say(`what forgedcc prints goes to ${options.log}`)

  const answerEnded = (item: Incoming, message: string) => {
    if (item.kind === 'answered') return write(process.stdout, item.answer)
    if (item.id === undefined) return true
    const error: RpcError = {code: ErrorCode.sessionEnded, message}
    return write(process.stdout, errorLine(item.id, error))
  }

  const isOver = (why: string) => `${why}. The session is over`
  for (let item = await queue.next(); item; item = await queue.next()) {
    if (item.kind === 'answered') {
      if (!(await write(process.stdout, item.answer))) break
      continue
    }
    current = {id: item.id, ender: new AbortController()}
    const outcome = await session.run(item, undefined, current.ender.signal)
    current = undefined
    if (outcome.over) {
      await answerEnded(item, isOver(outcome.message))
      break
    }
    if (item.id !== undefined) {
      const line = outcome.ok ? resultLine(item.id, outcome.body) : errorLine(item.id, outcome.body)
      if (!(await write(process.stdout, line))) break
    }
    if (outcome.end) break
  }

  const over = session.over === undefined ? undefined : isOver(session.over)
  for (const item of queue.stop()) {
    await answerEnded(item, over ?? 'the session was shut down before this request')
  }
  if (over) await say(over)
  const unsaved = await session.end()
  if (unsaved) await say(`the unsaved changes of ${unsaved.file ?? 'a document that was never saved'} are lost`)
  files.close()
  return over ? 1 : 0
}
