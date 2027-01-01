/** The front process's side of the worker: starting it, asking it, and noticing that it ended. */
import {fork, type ChildProcess, type ForkOptions} from 'node:child_process'

import type {Answer, Checkpoint, FromWorker, Kept, ToWorker, Unsaved, WorkerOptions} from './messages.ts'
import type {Notice} from './notices.ts'
import type {ForWorker, LoadedPlugin} from './plugins/records.ts'

type Message<T extends FromWorker['type']> = Extract<FromWorker, {type: T}>

/* How long the worker may take to close its document before it is stopped. */
const endLimit = 30_000
/** The least time for what no request waits for: saving to memory, and loading again, of a large document. */
const ownLimit = 120_000

export class WorkerProcess {
  /** Whether it was stopped because something took longer than its limit. */
  timedOut = false
  /** Resolves with the reason when the worker is gone. */
  readonly gone: Promise<string>
  /** The same reason, once it is gone. */
  why: string | undefined
  readonly pid: number | undefined
  /** Whether it has begun with the request it was given last. */
  started = false
  /** Resolves when it can take requests; false if it ended before. */
  readonly ready: Promise<boolean>
  private readonly child: ChildProcess
  /* What it said, or what was done to it, that explains the end better than an exit code. */
  private reason: string | undefined
  /* One caller waits for a type of message at a time. All are told when the worker is gone. */
  private readonly waiting = new Map<FromWorker['type'], (m: FromWorker | undefined) => void>()

  /**
   * @p logFile is an open file for what the worker prints: it gets the file itself, so nothing has to be passed on.
   * @p limit is how long a request may take, in milliseconds.
   */
  constructor(
    script: string,
    options: WorkerOptions,
    logFile: number,
    private readonly limit: number
  ) {
    /* fork passes windowsHide on to spawn, though its types don't say so. */
    const how: ForkOptions & {windowsHide: boolean} = {
      stdio: ['ignore', logFile, logFile, 'ipc'],
      cwd: options.folder,
      serialization: 'advanced',
      windowsHide: true,
      /* So that a script's import() can be answered with an error that says what to do (script/compile.ts). */
      execArgv: ['--experimental-vm-modules'],
    }
    this.child = fork(script, [JSON.stringify(options)], how)
    this.pid = this.child.pid
    this.ready = this.expect('ready').then((m) => m !== undefined)
    this.child.on('message', (m: FromWorker) => {
      if (m.type === 'failed') this.reason ??= m.message
      if (m.type === 'started') this.started = true
      this.settle(m.type, m)
    })
    /* 'close' comes after the last message; 'exit' may come before it. */
    this.gone = new Promise((done) => {
      const over = (why: string) => {
        this.why ??= this.reason ?? why
        for (const type of [...this.waiting.keys()]) this.settle(type, undefined)
        done(this.why)
      }
      this.child.on('error', (e) => over(e.message))
      this.child.on('close', (code, signal) => over(String(signal ?? `exit code ${code}`)))
    })
  }

  /**
   * Runs one request; its answer is undefined if the worker ended without giving one, which it is made to do after
   * the time limit. `kept` is the checkpoint that follows. One request at a time, once the worker is ready.
   */
  request(text: string, notices: Notice[], plugin?: ForWorker, parent?: true): {answer: Promise<Answer | undefined>; kept: Promise<Kept | undefined>} {
    this.started = false
    const kept = this.expect('checkpoint')
    const answer = this.within(this.limit, this.expect('answer'))
    this.send({type: 'request', text, notices, plugin, parent})
    return {answer, kept: answer.then((a) => (a ? this.within(Math.max(this.limit, ownLimit), kept) : undefined))}
  }

  /** Loads a plugin of a worker that died, within the time limit of a request. Undefined if this one ended over it. */
  loadAgain(plugin: LoadedPlugin): Promise<Message<'plugin'> | undefined> {
    const loaded = this.within(this.limit, this.expect('plugin'))
    this.send({type: 'plugin', plugin})
    return loaded
  }

  /** Opens the document of a worker that died. Undefined if this one ended over it. */
  restore(document: Checkpoint | null): Promise<Kept | undefined> {
    const kept = this.within(Math.max(this.limit, ownLimit), this.expect('checkpoint'))
    this.send({type: 'restore', document})
    return kept
  }

  /**
   * Ends the worker once it is done with its request, or by force after @p limit milliseconds. Says what was unsaved;
   * undefined if it was gone before.
   */
  async end(limit = endLimit): Promise<Unsaved | null | undefined> {
    const ended = this.within(limit, this.expect('ended'))
    this.send({type: 'end'})
    const r = await ended
    if (r) await this.within(limit, this.gone)
    return r && r.unsaved
  }

  /** Ends the worker by its process id if @p what takes longer than @p limit. */
  private async within<T>(limit: number, what: Promise<T>): Promise<T> {
    const timer = setTimeout(() => {
      this.timedOut = true
      this.reason ??= `it was stopped after the time limit of ${limit / 1000} s`
      this.child.kill('SIGKILL')
    }, limit)
    try {
      return await what
    } finally {
      clearTimeout(timer)
    }
  }

  /** The next message of a type; undefined if the worker is gone. */
  private expect<T extends FromWorker['type']>(type: T): Promise<Message<T> | undefined> {
    if (this.why !== undefined) return Promise.resolve(undefined)
    return new Promise((done) => this.waiting.set(type, done as (m: FromWorker | undefined) => void))
  }

  private settle(type: FromWorker['type'], m: FromWorker | undefined) {
    const done = this.waiting.get(type)
    this.waiting.delete(type)
    done?.(m)
  }

  private send(m: ToWorker) {
    /* Ignore a send failure: it means the worker is exiting, and its 'close' event reports that. */
    this.child.send(m, () => {})
  }
}
