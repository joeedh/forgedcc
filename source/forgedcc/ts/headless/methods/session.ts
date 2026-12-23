/** Methods about the session itself. */
import {statSync} from 'node:fs'

import {method} from './method.ts'

const info = method({
  name: 'info',
  description:
    'Describes this session: the versions of forgedcc and its libraries, the open document and its file, whether it has unsaved changes, the render adapter, the log file and the time limit in seconds.',
  run({options, document, notice}) {
    return {
      protocol: 1,
      versions: {...options.versions, node: process.versions.node},
      addon: {path: options.addon, modified: statSync(options.addon, {throwIfNoEntry: false})?.mtime.toISOString() ?? null},
      document: document ? {document: document.id, path: document.file, unsaved: document.unsaved} : null,
      /* What the renderer will be made with, on the first render (docs/rendering.md). */
      adapter: process.env.FORGEDCC_ADAPTER ?? 'warp',
      log: options.log,
      timeLimit: options.timeLimit,
      /* That forgedcc's process was started again; the next request about the document is refused with it too. */
      restarted: notice ?? undefined,
    }
  },
})

const shutdown = method({
  name: 'shutdown',
  description: 'Ends the session. Changes that were not saved are lost; the result says whether there were any.',
  run(server) {
    server.ended = true
    return {unsaved: server.document?.unsaved ?? false}
  },
})

export const sessionMethods = [info, shutdown]
