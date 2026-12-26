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
}

/** One of the compiler's messages. */
export interface SourceDiagnostic extends Diagnostic {
  /** The line that it is about. */
  source?: string
}

/** What comes to the worker with plugin.load: the build, or why this forgedcc can't make one. */
export type ForWorker = {built: BuiltPlugin} | {cannot: string}
