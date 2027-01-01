/** What the tools work on: forgedcc's process and the document in it. */
import type {FrontOptions} from '../front.ts'
import type {Checkpoint, WorkerOptions} from '../messages.ts'
import type {Notice} from '../notices.ts'
import {RecoveredFiles, recoveredFolder} from '../recovered.ts'
import {ErrorCode, type RpcError} from '../rpc.ts'
import {SessionFiles} from '../session_files.ts'
import {Supervisor, type Request, type Start, type Watcher} from '../supervisor.ts'
import {labelOf, whatItDid} from './cancelled.ts'

/**
 * How long a call that still runs may take to end, in milliseconds, once the client is gone. The SDK's client stops a
 * server after 2 s, and forgedcc's process, if it is busy, would outlive it. Claude Code on Windows ends both after 0.3 s.
 */
const endLimit = 1500

/** What a call gives: JSON text, of its result or its error. */
export type Answer = {ok: boolean; body: string}

interface Open {
  files: SessionFiles
  supervisor: Supervisor
}

const message = (e: unknown) => (e as Error).message
const named = ({file}: {file: string | null}) => file ?? 'a document that was never saved'

/**
 * Calls run one at a time, in the order they came: a Supervisor takes one request at a time, while the SDK runs its
 * handlers side by side. The process starts with the first call, since clients also start a server only to ask which
 * protocol it speaks.
 *
 * A Supervisor gives up after three ends in a row. Another then takes its place, since a client doesn't start a server
 * again by itself.
 */
export class Session {
  private open: Open | undefined
  private last: Promise<unknown> = Promise.resolve()
  private ended = false
  /** Whether a client has called a tool that works on the document. */
  private used = false
  private readonly recovered = new RecoveredFiles(recoveredFolder())
  /** The checkpoint that was written when the client went, with its file, or with why there is none. */
  private written: {document: Checkpoint; path?: string; why?: string} | undefined

  constructor(
    private readonly options: FrontOptions,
    /** Where relative paths start. */
    private readonly folder: string,
    /** Tells the person who watches stderr. */
    private readonly say: (text: string) => void,
    private readonly watcher?: Watcher
  ) {}

  /**
   * Runs a method once the calls before it are done. Undefined if @p signal was aborted before its turn: then it never
   * runs. A call that has started can't be stopped (except while a plugin is still compiling), and the next call waits for it.
   */
  call(method: string, params: string, signal: AbortSignal, parent?: true): Promise<Answer | undefined> {
    const answer = this.last.then(() => {
      if (signal.aborted || this.ended) return undefined
      const text = `{"method":${JSON.stringify(method)},"params":${params}}`
      /* The request below gets id 0. Any id tells forgedcc's process that a caller will receive the answer. */
      if (!parent) this.used = true
      /* A parent's has no id, so that a crash during it is told to the client. */
      return this.run({kind: 'request', id: parent ? undefined : 0, method, text, parent}, signal)
    })
    this.last = answer.catch(() => {})
    return answer
  }

  /** Tells the client that the parent opened another document, if the client has worked on one. */
  replaced(text: string) {
    if (this.used) this.supervisor.replaced(text)
  }

  /**
   * The client is gone. Writes the document if it has unsaved changes, before anything else: Claude Code on Windows ends
   * this process 0.3 s after it closed stdin, and a call that still runs can take longer. What waits never runs.
   */
  stop() {
    if (this.ended) return
    this.ended = true
    this.writeUnsaved()
  }

  /** Ends forgedcc's process, after `stop`. Returns what became of unsaved changes, if there were any. */
  async end(): Promise<string | undefined> {
    this.stop()
    if (!this.open) return undefined
    const {files, supervisor} = this.open
    const unsaved = await supervisor.end(endLimit)
    /* A call that still ran may have finished, and changed or saved the document. */
    this.writeUnsaved()
    files.close()
    const {written} = this
    if (written?.path) return `the unsaved changes of ${named(written.document)} are in ${written.path}`
    if (written) return `the unsaved changes of ${named(written.document)} are lost: ${written.why}`
    return unsaved ? `the unsaved changes of ${named(unsaved)} are lost` : undefined
  }

  /** Writes the document as it was last known, if that has unsaved changes, in place of what this wrote before. */
  private writeUnsaved() {
    const document = this.open?.supervisor.document
    const {written: before} = this
    if (!document || document === before?.document) return
    const older = document.id === before?.document.id ? before.path : undefined
    if (document.unsaved) {
      try {
        this.written = {document, path: this.recovered.keep(document)}
      } catch (e) {
        /* An older one is better than none. */
        if (!before?.path) this.written = {document, why: message(e)}
        return
      }
    } else if (older !== undefined) {
      this.written = undefined
    }
    if (older !== undefined) this.recovered.remove(older)
  }

  private async run(request: Request, signal: AbortSignal): Promise<Answer | undefined> {
    /* The SDK also aborts every call when the client is gone. Then there is nobody to tell. */
    const cancelled = () => signal.aborted && !this.ended
    /* The last call could not start it again. */
    if (this.supervisor.over !== undefined) {
      const {ready, text, about} = await this.startAgain()
      if (this.ended) return undefined
      const why = `forgedcc's process was not running. ${text}`
      if (!ready && (cancelled() || request.parent)) this.supervisor.tellLater({about, text: why})
      if (!ready) return ended(why, false)
    }
    const outcome = await this.supervisor.run(request, cancelled, signal)
    if (!outcome.over) return outcome
    if (this.ended) return undefined
    const {text, about} = await this.startAgain()
    if (cancelled() || request.parent) this.supervisor.tellLater({about, text: `${outcome.later}. ${text}`})
    return ended(`${outcome.message}. ${text}`, outcome.ran)
  }

  /**
   * Puts another Supervisor in the place of one that gave up, with the same document. `ready`: it goes on as if nothing
   * had happened but a restart. The text says what became of the document.
   */
  private async startAgain(): Promise<{ready: boolean; text: string; about: Notice['about']}> {
    const old = this.supervisor
    const {document} = old
    const failed = await this.replace(old.rest)
    if (!failed) return {ready: true, text: `It was started again. ${old.isBack()}${this.supervisor.nodesOfPlugins()}`, about: 'document'}
    const again = 'The next call tries once more.'
    if (!document || failed.cannot === 'start' || this.ended) {
      const kept = document ? ` The document ${document.id} is kept as it was ${old.since}.` : ''
      return {ready: false, text: `It could not be started again: ${failed.why}.${kept} ${again}`, about: 'document'}
    }

    const lost = `The document ${document.id} could not be opened again (${failed.why})`
    let path: string
    try {
      path = this.recovered.keep(document)
    } catch (e) {
      return {ready: false, text: `${lost}, nor written to a file (${message(e)}). It is still in memory. ${again}`, about: 'document'}
    }
    const without = await this.replace({document: null, plugins: old.rest.plugins, notices: old.rest.notices.filter(({about}) => about === 'session')})
    const text = `${lost}. It was written to ${path} as it was ${old.since}, and no document is open now.`
    return {ready: false, text: without ? `${text} The process could not be started again: ${without.why}. ${again}` : text, about: 'session'}
  }

  private replace(start: Start) {
    const next = this.newSupervisor(start)
    /* At once, so that `end` finds it. */
    this.opened.supervisor = next
    return next.begin()
  }

  private get supervisor(): Supervisor {
    return this.opened.supervisor
  }

  private get opened(): Open {
    if (!this.open) {
      const {log} = this.options
      const files = new SessionFiles(log)
      this.open = {files, supervisor: this.newSupervisor(undefined, files)}
      this.say(`what forgedcc prints goes to ${log}`)
    }
    return this.open
  }

  private newSupervisor(start: Start | undefined, files = this.opened.files): Supervisor {
    const {worker: script, ...rest} = this.options
    const {folder, say, recovered, watcher} = this
    const worker: WorkerOptions = {...rest, scratch: files.scratch, frontEnd: 'mcp', folder, recovered: recovered.folder}
    const cancelled = {label: ({method, text}: Request) => labelOf(method, text), did: whatItDid}
    return new Supervisor({script, worker, logFile: files.logFile, log: files.log, say, cancelled, watcher}, start)
  }
}

/** The error of a call that found, or left, a process that could not go on by itself. */
function ended(text: string, ran: boolean): Answer {
  const error: RpcError = {
    code: ErrorCode.restarted,
    message: ran ? text : `${text} This request was not run: send it again if it still fits.`,
    data: {status: ran ? 'Ended' : 'NotRun'},
  }
  return {ok: false, body: JSON.stringify(error)}
}
