/**
 * What differs between the two front ends, for the texts and defaults of the methods they share: the headless mode, which
 * programs drive over JSON-RPC, and the MCP server, which offers the methods to language models as tools.
 */

export type FrontEnd = 'headless' | 'mcp'

/** The methods, by their names in the headless mode. */
export type MethodName =
  | 'info' | 'cancel' | 'shutdown'
  | 'document.new' | 'document.open' | 'document.save' | 'document.summary'
  | 'catalog' | 'command.run'
  | 'path.get' | 'path.describe' | 'path.set'
  | 'undo' | 'redo'
  | 'script.run'
  | 'plugin.load' | 'plugin.list' | 'plugin.remove' | 'plugin.info'
  | 'render'

export interface Style {
  frontEnd: FrontEnd
  /** The name of a method as this front end's clients know it. Every text that names one uses this. */
  name(method: MethodName): string
  /** Where a relative path starts, for a parameter's description. */
  relativePath: string
  /** How many items document.summary gives of a list unless it is asked for another number. */
  summaryItems: number
  /** How to allow a request more time. */
  moreTime: string
}

const styles: Record<FrontEnd, Style> = {
  headless: {
    frontEnd: 'headless',
    name: (method) => method,
    relativePath: "A relative path starts at the session's working folder.",
    summaryItems: 200,
    moreTime: 'start the session with a longer --time-limit',
  },
  /* The APIs of Claude and OpenAI allow no dots in a tool's name. */
  mcp: {
    frontEnd: 'mcp',
    name: (method) => method.replace('.', '_'),
    relativePath: "A relative path starts at the project's folder.",
    summaryItems: 20,
    moreTime: 'have the user add a longer --time-limit to the command that starts this server',
  },
}

export const styleOf = (frontEnd: FrontEnd): Style => styles[frontEnd]
