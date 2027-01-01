/**
 * Keeps a session going when its worker dies: it holds the last checkpoint, and starts a new worker from it.
 *
 * A worker can end during a request, because forgedcc aborted or the time limit ran out: that request gets an error.
 * It can also end between two, because of something a script left running. Then the next request that names a document
 * isn't run, and gets an error that says what happened. So does the one after a request that the client cancelled
 * while it ran: nobody got its answer.
 *
 * It also has the list of C++ plugins, and compiles them. A new worker loads them one by one before it opens the document,
 * from the builds that were kept. The supervisor leaves out a plugin that ends the worker
 * (or that the worker refuses).
 *
 * A node of a plugin can crash in every request that shows the document, since each runs the graphs. Restarting the worker and
 * loading or removing a plugin run none, so a corrected plugin ends that.
 */
import type {Answer, Checkpoint, Kept, Unsaved, WorkerOptions} from './messages.ts'
import {withoutHints, type Notice} from './notices.ts'
import {compilePlugin, wantedPlugin, type Wanted} from './plugins/compiler.ts'
import {withoutNodes, type ForWorker, type LoadedPlugin} from './plugins/records.ts'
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
  plugins: readonly LoadedPlugin[]
}

/** Told, before the answer to the request, what matters to someone who asks for the document again and again by themselves. */
export interface Watcher {
  /** forgedcc's process ended and was started again, and these nodes for graphs come from the plugins that it has now. */
  crashed(nodes: string[]): void
  /** A plugin was loaded, replaced or removed. */
  plugins(): void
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
  watcher?: Watcher
}

const notCancelled = () => false
const neverAborted = new AbortController().signal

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
  /** Notices to report in the answer to the next request about a document. */
  private notices: Notice[]
  /** The loaded plugins, in the order in which they are loaded again. */
  private plugins: readonly LoadedPlugin[]
  /** Those of the notices that say which plugins the last restart left out. */
  private leftOut: Notice[] = []
  /** The build that runs, and what ends it when the session ends. */
  private building: Promise<ForWorker | {error: RpcError}> | undefined
  private readonly ender = new AbortController()
  private deaths = 0
  /** Set by `end`: no worker is started any more. */
  private ending = false

  /** With @p start, `begin` has to come before the first request. */
  constructor(
    private readonly options: SupervisorOptions,
    start: Start = {document: null, notices: [], plugins: []}
  ) {
    this.last = start.document
    this.notices = start.notices
    this.plugins = start.plugins
    this.worker = this.start()
  }

  get document(): Checkpoint | null {
    return this.last
  }

  /** What another supervisor needs to go on in place of this one. */
  get rest(): Start {
    return {document: this.last, notices: withoutHints(this.notices), plugins: this.plugins}
  }

  /** Whether the request that runs is still being compiled, so that its signal ends it. */
  get compiling(): boolean {
    return this.building !== undefined
  }

  /** Adds @p notice to those that the next request about a document reports. */
  tellLater(notice: Notice) {
    this.notices.push(notice)
  }

  /** The parent put another document in the place of the one that a client knows. */
  replaced(text: string) {
    const kept = withoutHints(this.notices.filter(({about}) => about === 'session'))
    this.notices = [...kept, {about: 'session', text}]
  }

  /** Opens the document it was given. Says why if it can't, and then it is over. */
  async begin(): Promise<{cannot: 'start' | 'open'; why: string} | undefined> {
    const failed = await this.openLast()
    if (failed) this.over = `forgedcc's process can't ${failed.cannot === 'start' ? 'start' : 'open the document'}: ${failed.why}`
    return failed
  }

  /**
   * Runs a request, on a new worker if the last one died. Requests run one at a time. A request does not run if @p cancelled
   * returns true before it begins. If a running request is cancelled, nobody receives its answer, so the next request about
   * the document reports what the cancelled request did. Aborting @p signal stops the compiler in a plugin request.
   */
  async run(request: Request, cancelled = notCancelled, signal: AbortSignal = neverAborted): Promise<Outcome> {
    let plugin: ForWorker | undefined
    const wanted = wantedPlugin(request, this.options.worker.frontEnd)
    if (wanted && this.over === undefined) {
      const compiled = await this.compile(wanted, signal)
      if (this.ending) return this.isOver(false)
      if ('error' in compiled) return refused(compiled.error)
      plugin = compiled
    }
    for (;;) {
      if (!(await this.workerReady())) return this.isOver(false)
      if (cancelled()) return refused({code: ErrorCode.refused, message: 'cancelled before it ran', data: {status: 'Cancelled'}})
      const {worker} = this
      /* A parent's request gets no notices: they are what a client is owed. */
      const {answer, kept} = worker.request(request.text, request.parent ? [] : this.notices, plugin, request.parent)
      const a = await answer
      if (a) {
        if (a.ok) this.deaths = 0
        if (a.plugins) {
          this.plugins = a.plugins
          this.options.watcher?.plugins()
        }
        const dropped = cancelled()
        /* A cancelled request that was refused keeps the old notices, because its unread answer may have carried them */
        if (request.parent) this.notices.push(...a.notices)
        else if (a.ok || !dropped) this.notices = a.notices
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
    this.ender.abort()
    await this.building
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

  /** Compiles in this process, while the worker waits. */
  private async compile(wanted: Wanted, signal: AbortSignal): Promise<ForWorker | {error: RpcError}> {
    const {addon, folder} = this.options.worker
    this.building = compilePlugin({addon, folder}, wanted, AbortSignal.any([signal, this.ender.signal]))
    try {
      return await this.building
    } finally {
      this.building = undefined
    }
  }

  private keep(k: Kept | undefined, after: string) {
    if (!k) {
      /* With no document open, only a request that opens one can have done what a client has to know. */
      if (this.last || this.opensDocument(after)) this.lostRequest = after
      return
    }
    this.behind = k.failed
    if (k.failed) this.options.log(`no checkpoint after ${after}: ${k.failed}`)
    if (k.document !== undefined) this.last = k.document
  }

  private opensDocument(method: string): boolean {
    const {name} = styleOf(this.options.worker.frontEnd)
    return method === name('document.new') || method === name('document.open')
  }

  private noteCancelled(finished: Finished) {
    const notice = this.options.cancelled?.did(finished)
    /* What is lost from the document is said by the notice of the restart. */
    if (notice && (finished.kept || notice.about === 'session')) this.notices.push(notice)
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
    else if (this.last) {
      const whose = request.parent ? "the viewer's" : 'an earlier request without an id'
      this.noteRestart(`forgedcc's process ended during ${whose}, ${request.method} (${why}). ${back}${this.nodesOfPlugins()}`)
    }
    if (!(await this.restart(why))) return this.isOver(true)
    const isLoad = wantedPlugin(request, this.options.worker.frontEnd) !== undefined
    const nodes = isLoad ? '' : this.nodesOfPlugins()
    /* Only now: it may have been cancelled during the restart. */
    if (cancelled() && this.last) this.notices.push({about: 'document', text: `forgedcc's process ended during ${earlier} (${why}). ${back}${nodes}`})
    const hint = isLoad ? ' The plugin was not loaded.' : timedOut && request.method.startsWith('render') ? this.slowRender : ''
    const plugins = request.id !== undefined && !cancelled() ? this.pluginsAfterRestart() : ''
    const message = `forgedcc's process ended during this request (${why}).${hint} ${back}${plugins}${nodes}`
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

  /** What a restart did with the plugins, for an answer that says it in place of the notices. */
  private pluginsAfterRestart(): string {
    const {leftOut, plugins} = this
    this.notices = this.notices.filter((notice) => !leftOut.includes(notice))
    const texts = leftOut.map(({text}) => text)
    if (plugins.length > 0) texts.unshift(`Loaded again, as before this request: the ${plugins.length > 1 ? 'plugins' : 'plugin'} ${plugins.map(({id}) => id).join(', ')}.`)
    return texts.map((text) => ` ${text}`).join('')
  }

  private get nodes(): string[] {
    return this.plugins.flatMap((plugin) => plugin.nodes)
  }

  /** What to do if a node of a plugin ended the process; empty if no plugin has nodes. */
  nodesOfPlugins(): string {
    const {nodes} = this
    if (nodes.length === 0) return ''
    const {name} = styleOf(this.options.worker.frontEnd)
    const has = nodes.length > 1 ? `These nodes for graphs are from plugins: ${nodes.join(', ')}. If one of them` : `A node for graphs is from a plugin: ${nodes[0]}. If it`
    return ` ${has} ended the process, it does so again in every request that shows the document, such as ${name('document.summary')} or a render. First load a corrected plugin with ${name('plugin.load')}, or remove it with ${name('plugin.remove')}: these two run no graph.`
  }

  /** Starts a new worker, loads the plugins and opens the checkpoint in it. */
  private async restart(why: string): Promise<boolean> {
    if (this.ending) return false
    this.worker = this.start()
    const failed = await this.openLast()
    if (failed) return this.giveUp(`forgedcc's process ended (${why}), and the document could not be opened again: ${failed.why}`)
    this.options.say(`forgedcc's process ended (${why}) and was started again`)
    return true
  }

  /** Loads the plugins and opens the checkpoint in a worker that was just started, or in another if a plugin ends that. */
  private async openLast(): Promise<{cannot: 'start' | 'open'; why: string} | undefined> {
    this.leftOut = []
    do {
      if (!(await this.worker.ready)) return {cannot: 'start', why: await this.worker.gone}
    } while (!(await this.loadPlugins()))
    const {worker} = this
    const kept = await worker.restore(this.last)
    if (!kept) return {cannot: 'open', why: await worker.gone}
    this.keep(kept, 'the restart')
    this.lostRequest = undefined
    this.notices = [...withoutHints(this.notices), ...this.leftOut]
    this.options.watcher?.crashed(this.nodes)
    return undefined
  }

  /** Loads the plugins into the new worker. Returns false if a plugin ended the worker. The supervisor then has a new
   * worker and one plugin fewer. */
  private async loadPlugins(): Promise<boolean> {
    const load = styleOf(this.options.worker.frontEnd).name('plugin.load')
    for (const plugin of this.plugins) {
      const {worker} = this
      const answer = await worker.loadAgain(plugin)
      if (answer && answer.refused === undefined) continue
      this.plugins = this.plugins.filter((p) => p !== plugin)
      const text = answer
        ? `The plugin ${plugin.id} was not loaded again: ${answer.refused}. Load it again with ${load}, from ${plugin.path}.${withoutNodes(plugin)}`
        : `The plugin ${plugin.id} is not loaded any more, since loading it again ended forgedcc's process (${await worker.gone}). Correct it before you load it again. It is from ${plugin.path}.${withoutNodes(plugin)}`
      this.leftOut.push({about: 'session', text})
      this.options.log(text)
      if (answer) continue
      if (!this.ending) this.worker = this.start()
      return false
    }
    return true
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
