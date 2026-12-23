/**
 * The front process of the headless mode: it reads requests from stdin, hands them to the worker one at a time and
 * writes the answers to stdout. It never loads forgedcc, so nothing else can print there.
 * tools/headless.mjs starts it.
 */
import {closeSync, mkdirSync, openSync, writeSync} from 'node:fs'
import {dirname} from 'node:path'

import {LineReader} from './lines.ts'
import type {WorkerOptions} from './messages.ts'
import {RequestQueue} from './queue.ts'
import {ErrorCode, errorLine, lineLimit, readLine, resultLine, tooLong, type Incoming, type RpcError} from './rpc.ts'
import {WorkerProcess} from './worker_process.ts'

export interface FrontOptions extends WorkerOptions {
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

  const {addon, log: logPath, versions} = options
  const worker = new WorkerProcess(options.worker, {addon, log: logPath, versions}, logFile)
  log(`worker ${worker.pid} started`)
  await say(`what forgedcc prints goes to ${options.log}`)

  const lost: {why?: string; unanswered: Incoming[]} = {unanswered: []}
  void worker.gone.then((why) => {
    lost.why = why
    lost.unanswered = queue.stop()
    log(`worker ${worker.pid} ended: ${why}`)
  })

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
    const answer = await worker.request(item.text)
    if (!answer) {
      /* Stage 2 starts a new worker here and loads the checkpoint. */
      await answerEnded(item, `forgedcc's process ended during this request (${lost.why}), and the session with it`)
      break
    }
    if (item.id !== undefined) {
      const line = answer.ok ? resultLine(item.id, answer.body) : errorLine(item.id, answer.body)
      if (!(await write(process.stdout, line))) break
    }
    if (answer.end) break
  }

  const died = lost.why
  for (const item of [...lost.unanswered, ...queue.stop()]) {
    await answerEnded(item, died ? `forgedcc's process ended (${died}), and the session with it` : 'the session was shut down before this request')
  }
  if (died) {
    await say(`forgedcc's process ended (${died}); unsaved changes are lost`)
  } else {
    const unsaved = await worker.end()
    if (unsaved) await say(`the unsaved changes of ${unsaved.file ?? 'a document that was never saved'} are lost`)
  }
  closeSync(logFile)
  return died ? 1 : 0
}
