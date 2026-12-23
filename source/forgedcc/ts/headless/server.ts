/** The state of a session in the worker, and the running of one request. */
import type {OpenDocument} from './document.ts'
import {Refusal, UnknownMethod} from './errors.ts'
import type {WorkerOptions} from './messages.ts'
import {methods} from './methods/index.ts'
import {checkParams, type Params} from './methods/method.ts'

export class Server {
  /** Set by `shutdown`: this answer is the last. */
  ended = false
  private current: OpenDocument | undefined

  constructor(readonly options: WorkerOptions) {}

  get document(): OpenDocument | undefined {
    return this.current
  }

  call(name: string, params: Params): unknown {
    const method = methods.get(name)
    if (!method) throw new UnknownMethod(`no method '${name}': there are ${[...methods.keys()].join(', ')}`)
    checkParams(name, method.params, params)
    return method.run(this, params)
  }

  /** The open document, if @p id is its id. */
  documentNamed(id: string): OpenDocument {
    if (!this.current) throw new Refusal('FailedPrecondition', 'no document is open: use document.new or document.open')
    if (this.current.id !== id) {
      throw new Refusal('NotFound', `document '${id}' is not open any more, or never was: info says which one is`)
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
    return next
  }

  close() {
    this.current?.close()
    this.current = undefined
  }
}
