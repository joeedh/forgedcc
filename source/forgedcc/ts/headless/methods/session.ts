/** Methods about the session itself. */
import {statSync} from 'node:fs'

import {ParamsError} from '../errors.ts'
import {noticeText} from '../notices.ts'
import type {Style} from '../style.ts'
import {method} from './method.ts'

const unlessEmpty = <T>(list: T[] | undefined) => (list?.length ? list : undefined)

const info = (style: Style) =>
  method({
    name: style.name('info'),
    description:
      'Describes this session: the versions of forgedcc and its libraries, the open document and its file, whether it has unsaved changes, the render adapter, the log file and the time limit in seconds.' +
      (style.frontEnd === 'mcp' ? ` "recovered" lists documents that were not saved when a server ended: ${style.name('document.open')} opens them.` : ''),
    run({options, document, notices, recovered}) {
      return {
        protocol: 1,
        versions: {...options.versions, node: process.versions.node},
        addon: {path: options.addon, modified: statSync(options.addon, {throwIfNoEntry: false})?.mtime.toISOString() ?? null},
        document: document ? {document: document.id, path: document.file, unsaved: document.unsaved} : null,
        /* What the renderer will be made with, on the first render (docs/rendering.md). */
        adapter: process.env.FORGEDCC_ADAPTER ?? 'warp',
        log: options.log,
        timeLimit: options.timeLimit,
        /* The next request about the document is refused with it too. */
        ...(notices.length > 0 && {[style.frontEnd === 'mcp' ? 'notice' : 'restarted']: noticeText(notices)}),
        recovered: unlessEmpty(recovered?.list()),
      }
    },
  })

const cancel = (style: Style) =>
  method({
    name: style.name('cancel'),
    description:
      "Cancels a request that waits for its turn, or whose plugin is still being compiled: it is answered with an error of the status Cancelled. One that forgedcc's process has begun can't be stopped. This request doesn't wait for its turn.",
    params: {id: {description: 'The id of the request, a text or a number.'}},
    required: ['id'],
    run() {
      /* The front process answers the others (front.ts). */
      throw new ParamsError("cancel: 'id' must be a text or a number")
    },
  })

const shutdown = (style: Style) =>
  method({
    name: style.name('shutdown'),
    description: 'Ends the session. Changes that were not saved are lost; the result says whether there were any.',
    run(server) {
      server.ended = true
      return {unsaved: server.document?.unsaved ?? false}
    },
  })

/* The client of the MCP server ends it by closing its stdin, and MCP has its own message to cancel a call. */
export const sessionMethods = (style: Style) => (style.frontEnd === 'mcp' ? [info(style)] : [info(style), cancel(style), shutdown(style)])
