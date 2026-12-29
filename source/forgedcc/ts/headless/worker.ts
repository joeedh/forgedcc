/**
 * The worker process of the headless mode: it loads forgedcc.node, holds the document and runs the requests that the
 * front process passes on. What it prints goes to the log file.
 */
import {createRequire} from 'node:module'

import * as cdcc from 'coredcc-script'

import {toRpcError} from './errors.ts'
import type {FromWorker, ToWorker, WorkerOptions} from './messages.ts'
import type {Params} from './methods/method.ts'
import {placeText, thrownAt} from './script/compile.ts'
import {thrownText} from './script/result.ts'
import {Server} from './server.ts'
import {parseJson} from './values.ts'

const send = (m: FromWorker, sent?: () => void) => process.send!(m, undefined, undefined, () => sent?.())

/* The front process is gone, so nobody is left to answer. */
process.on('disconnect', () => process.exit(0))
/* A script's timer or promise may throw when nothing catches it any more. That ends this process; say why first. */
process.on('uncaughtExceptionMonitor', (e: unknown, origin) => {
  const what = origin === 'unhandledRejection' ? 'a promise was rejected and nothing handled it' : 'an error nothing caught'
  const place = thrownAt(e)
  send({type: 'failed', message: `${what}${place ? `, from ${placeText(place)} of a script` : ''}: ${thrownText(e).slice(0, 1000)}`})
})
/* So that the line of a script is found under coredcc's own frames (script/run.ts). */
Error.stackTraceLimit = 100

const options = JSON.parse(process.argv[2]) as WorkerOptions
const server = new Server(options)

/**
 * Sends the answer, then the checkpoint. Both in one go: nothing a script left running can come between them, and the
 * answer is on its way while the document is saved.
 */
function finish(answer: {ok: boolean; body: string}) {
  const {ended: end, notices, plugins} = server
  send({type: 'answer', ...answer, end, notices, history: server.historySince(), plugins: plugins.takeChange()})
  send({type: 'checkpoint', ...server.takeCheckpoint()})
}

function failed(e: unknown) {
  const error = toRpcError(e)
  if (error.data?.status === 'Internal') console.error(e)
  finish({ok: false, body: JSON.stringify(error)})
}

function request({text, notices, plugin, parent}: Extract<ToWorker, {type: 'request'}>) {
  send({type: 'started'})
  try {
    server.begin(notices, plugin, parent)
    const {method, params = {}} = parseJson(text) as {method: string; params?: Params}
    const result = server.call(method, params)
    if (result instanceof Promise) result.then((r) => finish({ok: true, body: JSON.stringify(r ?? null)}), failed)
    else finish({ok: true, body: JSON.stringify(result ?? null)})
  } catch (e) {
    failed(e)
  }
}

function loadPlugin({plugin}: Extract<ToWorker, {type: 'plugin'}>) {
  let refused: string | undefined
  try {
    server.plugins.load(undefined, plugin, plugin.loads - 1)
  } catch (e) {
    refused = toRpcError(e).message
  }
  /* The front process has the list. */
  server.plugins.takeChange()
  send({type: 'plugin', refused})
}

function restore(m: Extract<ToWorker, {type: 'restore'}>) {
  try {
    server.restore(m.document)
    send({type: 'checkpoint', ...server.takeCheckpoint()})
  } catch (e) {
    console.error(e)
    send({type: 'failed', message: (e as Error).message}, () => process.exit(1))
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
  process.on('message', (m: ToWorker) => {
    if (m.type === 'request') request(m)
    else if (m.type === 'plugin') loadPlugin(m)
    else if (m.type === 'restore') restore(m)
    else end()
  })
  send({type: 'ready'})
} catch (e) {
  console.error(e)
  send({type: 'failed', message: `it can't load ${options.addon}: ${(e as Error).message}`}, () => process.exit(1))
}
