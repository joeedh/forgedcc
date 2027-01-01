/** Running a client's script on the open document. */
import {createHook} from 'node:async_hooks'

import * as cdcc from 'coredcc-script'
import {ScriptError} from 'coredcc-script'
import * as forgedcc from 'forgedcc-script'

import type {OpenDocument} from '../document.ts'
import {refusalOf, ScriptFailure} from '../errors.ts'
import {compile, importMessage, placeText, ScriptMistake, thrownAt, type Compiled, type Place} from './compile.ts'
import {Printed} from './printed.ts'
import {resultJson, thrownText, type ScriptResult} from './result.ts'

const promiseMessage =
  'the script returned a promise, and nothing waits for it: a script is one undo step, so it has to be done when it returns. ' +
  'Return the value itself, from functions that are not async.'

const wasReloaded =
  "The script did something that undo doesn't cover, so the document was loaded again as it was before the script, and its undo history is gone."

/** Whether the script returned something that has to be waited for. */
function isPromise(x: unknown): x is PromiseLike<unknown> {
  try {
    return typeof (x as {then?: unknown} | null | undefined)?.then === 'function'
  } catch {
    return false
  }
}

/** undoGroup wraps what the script threw when taking back its commands failed too. */
function thrownBy(e: unknown): unknown {
  return e instanceof Error && e.name === 'SuppressedError' ? (e as Error & {suppressed: unknown}).suppressed : e
}

/** The message, the status and the line for what the script threw. */
function describe(e: unknown): {message: string; status: string; place?: Place} {
  if (e instanceof ScriptMistake) return {message: e.message, status: 'InvalidArgument', place: e.place}
  const place = thrownAt(e)
  if (e instanceof ScriptError) return {...refusalOf(e), place}
  return {message: `${e instanceof Error ? '' : 'the script threw '}${thrownText(e)}`, status: 'ScriptThrew', place}
}

function failure(e: unknown, printed: Printed, after?: string): ScriptFailure {
  const {message, status, place} = describe(e)
  const text = (place ? `${placeText(place)}: ` : '') + message + (after ? `${/[.!?]$/.test(message) ? '' : '.'} ${after}` : '')
  return new ScriptFailure(text, {status, ...place, ...printed.result, ...(after && {undoHistoryLost: true})})
}

/** Runs @p body, and says whether it started anything that can run after it: a timer, a promise, a request. */
function watched<T>(body: () => T, ran: (loose: boolean) => void): T {
  let loose = false
  const hook = createHook({init: () => void (loose = true)}).enable()
  try {
    return body()
  } finally {
    hook.disable()
    ran(loose)
  }
}

/** Undoes whatever a failed script left. Returns what the client has to know, if the undo history is gone. */
function takeBack(document: OpenDocument, couldUndo: boolean): string | undefined {
  try {
    forgedcc.recover(document.ctx)
  } catch (e) {
    /* The comparison finds what this left, and loads the document again. */
    console.error('recover after a script failed:', e)
  }
  let how: ReturnType<OpenDocument['backToCopy']>
  try {
    how = document.backToCopy()
  } catch (e) {
    /* The front process starts another worker, or ends the session if the document can't be loaded there either. */
    console.error('the document could not be loaded again after a script:', e)
    process.exit(1)
  }
  if (how === 'loaded') return wasReloaded
  return couldUndo && !cdcc.canUndo(document.ctx) ? 'The script cleared the undo history.' : undefined
}

export type ScriptAnswer = ScriptResult & {printed: string; printedDropped?: number}

/**
 * Runs @p code as one undo step. If it fails, the document is as it was before, and a ScriptFailure is thrown. The
 * result is a promise only for a script that returned one, which is a failure too.
 */
export function runScript(document: OpenDocument, code: string): ScriptAnswer | Promise<never> {
  const printed = new Printed()
  let imported = false
  let compiled: Compiled
  try {
    compiled = compile(code, () => (imported = true))
  } catch (e) {
    throw failure(e, printed)
  }

  document.beforeScript()
  const {ctx} = document
  const couldUndo = cdcc.canUndo(ctx)
  let promise: PromiseLike<unknown> | undefined
  const fail = (e: unknown) => {
    printed.close()
    /* The script can't use what import() returned, so an error from using it would hide the cause.
     * Report the import instead. */
    const why = imported ? new ScriptMistake(importMessage, thrownAt(e)) : thrownBy(e)
    return failure(why, printed, takeBack(document, couldUndo))
  }
  try {
    const result = cdcc.undoGroup(ctx, 'Script', () => {
      const value = watched(() => compiled(ctx, cdcc, forgedcc, printed.console), (loose) => document.ranScript(loose))
      if (isPromise(value)) promise = value
      if (imported) throw new ScriptMistake(importMessage)
      if (promise) throw new ScriptMistake(promiseMessage)
      const open = cdcc.interactiveId(ctx)
      if (open !== undefined) {
        throw new ScriptMistake(`the script left the interactive command ${open} open: end it with cdcc.commitInteractive(ctx), or use forgedcc.withInteractive`)
      }
      return resultJson(value)
    })
    /* The group closed, so nothing can be open. If something is, taking it back is a failure of the script. */
    const {cancelled, groups} = forgedcc.recover(ctx)
    if (cancelled !== undefined || groups > 0) throw new ScriptMistake('the script left an undo step open')
    printed.close()
    return {...result, ...printed.result}
  } catch (e) {
    if (!promise) throw fail(e)
    /* The rest of an async function runs after this one returned. What it does at once is waited for, and taken back. */
    promise.then(undefined, () => {})
    return new Promise((_, failed) => setImmediate(() => failed(fail(e))))
  }
}
