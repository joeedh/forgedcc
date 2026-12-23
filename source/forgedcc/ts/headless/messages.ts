/** What the front process and the worker send each other over Node's IPC. */

/** What the worker is started with, as JSON in its first argument. */
export interface WorkerOptions {
  /** forgedcc.node. */
  addon: string
  /** The log file, for `info`. */
  log: string
  versions: Versions
}

/** The commits of the checkout the TypeScript comes from; null when git couldn't say. */
export interface Versions {
  forgedcc: string | null
  ubertopo: string | null
  coredcc: string | null
}

export type ToWorker =
  /** Run the request in this line, which the front process has checked. */
  | {type: 'request'; text: string}
  /** Close the document and exit. */
  | {type: 'end'}

export type FromWorker =
  /** The answer to the last request: `body` is JSON text, the result's or the error's. */
  | {type: 'answer'; ok: boolean; body: string; end: boolean}
  /** The worker can't start. */
  | {type: 'failed'; message: string}
  /** The answer to `end`: the file with unsaved changes, if there are any. */
  | {type: 'ended'; unsaved: {file: string | null} | null}
