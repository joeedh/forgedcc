/** Undo and redo. */
import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'

import {documentMethod} from './method.ts'

/** What can be undone and redone now, and why the last step did less than asked, if it did. */
const history = (ctx: Context) => ({
  canUndo: cdcc.canUndo(ctx),
  canRedo: cdcc.canRedo(ctx),
  notice: cdcc.historyNotice(ctx) ?? undefined,
})

const step = (name: 'undo' | 'redo', description: string) =>
  documentMethod({
    name,
    description: `${description} Returns whether there is more to undo and to redo.`,
    changes: true,
    run({ctx}) {
      cdcc[name](ctx)
      return history(ctx)
    },
  })

export const historyMethods = [
  step('undo', 'Takes back the last command or path.set.'),
  step('redo', 'Does again what the last undo took back.'),
]
