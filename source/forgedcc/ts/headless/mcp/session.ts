/** What the tools work on: forgedcc's process and the document in it. */
import type {FrontOptions} from '../front.ts'
import type {WorkerOptions} from '../messages.ts'
import {SessionFiles} from '../session_files.ts'
import {Supervisor, type Outcome} from '../supervisor.ts'

/**
 * How long a call that still runs may take to end, in milliseconds, once the client is gone. The SDK's client stops a
 * server after 2 s, and forgedcc's process, if it is busy, would outlive it. Claude Code on Windows ends both after 0.3 s.
 */
const endLimit = 1500

/**
 * Calls run one at a time, in the order they came: a Supervisor takes one request at a time, while the SDK runs its
 * handlers side by side. The process starts with the first call, since clients also start a server only to ask which
 * protocol it speaks.
 */
export class Session {
  private open: {files: SessionFiles; supervisor: Supervisor} | undefined
  private last: Promise<unknown> = Promise.resolve()
  private ended = false

  constructor(
    private readonly options: FrontOptions,
    /** Where relative paths start. */
    private readonly folder: string,
    /** Tells the person who watches stderr. */
    private readonly say: (text: string) => void
  ) {}

  /**
   * Runs a method once the calls before it are done. Undefined if @p signal was aborted before its turn: then it never
   * runs. One that runs already can't be stopped, and the next waits for it.
   */
  call(method: string, params: string, signal: AbortSignal): Promise<Outcome | undefined> {
    const outcome = this.last.then(() => {
      if (signal.aborted || this.ended) return undefined
      const text = `{"method":${JSON.stringify(method)},"params":${params}}`
      /* Any id: it says that somebody gets the answer. */
      return this.supervisor().run({kind: 'request', id: 0, method, text})
    })
    this.last = outcome.catch(() => {})
    return outcome
  }

  /** Ends forgedcc's process. What still waits never runs. */
  async end() {
    this.ended = true
    if (!this.open) return
    const {files, supervisor} = this.open
    const unsaved = await supervisor.end(endLimit)
    if (unsaved) this.say(`the unsaved changes of ${unsaved.file ?? 'a document that was never saved'} are lost`)
    files.close()
  }

  private supervisor(): Supervisor {
    if (!this.open) {
      const {worker: script, ...rest} = this.options
      const files = new SessionFiles(rest.log)
      const worker: WorkerOptions = {...rest, scratch: files.scratch, frontEnd: 'mcp', folder: this.folder}
      const supervisor = new Supervisor({script, worker, logFile: files.logFile, log: files.log, say: this.say})
      this.open = {files, supervisor}
      this.say(`what forgedcc prints goes to ${rest.log}`)
    }
    return this.open.supervisor
  }
}
