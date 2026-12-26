/** Making documents: each is a host of forgedcc with a coredcc of its own. */
import {Session, type Context} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'

function sessionOf(host: Host | undefined): Session {
  if (!host) throw new Error('forgedcc made no document')
  return new Session(host, fd.context(host) as Context)
}

/** The host of a session's context (coredcc's Session keeps it there). */
export const hostOf = (ctx: Context) => (ctx as unknown as {__host: Host}).__host

/** A document with a scene. */
export const newSession = () => sessionOf(fd.newDocument())
/** One without, for a file to be loaded into. */
export const newEmptySession = () => sessionOf(fd.newEmptyDocument())
