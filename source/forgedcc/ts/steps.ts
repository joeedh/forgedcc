/**
 * Undo steps of a script's edits (docs/plans/2026-12-22-script-geometry.md §3.12): `undoGroup` is coredcc's,
 * re-exported; `withInteractive` runs an interactive command around a body and never leaves it open; `recover`
 * puts a document that a script left part way back where commands can run.
 */
import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'

export {closeGroups, groupDepth, undoGroup} from 'coredcc-script'

/** A throw from `body`, or a SuppressedError if the cleanup after it threw too. */
const after = (e: unknown, cleanup: () => void, what: string): unknown => {
  try {
    cleanup()
    return e
  } catch (c) {
    return new SuppressedError(c, e, `${what}: the body threw, and the cleanup failed: ${c instanceof Error ? c.message : String(c)}`)
  }
}

/**
 * Begins the Interactive command `id` (such as `ubertopo.complex.drag`) with `inputs`, runs `body`, and commits it:
 * one undo step for what `body` wrote through `cdcc.writeInteractive`. `ubertopo.complex.drag` is none if it ends where
 * it began. A throw in `body` cancels the command, so nothing of it stays, and goes on; so does a body that returns a
 * promise, since the command must not stay open across an `await`. Not from inside a command's exec or a slot, as `cdcc.beginInteractive`.
 */
export function withInteractive<T>(
  ctx: Context,
  id: string,
  inputs: Record<string, cdcc.Writable | undefined>,
  body: () => T
): T {
  cdcc.beginInteractive(ctx, id, inputs)
  let result: T
  try {
    result = body()
    if (typeof (result as {then?: unknown} | null)?.then === 'function') {
      throw new TypeError(`withInteractive: ${id}: the body returned a promise`)
    }
  } catch (e) {
    throw after(e, () => cdcc.interactiveId(ctx) !== undefined && cdcc.cancelInteractive(ctx), `withInteractive: ${id}`)
  }
  cdcc.commitInteractive(ctx)
  return result
}

/** What `recover` found open. */
export interface Recovered {
  /** The interactive command it cancelled, or undefined. */
  cancelled?: string
  /** How many undo groups it rewound and closed. */
  groups: number
}

/**
 * Cancels an open interactive command, then rewinds and closes every open undo group, innermost first
 * (`cdcc.closeGroups`), so that commands, undo and redo run again. What those groups ran is undone and can't be
 * redone; what earlier steps did stays. For test suites after each case, and for a host after a script it ran stopped
 * part way. A rewind that fails throws, with the groups it hadn't reached still open.
 *
 * Not for a script of the headless mode or the MCP server: that script is an undo group itself, and this would take back all
 * it did so far.
 */
export function recover(ctx: Context): Recovered {
  const cancelled = cdcc.interactiveId(ctx)
  if (cancelled !== undefined) cdcc.cancelInteractive(ctx)
  return {cancelled, groups: cdcc.closeGroups(ctx)}
}
