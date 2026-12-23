/** The front process's side of the worker: starting it, asking it, and noticing that it ended. */
import {fork, type ChildProcess, type ForkOptions} from 'node:child_process'

import type {FromWorker, ToWorker, WorkerOptions} from './messages.ts'

export type Answer = Extract<FromWorker, {type: 'answer'}>
export type Unsaved = Extract<FromWorker, {type: 'ended'}>['unsaved']

/* How long the worker may take to close its document before it is stopped. */
const endLimit = 30_000

export class WorkerProcess {
  /** Resolves with the reason when the worker is gone. */
  readonly gone: Promise<string>
  readonly pid: number | undefined
  private readonly child: ChildProcess
  private failure: string | undefined
  private onMessage: ((m: FromWorker) => void) | undefined

  /** @p logFile is an open file for what the worker prints: it gets the file itself, so nothing has to be passed on. */
  constructor(script: string, options: WorkerOptions, logFile: number) {
    /* fork passes windowsHide on to spawn, though its types don't say so. */
    const how: ForkOptions & {windowsHide: boolean} = {
      stdio: ['ignore', logFile, logFile, 'ipc'],
      serialization: 'advanced',
      windowsHide: true,
    }
    this.child = fork(script, [JSON.stringify(options)], how)
    this.pid = this.child.pid
    this.child.on('message', (m: FromWorker) => {
      if (m.type === 'failed') this.failure = m.message
      else this.onMessage?.(m)
    })
    /* 'close' comes after the last message; 'exit' may come before it. */
    this.gone = new Promise((done) => {
      this.child.on('error', (e) => done(this.failure ?? e.message))
      this.child.on('close', (code, signal) => done(this.failure ?? String(signal ?? `exit code ${code}`)))
    })
  }

  /** Runs one request; undefined if the worker ended without answering it. One at a time. */
  request(text: string): Promise<Answer | undefined> {
    return this.ask({type: 'request', text}, 'answer')
  }

  /** Ends the worker, by force if it takes too long. Says what was unsaved. */
  async end(): Promise<Unsaved> {
    const timer = setTimeout(() => this.child.kill('SIGKILL'), endLimit)
    const ended = await this.ask({type: 'end'}, 'ended')
    await this.gone
    clearTimeout(timer)
    return ended?.unsaved ?? null
  }

  private async ask<T extends FromWorker['type']>(m: ToWorker, type: T): Promise<Extract<FromWorker, {type: T}> | undefined> {
    const reply = new Promise<Extract<FromWorker, {type: T}>>((done) => {
      this.onMessage = (r) => {
        if (r.type === type) done(r as Extract<FromWorker, {type: T}>)
      }
    })
    /* A failure to send means that the worker is going: `gone` says so. */
    this.child.send(m, () => {})
    const r = await Promise.race([reply, this.gone.then(() => undefined)])
    this.onMessage = undefined
    return r
  }
}
