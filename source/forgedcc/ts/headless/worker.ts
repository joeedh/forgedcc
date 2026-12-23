/**
 * The worker process of the headless mode: it loads forgedcc.node, holds the document and runs the requests that the
 * front process passes on. What it prints goes to the log file.
 */
import {createRequire} from 'node:module'

import * as cdcc from 'coredcc-script'

import {toRpcError} from './errors.ts'
import type {FromWorker, ToWorker, WorkerOptions} from './messages.ts'
import type {Params} from './methods/method.ts'
import {Server} from './server.ts'
import {parseJson} from './values.ts'

const send = (m: FromWorker, sent?: () => void) => process.send!(m, undefined, undefined, () => sent?.())

/* The front process is gone, so nobody is left to answer. */
process.on('disconnect', () => process.exit(0))

const options = JSON.parse(process.argv[2]) as WorkerOptions
const server = new Server(options)

function answer(text: string): FromWorker {
  try {
    const {method, params = {}} = parseJson(text) as {method: string; params?: Params}
    const result = server.call(method, params)
    return {type: 'answer', ok: true, body: JSON.stringify(result ?? null), end: server.ended}
  } catch (e) {
    const error = toRpcError(e)
    if (error.data?.status === 'Internal') console.error(e)
    return {type: 'answer', ok: false, body: JSON.stringify(error), end: false}
  }
}

function end() {
  const {document} = server
  const unsaved = document?.unsaved ? {file: document.file} : null
  server.close()
  send({type: 'ended', unsaved}, () => process.exit(0))
}

try {
  cdcc.load(createRequire(import.meta.url)(options.addon))
  process.on('message', (m: ToWorker) => (m.type === 'end' ? end() : send(answer(m.text))))
} catch (e) {
  console.error(e)
  send({type: 'failed', message: `it can't load ${options.addon}: ${(e as Error).message}`}, () => process.exit(1))
}
