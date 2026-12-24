/** The state of a session in the worker, and the running of one request. */
import {OpenDocument} from './document.ts'
import {Refusal, Restarted, UnknownMethod} from './errors.ts'
import type {Checkpoint, FromWorker, WorkerOptions} from './messages.ts'
import {methodTable} from './methods/index.ts'
import {checkParams, type Method, type Params} from './methods/method.ts'
import {styleOf, type Style} from './style.ts'

export class Server {
  /** Set by `shutdown`: this answer is the last. */
  ended = false
  /** What the next request about a document has to be told, after a worker that died between two requests. */
  notice: string | null = null
  private current: OpenDocument | undefined
  /* Whether the notice was given, or has no use any more, since the last answer. */
  private noticed = false
  private readonly style: Style
  private readonly methods: ReadonlyMap<string, Method>

  constructor(readonly options: WorkerOptions) {
    this.style = styleOf(options.frontEnd)
    this.methods = methodTable(this.style)
  }

  get document(): OpenDocument | undefined {
    return this.current
  }

  call(name: string, params: Params): unknown {
    const method = this.methods.get(name)
    if (!method) throw new UnknownMethod(`no method '${name}': there are ${[...this.methods.keys()].join(', ')}`)
    checkParams(name, method.params, params)
    return method.run(this, params)
  }

  /** The open document, if @p id is its id. */
  documentNamed(id: string): OpenDocument {
    /* Before the id is looked at: the document that was made last may be the one that is lost. */
    if (this.notice !== null) {
      const {notice} = this
      this.dropNotice()
      throw new Restarted(notice)
    }
    const {name} = this.style
    if (!this.current) {
      throw new Refusal('FailedPrecondition', `no document is open: use ${name('document.new')} or ${name('document.open')}`)
    }
    if (this.current.id !== id) {
      throw new Refusal('NotFound', `document '${id}' is not open any more, or never was: ${name('info')} says which one is`)
    }
    return this.current
  }

  /** Refuses if unsaved changes would be lost. */
  checkMayReplace(discard: boolean) {
    if (discard || !this.current?.unsaved) return
    throw new Refusal('FailedPrecondition', 'the open document has unsaved changes: save it, or give discard: true to drop them')
  }

  replaceDocument(next: OpenDocument): OpenDocument {
    this.current?.close()
    this.current = next
    /* It was about the document that is gone now. */
    this.dropNotice()
    return next
  }

  /** The document of a worker that died. */
  restore(document: Checkpoint | null, notice: string | null) {
    if (document) this.current = OpenDocument.restore(document)
    this.notice = notice
  }

  /** What the front process has to know after a request. */
  takeCheckpoint(): Omit<Extract<FromWorker, {type: 'checkpoint'}>, 'type'> {
    return this.current?.takeCheckpoint() ?? {document: null}
  }

  /** Whether the notice was given since the last call, or has no use any more. */
  takeNoticed(): boolean {
    const {noticed} = this
    this.noticed = false
    return noticed
  }

  private dropNotice() {
    this.noticed ||= this.notice !== null
    this.notice = null
  }

  close() {
    this.current?.close()
    this.current = undefined
  }
}
