/**
 * The table of methods, with the names and texts of one front end. It never changes while a session runs, whatever
 * commands come and go. Making it doesn't load forgedcc.node.
 */
import type {Style} from '../style.ts'
import {commandMethods} from './commands.ts'
import {documentMethods} from './document.ts'
import {historyMethods} from './history.ts'
import type {Method} from './method.ts'
import {pathMethods} from './paths.ts'
import {pluginMethods} from './plugins.ts'
import {renderMethods} from './render.ts'
import {scriptMethods} from './script.ts'
import {sessionMethods} from './session.ts'
import {summaryMethods} from './summary.ts'

export const methodTable = (style: Style): ReadonlyMap<string, Method> =>
  new Map(
    [
      sessionMethods,
      documentMethods,
      summaryMethods,
      commandMethods,
      pathMethods,
      historyMethods,
      scriptMethods,
      pluginMethods,
      renderMethods,
    ].flatMap((methods) => methods(style).map((m) => [m.name, m] as const))
  )
