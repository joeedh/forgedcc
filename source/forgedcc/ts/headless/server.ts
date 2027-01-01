/** The state of a session in the worker, and the running of one request. */
import {OpenDocument} from './document.ts'
import {Refusal, Restarted, UnknownMethod} from './errors.ts'
import type {Answer, Checkpoint, FromWorker, WorkerOptions} from './messages.ts'
import {methodTable} from './methods/index.ts'
import {checkParams, type Method, type Params} from './methods/method.ts'
import {noticeText, type Notice} from './notices.ts'
import {PluginSet} from './plugins/loaded.ts'
import {withoutNodes, type ForWorker} from './plugins/records.ts'
import {RecoveredFiles} from './recovered.ts'
import {styleOf, type Style} from './style.ts'

export class Server {
  /** Set by `shutdown`: this answer is the last. */
  ended = false
  /** Notices to report in the answer to the next request about a document. The front process keeps them between requests. */
  notices: Notice[] = []
  /** Documents that were not saved, if the front end keeps them. */
  readonly recovered: RecoveredFiles | undefined
  readonly plugins = new PluginSet((plugin, why) =>
    this.notices.push({about: 'session', text: `The plugin ${plugin.id} is not loaded any more: ${why}. It is from ${plugin.path}.${withoutNodes(plugin)}`})
  )
  /** Whether this request is the parent's (mcp/http.ts): it leaves alone what a client relies on. */
  parent = false
  /** What the front process compiled for this request. */
  compiled: ForWorker | undefined
  private current: OpenDocument | undefined
  /** The serial of the undo history when the request began. */
  private serial = 0
  private readonly style: Style
  private readonly methods: ReadonlyMap<string, Method>

  constructor(readonly options: WorkerOptions) {
    this.style = styleOf(options.frontEnd)
    this.methods = methodTable(this.style)
    if (options.recovered !== undefined) this.recovered = new RecoveredFiles(options.recovered)
  }

  /** A request begins. */
  begin(notices: Notice[], compiled: ForWorker | undefined, parent = false) {
    this.parent = parent
    this.notices = notices
    this.compiled = compiled
    this.serial = this.current?.history.serial ?? 0
  }

  /** What the request did to the undo history. */
  historySince(): Answer['history'] {
    const history = this.current?.history
    if (!history || history.serial === this.serial) return 'same'
    return history.undoId === 0 ? 'empty' : 'step'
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
    /* Report notices before checking the id, because the lost document may be the most recently made one. */
    if (this.notices.length > 0) {
      const text = noticeText(this.notices)
      this.notices = []
      throw new Restarted(text)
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
    /* The others were about the document that is gone now. */
    this.notices = this.notices.filter(({about}) => about === 'session')
    return next
  }

  /** The document of a worker that died, after its plugins. */
  restore(document: Checkpoint | null) {
    if (document) this.current = OpenDocument.restore(document, this.plugins)
  }

  /** What the front process has to know after a request. */
  takeCheckpoint(): Omit<Extract<FromWorker, {type: 'checkpoint'}>, 'type'> {
    return this.current?.takeCheckpoint() ?? {document: null}
  }

  close() {
    this.current?.close()
    this.current = undefined
    this.plugins.close()
  }
}
