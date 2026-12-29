/** What the front process and the worker send each other over Node's IPC. */
import type {Notice} from './notices.ts'
import type {ForWorker, LoadedPlugin} from './plugins/records.ts'
import type {FrontEnd} from './style.ts'

/** What the worker is started with, as JSON in its first argument. */
export interface WorkerOptions {
  /** forgedcc.node. */
  addon: string
  /** The log file, for `info`. */
  log: string
  /** How long a request may take, in seconds. The front process keeps the time; the worker needs it for `info`. */
  timeLimit: number
  /** A folder for its temporary files. The front process makes it, and removes it at the end. */
  scratch: string
  /** The worker's working folder, where the relative paths of requests and scripts start. */
  folder: string
  /** Whose clients it answers: they know the methods by different names (style.ts). */
  frontEnd: FrontEnd
  /** The folder with documents that were not saved (recovered.ts), for a front end that keeps them. */
  recovered?: string
  versions: Versions
}

/** The commits of the checkout the TypeScript comes from; null when git couldn't say. */
export interface Versions {
  forgedcc: string | null
  ubertopo: string | null
  coredcc: string | null
}

/** The document after a request. The front process keeps the last one, and a new worker starts from it. */
export interface Checkpoint {
  /** The document's id, as clients know it. */
  id: string
  file: string | null
  /** Whether it has changes that are not in its file. */
  unsaved: boolean
  /** The active scene's ref; null for none. A saved document doesn't say which scene is active. */
  scene: string | null
  bytes: Uint8Array
}

export type ToWorker =
  /**
   * Run the request in this line, which the front process has checked. If there are `notices`, the first request about
   * the document is refused with them. `plugin` is what the front process compiled for it, if it is a plugin.load.
   */
  | {type: 'request'; text: string; notices: Notice[]; plugin?: ForWorker; parent?: true}
  /** To a worker that takes the place of one that died: load this plugin, which was loaded before. One at a time. */
  | {type: 'plugin'; plugin: LoadedPlugin}
  /** After that, also with no plugins: open this document, if there was one. The answer is a `checkpoint`. */
  | {type: 'restore'; document: Checkpoint | null}
  /** Close the document and exit. */
  | {type: 'end'}

export type FromWorker =
  /** The worker has loaded forgedcc. */
  | {type: 'ready'}
  /** The request arrived and runs now: if the worker ends before the answer, it was during this request. */
  | {type: 'started'}
  /**
   * The answer to the last request: `body` is JSON text, the result's or the error's. `notices` are those that it
   * didn't give and that still have a use. `history` is what the request did to the undo history of a document that
   * was open before it: nothing, or it changed it and now there is a step to undo, or none. `plugins` is the whole list,
   * if the request changed it.
   */
  | {type: 'answer'; ok: boolean; body: string; end: boolean; notices: Notice[]; history: 'same' | 'step' | 'empty'; plugins?: LoadedPlugin[]}
  /**
   * Follows every answer. Without `document`, nothing changed since the last one; null when none is open.
   * `failed` says why the document could not be saved.
   */
  | {type: 'checkpoint'; document?: Checkpoint | null; failed?: string}
  /** The answer to `plugin`: `refused` says why it was not loaded. */
  | {type: 'plugin'; refused?: string}
  /** The worker is about to end, and why. */
  | {type: 'failed'; message: string}
  /** The answer to `end`: the file with unsaved changes, if there are any. */
  | {type: 'ended'; unsaved: Unsaved | null}

export type Answer = Extract<FromWorker, {type: 'answer'}>
export type Kept = Extract<FromWorker, {type: 'checkpoint'}>

export interface Unsaved {
  file: string | null
}
