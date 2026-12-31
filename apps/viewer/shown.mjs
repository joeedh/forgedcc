// The document that the viewer shows, as it is asked for from forgedcc's headless mode. Without Electron, so that
// tests/node/mcp/viewer.ts can use it.

/**
 * What the viewer waits for after a notification from the headless mode: the nodes from C++ plugins that may have ended forgedcc's
 * process, or null if it need not wait. Each request for the objects or a picture runs the document's graphs, so such a node
 * would end the process again and again, until a plugin is loaded or removed.
 */
export function waitingAfter(waiting, method, params) {
  if (method === 'crashed') return params.nodes.length > 0 ? params.nodes : null
  if (method === 'plugins') return null
  return waiting
}

/** Whether the viewer may ask for the document now. A person may always. */
export const mayAsk = (waiting, byPerson) => waiting === null || byPerson

/** Why the window doesn't show the document as it is now. */
export function whyWaiting(nodes) {
  const [which, one] = nodes.length > 1 ? ['nodes from C++ plugins were', 'one of these nodes'] : ['a node from a C++ plugin was', 'the node']
  return [
    `forgedcc's process ended while ${which} loaded: ${nodes.join(', ')}.`,
    `If ${one} was the cause, showing the document ends it again. So this window waits until the model loads or removes a plugin.`,
    'Reload (F5) tries at once.',
  ].join('\n')
}

/**
 * Each request gives `{result}`, or `{error}` with a text, or `{waits}` with the text of `whyWaiting`: the viewer didn't ask, or
 * forgedcc's process ended meanwhile.
 */
export class Shown {
  #headless
  #discard
  /** The open document's id. */
  #document = null
  #waiting = null

  /** @p discard: opening another document drops unsaved changes. */
  constructor(headless, {discard}) {
    this.#headless = headless
    this.#discard = discard
  }

  /** Gets every notification of the headless mode. */
  notice(method, params) {
    this.#waiting = waitingAfter(this.#waiting, method, params)
  }

  get waits() {
    return this.#waiting !== null
  }

  /** Opens a file that a person chose. */
  open(path) {
    return this.#ask(true, async () => {
      const opened = await this.#headless.call('document.open', {path, discard: this.#discard})
      this.#document = opened.document
      const {path: file, issues, missingTypes, missingBlocks, missingNodeTypes} = opened
      return {id: opened.document, path: file, issues, missingTypes, missingBlocks, missingNodeTypes, ...(await this.#objects())}
    })
  }

  /** What is open now, after a model's calls; null for nothing. @p byPerson: somebody asked for it, with Reload. */
  current(byPerson) {
    return this.#ask(byPerson, async () => {
      const {document: open} = await this.#headless.call('info')
      if (!open) return null
      this.#document = open.document
      return {id: open.document, path: open.path, ...(await this.#objects())}
    })
  }

  render(params) {
    return this.#ask(false, () => this.#headless.call('render', {document: this.#document, ...params}))
  }

  async #ask(byPerson, run) {
    const before = this.#waiting
    if (!mayAsk(before, byPerson)) return {waits: whyWaiting(before)}
    try {
      const result = await run()
      /* The document can be shown, unless the process has ended since. */
      if (this.#waiting === before) this.#waiting = null
      return {result}
    } catch (e) {
      return this.#waiting && this.#waiting !== before ? {waits: whyWaiting(this.#waiting)} : {error: e.message}
    }
  }

  /** Every object of the active scene, a page at a time. */
  async #objects() {
    const all = []
    for (;;) {
      const params = {document: this.#document, list: 'objects', from: all.length, limit: 200}
      const {objects: page, warnings = []} = await this.#headless.call('document.summary', params)
      all.push(...page.items)
      if (all.length >= page.count || page.items.length === 0) return {objects: all, warnings}
    }
  }
}
