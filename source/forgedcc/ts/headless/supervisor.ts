/**
 * Keeps a session going when its worker dies: it holds the last checkpoint, and starts a new worker from it.
 *
 * A worker can end during a request, because forgedcc aborted or the time limit ran out: that request gets an error.
 * It can also end between two, because of something a script left running. Then the next request that names a document
 * isn't run, and gets an error that says what happened. So does the one after a request that the client cancelled
 * while it ran: nobody got its answer.
 */
import type {Answer, Checkpoint, Kept, Unsaved, WorkerOptions} from './messages.ts'
import {withoutHints, type Notice} from './notices.ts'
import {ErrorCode, type Incoming, type RpcError} from './rpc.ts'
import {styleOf} from './style.ts'
import {WorkerProcess} from './worker_process.ts'

/** So many workers in a row may end without a successful request between them. The last one ends the session. */
const deathLimit = 3

export type Request = Extract<Incoming, {kind: 'request'}>

/**
 * What became of a request: its answer as JSON text, or this supervisor can't go on. `message` then says why, to the
 * request itself, and `later` to another one. `ran`: the request had begun.
 */
export type Outcome =
  | {over: false; ok: boolean; body: string; end: boolean}
  | {over: true; message: string; later: string; ran: boolean}

/** A request that ran to its end, and the checkpoint after it. Without one, the process ended and what it did is lost. */
export interface Finished {
  request: Request
  answer: Answer
  kept: Kept | undefined
}

/** What a supervisor goes on with after one that gave up. */
export interface Start {
  document: Checkpoint | null
  notices: Notice[]
}

export interface SupervisorOptions {
  /** The worker's script. */
  script: string
  worker: WorkerOptions
  /** An open file for what the worker prints. */
  logFile: number
  log(text: string): void
  /** Tells the person who watches stderr. */
  say(text: string): void
  /** What a cancelled request did that the next one has to be told, for a front end whose clients can cancel. */
  cancelled?: {label(request: Request): string; did(finished: Finished): Notice | undefined}
}

const notCancelled = () => false

export class Supervisor {
  /** Why it can't go on, once it can't. */
  over: string | undefined
  private worker: WorkerProcess
  /** The document after the last request; null when none is open. */
  private last: Checkpoint | null
  /** Set while the document couldn't be saved to memory, so that the checkpoint is older than it should be. */
  private behind: string | undefined
  /** The checkpoint that is still being made, after which request. */
  private keeping: {after: string; done: Promise<void>} | undefined
  /** Set when a checkpoint never came: the request whose changes are lost. */
  private lostRequest: string | undefined
  /** What the next request about a document has to be told. */
  private notices: Notice[]
  private deaths = 0
  /** Set by `end`: no worker is started any more. */
  private ending = false

  /** With @p start, `begin` has to come before the first request. */
  constructor(
    private readonly options: SupervisorOptions,
    start: Start = {document: null, notices: []}
  ) {
    this.last = start.document
    this.notices = start.notices
    this.worker = this.start()
  }

  get document(): Checkpoint | null {
    return this.last
  }

  /** What another supervisor needs to go on in place of this one. */
  get rest(): Start {
    return {document: this.last, notices: withoutHints(this.notices)}
  }

  /** Something else that the next request about a document has to be told. */
  tellLater(notice: Notice) {
    this.notices.push(notice)
  }

  /** Opens the document it was given. Says why if it can't, and then it is over. */
  async begin(): Promise<{cannot: 'start' | 'open'; why: string} | undefined> {
    const failed = await this.openLast()
    if (failed) this.over = `forgedcc's process can't ${failed.cannot === 'start' ? 'start' : 'open the document'}: ${failed.why}`
    return failed
  }

  /**
   * Runs a request, on a new worker if the last one died. One at a time. One that is @p cancelled before it begins never
   * runs. After that nobody gets its answer, and the next request about the document is told what it did.
   */
  async run(request: Request, cancelled = notCancelled): Promise<Outcome> {
    for (;;) {
      if (!(await this.workerReady())) return this.isOver(false)
      if (cancelled()) return refused({code: ErrorCode.refused, message: 'cancelled before it ran', data: {status: 'Cancelled'}})
      const {worker} = this
      const {answer, kept} = worker.request(request.text, this.notices)
      const a = await answer
      if (a) {
        if (a.ok) this.deaths = 0
        const dropped = cancelled()
        /* A refusal that nobody got may have been the notices themselves. */
        if (a.ok || !dropped) this.notices = a.notices
        const done = kept.then((k) => {
          this.keep(k, request.method)
          if (dropped) this.noteCancelled({request, answer: a, kept: k})
        })
        this.keeping = {after: request.method, done}
        return {over: false, ok: a.ok, body: a.body, end: a.end}
      }
      /* It ended before it began with this request: run it on the next worker, which gives the notice. */
      if (!worker.started) continue
      return this.diedDuring(request, worker.why as string, worker.timedOut, cancelled)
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
    return this.last?.unsaved ? {file: this.last.file} : null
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
    if (k.document !== undefined) this.last = k.document
  }

  private noteCancelled(finished: Finished) {
    const notice = this.options.cancelled?.did(finished)
    /* What is lost from the document is said by the notice of the restart. */
    if (notice && (finished.kept || notice.about === 'file')) this.notices.push(notice)
  }

  /** Says that the process ended between two requests. The last time it did is enough. */
  private noteRestart(text: string) {
    this.notices = [...this.notices.filter(({about}) => about !== 'restart'), {about: 'restart', text}]
  }

  /** Waits until there is a worker that can take a request. False when the session is over. */
  private async workerReady(): Promise<boolean> {
    await this.keeping?.done
    this.keeping = undefined
    if (this.over || this.ending) return false
    while (this.worker.why !== undefined) {
      const {why} = this.worker
      if (!(await this.worker.ready)) return this.giveUp(`forgedcc's process can't start: ${why}`)
      if (++this.deaths >= deathLimit) return this.giveUp(tooMany(`ended after the last answer (${why})`))
      /* With no document there is nothing that a client has to know. */
      if (this.last || this.lostRequest) this.noteRestart(`forgedcc's process ended after an earlier answer (${why}). ${this.isBack()}`)
      if (!(await this.restart(why))) return false
    }
    /* Not ready: it is gone, and the next call says why. */
    return (await this.worker.ready) || this.workerReady()
  }

  private async diedDuring(request: Request, why: string, timedOut: boolean, cancelled: () => boolean): Promise<Outcome> {
    const label = this.options.cancelled?.label(request) ?? request.method
    const earlier = `${label}, an earlier request that was cancelled while it ran`
    if (++this.deaths >= deathLimit) {
      this.giveUp(tooMany(`ended during this request (${why})`))
      return this.isOver(true, tooMany(`ended during ${earlier} (${why})`))
    }
    const back = this.isBack()
    /* Its answer says it all, so an earlier restart is no news any more. */
    if (request.id !== undefined) this.notices = this.notices.filter(({about}) => about !== 'restart')
    /* A request without an id gets no answer, so the next one has to say it. */
    else if (this.last) this.noteRestart(`forgedcc's process ended during an earlier request without an id, ${request.method} (${why}). ${back}`)
    if (!(await this.restart(why))) return this.isOver(true)
    /* Only now: it may have been cancelled during the restart. */
    if (cancelled() && this.last) this.notices.push({about: 'document', text: `forgedcc's process ended during ${earlier} (${why}). ${back}`})
    const hint = timedOut && request.method.startsWith('render') ? this.slowRender : ''
    const message = `forgedcc's process ended during this request (${why}).${hint} ${back}`
    return refused({code: ErrorCode.restarted, message, data: {status: 'Ended'}})
  }

  /** What a client can do when a render took too long. */
  private get slowRender(): string {
    return ` Ask for a smaller size or fewer views, or ${styleOf(this.options.worker.frontEnd).moreTime}.`
  }

  /** When the document was as the checkpoint has it. */
  get since(): string {
    if (this.lostRequest) return `before the last request, ${this.lostRequest}`
    if (this.behind) return `after an earlier request, since it could not be saved to memory later (${this.behind})`
    return 'after the last successful request'
  }

  /** What a client finds after a restart. */
  isBack(): string {
    if (!this.last) {
      const lost = this.lostRequest ? `What ${this.lostRequest} did is lost. ` : ''
      return `${lost}No document is open.`
    }
    return `The document ${this.last.id} is back at its state ${this.since}, and its undo history is gone.`
  }

  /** Starts a new worker and opens the checkpoint in it. */
  private async restart(why: string): Promise<boolean> {
    if (this.ending) return false
    this.worker = this.start()
    const failed = await this.openLast()
    if (failed) return this.giveUp(`forgedcc's process ended (${why}), and the document could not be opened again: ${failed.why}`)
    this.options.say(`forgedcc's process ended (${why}) and was started again`)
    return true
  }

  /** Opens the checkpoint in a worker that was just started. */
  private async openLast(): Promise<{cannot: 'start' | 'open'; why: string} | undefined> {
    const {worker} = this
    if (!(await worker.ready)) return {cannot: 'start', why: await worker.gone}
    const kept = await worker.restore(this.last)
    if (!kept) return {cannot: 'open', why: await worker.gone}
    this.keep(kept, 'the restart')
    this.lostRequest = undefined
    this.notices = withoutHints(this.notices)
    return undefined
  }

  private giveUp(message: string): false {
    this.over = message
    return false
  }

  private isOver(ran: boolean, later?: string): Outcome {
    const message = this.over ?? 'the session is ending'
    return {over: true, message, later: later ?? message, ran}
  }
}

const refused = (error: RpcError): Outcome => ({over: false, ok: false, body: JSON.stringify(error), end: false})

const tooMany = (how: string) =>
  `forgedcc's process ${how}. It ended ${deathLimit} times without a successful request between`
