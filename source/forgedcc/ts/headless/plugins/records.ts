/** What the front process and the worker tell each other about C++ plugins (docs/plugins.md). */
import type {Diagnostic} from 'forgedcc-script/plugin_build.ts'

/** A finished build, for the worker to load. */
export interface BuiltPlugin {
  /** From its COREDCC_PLUGIN. */
  id: string
  dll: string
  /** The source file, or the folder with them. */
  path: string
  optimize: boolean
  /** False if a kept build of the same sources was there. */
  compiled: boolean
  warnings: SourceDiagnostic[]
}

/** A plugin that is loaded. The front process keeps the list, and a new worker gets it before the document. */
export interface LoadedPlugin {
  id: string
  dll: string
  path: string
  optimize: boolean
  /** How many versions of it were loaded in this session. */
  loads: number
  /** The ids of its commands. */
  commands: string[]
  /** The types of its nodes for procedural graphs, such as `proc.plugin.mytools.fin`. */
  nodes: string[]
}

/** What it means for graphs that a plugin is gone, as a sentence after others; empty if it had no nodes. */
export function withoutNodes({nodes}: Pick<LoadedPlugin, 'nodes'>): string {
  if (nodes.length === 0) return ''
  const [has, them] = nodes.length > 1 ? ['nodes', 'these nodes'] : ['a node', 'this node']
  return ` It had ${has} for graphs: ${nodes.join(', ')}. A graph that uses ${them} keeps everything, but gives an error until the plugin is loaded again.`
}

/** One of the compiler's messages. */
export interface SourceDiagnostic extends Diagnostic {
  /** The line that it is about. */
  source?: string
}

/** What comes to the worker with plugin.load: the build, or why this forgedcc can't make one. */
export type ForWorker = {built: BuiltPlugin} | {cannot: string}
