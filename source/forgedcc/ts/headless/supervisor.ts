/**
 * Keeps a session going when its worker dies: it holds the last checkpoint, and starts a new worker from it.
 *
 * A worker can end during a request, because forgedcc aborted or the time limit ran out: that request gets an error.
 * It can also end between two, because of something a script left running. Then the next request that names a document
 * isn't run, and gets an error that says what happened.
 */
import type {Checkpoint, Unsaved, WorkerOptions} from './messages.ts'
import {ErrorCode, type Incoming, type RpcError} from './rpc.ts'
import {styleOf} from './style.ts'
import {WorkerProcess, type Kept} from './worker_process.ts'

/** So many workers in a row may end without a successful request between them. The last one ends the session. */
const deathLimit = 3

type Request = Extract<Incoming, {kind: 'request'}>

/** What became of a request: its answer as JSON text, or the session is over. */
export type Outcome = {over: false; ok: boolean; body: string; end: boolean} | {over: true; message: string}

export interface SupervisorOptions {
  /** The worker's script. */
  script: string
  worker: WorkerOptions
  /** An open file for what the worker prints. */
  logFile: number
  log(text: string): void
  /** Tells the person who watches stderr. */
  say(text: string): void
}

export class Supervisor {
  /** Why the session can't go on, once it can't. */
  over: string | undefined
  private worker: WorkerProcess
  /** The document after the last request; null when none is open. */
  private document: Checkpoint | null = null
  /** Set while the document couldn't be saved to memory, so that the checkpoint is older than it should be. */
  private behind: string | undefined
  /** The checkpoint that is still being made, after which request. */
  private keeping: {after: string; done: Promise<void>} | undefined
  /** Set when a checkpoint never came: the request whose changes are lost. */
  private lostRequest: string | undefined
  /** What the next request about a document has to be told. */
  private notice: string | null = null
  private deaths = 0
  /** Set by `end`: no worker is started any more. */
  private ending = false

  constructor(private readonly options: SupervisorOptions) {
    this.worker = this.start()
  }

  /** Runs a request, on a new worker if the last one died. One at a time. */
  async run(request: Request): Promise<Outcome> {
    for (;;) {
      if (!(await this.workerReady())) return {over: true, message: this.over ?? 'the session is ending'}
      const {worker} = this
      const {answer, kept} = worker.request(request.text)
      const a = await answer
      if (a) {
        if (a.ok) this.deaths = 0
        if (a.noticed) this.notice = null
        this.keeping = {after: request.method, done: kept.then((k) => this.keep(k, request.method))}
        return {over: false, ok: a.ok, body: a.body, end: a.end}
      }
      /* It ended before it began with this request: run it on the next worker, which gives the notice. */
      if (!worker.started) continue
      return this.diedDuring(request, worker.why as string, worker.timedOut)
    }
  }

  /**
   * Ends the worker, and returns what was unsaved. A request that still runs has @p limit milliseconds to end, if that
   * is given; its outcome then means nothing.
   */
  async end(limit?: number): Promise<Unsaved | null> {
    this.ending = true
    await this.keeping?.done
    const unsaved = await this.worker.end(limit)
    if (unsaved !== undefined) return unsaved
    return this.document?.unsaved ? {file: this.document.file} : null
  }

  private start(): WorkerProcess {
    const {script, worker: options, logFile, log} = this.options
    const worker = new WorkerProcess(script, options, logFile, options.timeLimit * 1000)
    log(`worker ${worker.pid} started`)
    void worker.gone.then((why) => log(`worker ${worker.pid} ended: ${why}`))
    return worker
  }

  private keep(k: Kept | undefined, after: string) {
    if (!k) {
      this.lostRequest = after
      return
    }
    this.behind = k.failed
    if (k.failed) this.options.log(`no checkpoint after ${after}: ${k.failed}`)
    if (k.document !== undefined) this.document = k.document
  }

  /** Waits until there is a worker that can take a request. False when the session is over. */
  private async workerReady(): Promise<boolean> {
    await this.keeping?.done
    this.keeping = undefined
    if (this.over || this.ending) return false
    while (this.worker.why !== undefined) {
      const {why} = this.worker
      if (!(await this.worker.ready)) return this.giveUp(`forgedcc's process can't start: ${why}`)
      if (++this.deaths >= deathLimit) return this.giveUp(this.tooMany(`ended after the last answer (${why})`))
      /* With no document there is nothing that a client has to know. */
      if (this.document || this.lostRequest) {
        this.notice =
          `forgedcc's process ended after an earlier answer (${why}). ${this.isBack()} ` +
          'This request was not run: send it again if it still fits.'
      }
      if (!(await this.restart(why))) return false
    }
    /* Not ready: it is gone, and the next call says why. */
    return (await this.worker.ready) || this.workerReady()
  }

  private async diedDuring(request: Request, why: string, timedOut: boolean): Promise<Outcome> {
    const what = `forgedcc's process ended during this request (${why})`
    if (++this.deaths >= deathLimit) {
      this.giveUp(this.tooMany(`ended during this request (${why})`))
    } else {
      /* A request without an id gets no answer, so the next one has to say it. */
      if (request.id === undefined && this.document) {
        this.notice =
          `forgedcc's process ended during an earlier request without an id, ${request.method} (${why}). ${this.isBack()} ` +
          'This request was not run: send it again if it still fits.'
      }
      if (request.id !== undefined) this.notice = null
      const back = this.isBack()
      if (await this.restart(why)) {
        const hint = timedOut && request.method.startsWith('render') ? this.slowRender : ''
        const error: RpcError = {code: ErrorCode.restarted, message: `${what}.${hint} ${back}`, data: {status: 'Ended'}}
        return {over: false, ok: false, body: JSON.stringify(error), end: false}
      }
    }
    return {over: true, message: this.over ?? 'the session is ending'}
  }

  /** What a client can do when a render took too long. */
  private get slowRender(): string {
    return ` Ask for a smaller size or fewer views, or ${styleOf(this.options.worker.frontEnd).moreTime}.`
  }

  /** What a client finds after the restart. */
  private isBack(): string {
    if (!this.document) {
      const lost = this.lostRequest ? `What ${this.lostRequest} did is lost. ` : ''
      return `${lost}No document is open.`
    }
    const since = this.lostRequest
      ? `before the last request, ${this.lostRequest}`
      : this.behind
        ? `after an earlier request, since it could not be saved to memory later (${this.behind})`
        : 'after the last successful request'
    return `The document ${this.document.id} is back at its state ${since}, and its undo history is gone.`
  }

  /** Starts a new worker and opens the checkpoint in it. */
  private async restart(why: string): Promise<boolean> {
    if (this.ending) return false
    this.worker = this.start()
    const {worker} = this
    const kept = (await worker.ready) ? await worker.restore(this.document, this.notice) : undefined
    if (!kept) return this.giveUp(`forgedcc's process ended (${why}), and the document could not be opened again: ${await worker.gone}`)
    this.keep(kept, 'the restart')
    this.lostRequest = undefined
    this.options.say(`forgedcc's process ended (${why}) and was started again`)
    return true
  }

  private readonly tooMany = (how: string) =>
    `forgedcc's process ${how}. It ended ${deathLimit} times without a successful request between`

  private giveUp(message: string): false {
    this.over = `${message}. The session is over`
    return false
  }
}
