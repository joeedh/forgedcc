/** Undo and redo. */
import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'

import type {Style} from '../style.ts'
import {documentMethod} from './method.ts'

/** What can be undone and redone now, and why the last step did less than asked, if it did. */
const history = (ctx: Context) => ({
  canUndo: cdcc.canUndo(ctx),
  canRedo: cdcc.canRedo(ctx),
  notice: cdcc.historyNotice(ctx) ?? undefined,
})

const step = (style: Style, name: 'undo' | 'redo', description: string) =>
  documentMethod(style, {
    name: style.name(name),
    description: `${description} Returns whether there is more to undo and to redo.`,
    changes: true,
    run({ctx}) {
      cdcc[name](ctx)
      return history(ctx)
    },
  })

export const historyMethods = (style: Style) => [
  step(style, 'undo', `Takes back the last command, script or ${style.name('path.set')}.`),
  step(style, 'redo', 'Does again what the last undo took back.'),
]
