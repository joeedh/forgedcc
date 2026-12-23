/**
 * The table of methods. It never changes while a session runs, whatever commands come and go. Importing it doesn't
 * load forgedcc.node.
 */
import {commandMethods} from './commands.ts'
import {documentMethods} from './document.ts'
import {historyMethods} from './history.ts'
import type {Method} from './method.ts'
import {pathMethods} from './paths.ts'
import {renderMethods} from './render.ts'
import {scriptMethods} from './script.ts'
import {sessionMethods} from './session.ts'
import {summaryMethods} from './summary.ts'

export const methods: ReadonlyMap<string, Method> = new Map(
  [
    ...sessionMethods,
    ...documentMethods,
    ...summaryMethods,
    ...commandMethods,
    ...pathMethods,
    ...historyMethods,
    ...scriptMethods,
    ...renderMethods,
  ].map((m) => [m.name, m])
)
