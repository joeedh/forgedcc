/** The table of methods as MCP tools: their names, their schemas, and what a client may assume about each. */
import type {Tool, ToolAnnotations} from '@modelcontextprotocol/server'

import {methodTable} from '../methods/index.ts'
import {renderToFile} from '../methods/render.ts'
import {styleOf, type MethodName} from '../style.ts'

const style = styleOf('mcp')
const {name} = style

/* For a hint that is left out, a client assumes the worst: the tool destroys things and reaches beyond this program. */
const reads: ToolAnnotations = {readOnlyHint: true, openWorldHint: false}
const changes: ToolAnnotations = {readOnlyHint: false, openWorldHint: false}
const anything: ToolAnnotations = {readOnlyHint: false, openWorldHint: true}

const marks: Record<Exclude<MethodName, 'cancel' | 'shutdown'>, ToolAnnotations> = {
  info: reads,
  'document.summary': reads,
  catalog: reads,
  'path.get': reads,
  'path.describe': reads,
  render: reads,
  'document.new': changes,
  'document.open': changes,
  'document.save': changes,
  'command.run': changes,
  'path.set': changes,
  undo: changes,
  redo: changes,
  'script.run': anything,
  'plugin.load': anything,
  'plugin.list': reads,
  'plugin.remove': changes,
  'plugin.info': reads,
}
const annotations = new Map([
  ...Object.entries(marks).map(([method, mark]) => [name(method as MethodName), mark] as const),
  [renderToFile, changes] as const,
])

/** Every tool. The list never changes while the server runs. */
export const tools: readonly Tool[] = [...methodTable(style).values()].map((method) => ({
  name: method.name,
  description: method.description,
  inputSchema: method.params as unknown as Tool['inputSchema'],
  annotations: annotations.get(method.name),
}))

/** How to get a shorter result of a tool, for one that had to be cut. */
const shorter: Record<string, string> = {
  [name('document.summary')]: 'Ask for one list, with a limit of about 50, and use from for the next items.',
  [name('catalog')]: 'Use match, or command for one command.',
  [name('script.run')]: 'Return or print less, such as counts, or only the items that matter.',
  [name('render')]: `For all of it, read the objects with ${name('script.run')}.`,
  [renderToFile]: `For all of it, read the objects with ${name('script.run')}.`,
}
export const howToShorten = (tool: string) =>
  shorter[tool] ?? `Read only the part you need, by a longer path or with ${name('script.run')}.`
