/**
 * The front process of the headless mode: it reads requests from stdin, hands them to the worker one at a time and
 * writes the answers to stdout. It never loads forgedcc, so nothing else can print there. supervisor.ts replaces a
 * worker that dies. tools/headless.mjs starts it.
 */
import {closeSync, mkdirSync, mkdtempSync, openSync, rmSync, writeSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {dirname, join} from 'node:path'

import {LineReader} from './lines.ts'
import type {WorkerOptions} from './messages.ts'
import {RequestQueue} from './queue.ts'
import {ErrorCode, errorLine, lineLimit, readLine, resultLine, tooLong, type Incoming, type RpcError} from './rpc.ts'
import {Supervisor} from './supervisor.ts'

export interface FrontOptions extends Omit<WorkerOptions, 'scratch'> {
  /** The worker's script. */
  worker: string
}

/* False when the client no longer reads. Waiting for the write keeps answers from piling up in memory. */
const write = (stream: NodeJS.WriteStream, text: string) =>
  new Promise<boolean>((done) => stream.write(text, (e) => done(!e)))

/** Serves one client until it closes stdin or asks for a shutdown. Resolves with the exit code. */
export async function serve(options: FrontOptions): Promise<number> {
  mkdirSync(dirname(options.log), {recursive: true, mode: 0o700})
  const logFile = openSync(options.log, 'a')
  const log = (text: string) => writeSync(logFile, `[front ${new Date().toISOString()}] ${text}\n`)
  const say = (text: string) => write(process.stderr, `forgedcc headless: ${text}\n`)

  const queue = new RequestQueue()
  /* A closed pipe is found by the write that fails; without a listener it would end the process. */
  process.stdout.on('error', () => queue.close())
  process.stderr.on('error', () => {})
  const reader = new LineReader(lineLimit, (line) => queue.push(readLine(line)), () => queue.push(tooLong()))
  process.stdin.on('data', (chunk: Buffer) => reader.push(chunk))
  process.stdin.on('end', () => {
    reader.end()
    queue.close()
  })
  process.stdin.on('error', () => queue.close())

  const {worker: script, ...rest} = options
  const scratch = mkdtempSync(join(tmpdir(), 'forgedcc-headless-'))
  /* Not waited for: a client that doesn't read stderr must not stop the session. */
  const session = new Supervisor({script, worker: {...rest, scratch}, logFile, log, say: (text) => void say(text)})
  void say(`what forgedcc prints goes to ${options.log}`)

  const answerEnded = (item: Incoming, message: string) => {
    if (item.kind === 'answered') return write(process.stdout, item.answer)
    if (item.id === undefined) return true
    const error: RpcError = {code: ErrorCode.sessionEnded, message}
    return write(process.stdout, errorLine(item.id, error))
  }

  for (let item = await queue.next(); item; item = await queue.next()) {
    if (item.kind === 'answered') {
      if (!(await write(process.stdout, item.answer))) break
      continue
    }
    const outcome = await session.run(item)
    if (outcome.over) {
      await answerEnded(item, outcome.message)
      break
    }
    if (item.id !== undefined) {
      const line = outcome.ok ? resultLine(item.id, outcome.body) : errorLine(item.id, outcome.body)
      if (!(await write(process.stdout, line))) break
    }
    if (outcome.end) break
  }

  for (const item of queue.stop()) {
    await answerEnded(item, session.over ?? 'the session was shut down before this request')
  }
  if (session.over) await say(session.over)
  const unsaved = await session.end()
  if (unsaved) await say(`the unsaved changes of ${unsaved.file ?? 'a document that was never saved'} are lost`)
  try {
    rmSync(scratch, {recursive: true, force: true, maxRetries: 5})
  } catch (e) {
    log(`could not remove ${scratch}: ${(e as Error).message}`)
  }
  closeSync(logFile)
  return session.over ? 1 : 0
}
