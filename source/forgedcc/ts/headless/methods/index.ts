/**
 * The table of methods. It never changes while a session runs, whatever commands come and go. Importing it doesn't
 * load forgedcc.node.
 */
import {commandMethods} from './commands.ts'
import {documentMethods} from './document.ts'
import {historyMethods} from './history.ts'
import type {Method} from './method.ts'
import {pathMethods} from './paths.ts'
import {scriptMethods} from './script.ts'
import {sessionMethods} from './session.ts'

/* Stage 3 adds render and document.summary here. */
export const methods: ReadonlyMap<string, Method> = new Map(
  [...sessionMethods, ...documentMethods, ...commandMethods, ...pathMethods, ...historyMethods, ...scriptMethods].map((m) => [m.name, m])
)
