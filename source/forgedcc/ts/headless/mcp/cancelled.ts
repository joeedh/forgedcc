/**
 * What a cancelled call did all the same. A call that runs can't be stopped, and its answer is dropped, so the next one
 * about the document is told (notices.ts).
 */
import type {Notice} from '../notices.ts'
import {renderToFile} from '../methods/render.ts'
import type {Finished} from '../supervisor.ts'
import {styleOf} from '../style.ts'

const {name} = styleOf('mcp')

/** The call as the client knows it: its tool, and what it was for if that is short. */
export function labelOf(method: string, text: string): string {
  const {params = {}} = JSON.parse(text) as {params?: {id?: unknown; path?: unknown}}
  if (method === name('command.run')) return `${method} of ${params.id}`
  if (method === name('path.set')) return `${method} of ${params.path}`
  return method
}

/** Undefined for a call that changed nothing and wrote no file, as far as forgedcc knows. */
export function whatItDid({request: {method, text}, answer, kept}: Finished): Notice | undefined {
  const start = `An earlier request, ${labelOf(method, text)}, was cancelled while it ran`
  const finished = `${start}, but finished all the same`
  /* Only when it is needed: a script's result can be long. */
  const body = () => JSON.parse(answer.body)

  if (!answer.ok) {
    /* A new version that failed can take the loaded one with it, and the message says so. */
    if (method === name('plugin.load') && answer.plugins) return {about: 'session', text: `${start}, and failed: ${body().message}`}
    if (method !== name('script.run') || !body().data?.undoHistoryLost) return undefined
    return {about: 'document', text: `${start}, and failed. The document is as it was before it, but its undo history is gone.`}
  }
  switch (method) {
    case name('document.new'):
      return {about: 'document', text: `${finished}: a new document, ${body().document}, is open now.`}
    case name('document.open'): {
      const {document, path} = body()
      return {about: 'document', text: `${finished}: the document ${document}, from ${path}, is open now.`}
    }
    case name('document.save'):
      return {about: 'session', text: `${finished}: it wrote ${body().path}.`}
    case renderToFile: {
      /* A comparison that found no change wrote nothing. */
      const {path, changes} = body()
      const files = [path, changes?.path].filter(Boolean)
      return files.length > 0 ? {about: 'session', text: `${finished}: it wrote ${files.join(' and ')}.`} : undefined
    }
    case name('plugin.load'):
      return {about: 'session', text: `${finished}: the plugin ${body().id} is loaded.`}
    case name('plugin.remove'):
      return {about: 'session', text: `${finished}: the plugin ${body().id} is removed.`}
    case name('undo'):
      if (answer.history === 'same') return undefined
      return {about: 'document', text: `${finished}: it took back one step.`, hint: `${name('redo')} does that step again.`}
    case name('redo'):
      if (answer.history === 'same') return undefined
      return {about: 'document', text: `${finished}: it did one step again.`, hint: `${name('undo')} takes it back.`}
    case name('command.run'):
    case name('path.set'):
    case name('script.run'):
      /* A step counts even if the document is the same after it: undo would take back that one. */
      if (answer.history === 'step') return {about: 'document', text: `${finished}, as one undo step.`, hint: `${name('undo')} takes it back.`}
      if (answer.history === 'empty') return {about: 'document', text: `${finished}. The undo history is gone.`}
      if (kept?.document === undefined && kept?.failed === undefined) return undefined
      return {about: 'document', text: `${finished}. It changed the document in a way that ${name('undo')} doesn't take back.`}
    default:
      return undefined
  }
}
