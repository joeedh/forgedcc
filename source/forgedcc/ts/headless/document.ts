/** The open document: its session, its file, and whether it has changes that were not saved. */
import {createHash, randomBytes} from 'node:crypto'
import {readFileSync, renameSync, rmSync, writeFileSync} from 'node:fs'
import {basename, resolve} from 'node:path'

import * as cdcc from 'coredcc-script'
import {ScriptError, Session, StatusCode, type Context, type LoadReport, type SaveReport} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'

import {Refusal} from './errors.ts'

const digest = (bytes: Uint8Array) => createHash('sha256').update(bytes).digest('hex')

function sessionOf(host: Host | undefined): Session {
  if (!host) throw new Error('forgedcc made no document')
  return new Session(host, fd.context(host) as Context)
}

/** The host of a session's context (coredcc's Session keeps it there). */
const hostOf = (ctx: Context) => (ctx as unknown as {__host: Host}).__host

/** An error of the file system, as a refusal that names the file. */
function fileError(doing: string, path: string, e: unknown): Refusal {
  const {code, message} = e as NodeJS.ErrnoException
  if (code === 'ENOENT') return new Refusal('NotFound', `can't ${doing} ${path}: there is no such file or folder`)
  return new Refusal('FailedPrecondition', `can't ${doing} ${path}: ${message}`)
}

export class OpenDocument {
  /** Never used twice, in this session or another. */
  readonly id = `doc-${randomBytes(4).toString('hex')}`
  /** Of the document as it was last saved or opened. */
  private saved: string | undefined
  /* Undefined when something ran since it was last found out. */
  private changed: boolean | undefined = false

  private constructor(
    private readonly session: Session,
    /** Where it was opened from or last saved to. */
    public file: string | null
  ) {
    this.saved = this.digest()
  }

  static make(): OpenDocument {
    return new OpenDocument(sessionOf(fd.newDocument()), null)
  }

  static open(path: string): {document: OpenDocument; report: LoadReport} {
    const file = resolve(path)
    let bytes: Uint8Array
    try {
      bytes = readFileSync(file)
    } catch (e) {
      throw fileError('open', file, e)
    }
    const session = sessionOf(fd.newEmptyDocument())
    try {
      const report = cdcc.loadLibrary(session.ctx, bytes, {sourceName: basename(file)})
      const status = fd.useFirstScene(hostOf(session.ctx))
      try {
        /* A file without a scene opens too: the document then has none. */
        if (!status.ok() && status.code() !== StatusCode.NotFound) throw ScriptError.from(status)
      } finally {
        status[Symbol.dispose]()
      }
      return {document: new OpenDocument(session, file), report}
    } catch (e) {
      session[Symbol.dispose]()
      throw e
    }
  }

  get ctx(): Context {
    return this.session.ctx
  }

  /** Writes the file through a temporary one beside it, so a failure leaves the old file whole. */
  save(path: string | undefined): {path: string; bytes: number; report: SaveReport} {
    if (path === undefined && this.file === null) {
      throw new Refusal('FailedPrecondition', 'the document has no file yet: give a path')
    }
    const file = path === undefined ? (this.file as string) : resolve(path)
    const {bytes, report} = cdcc.saveLibrary(this.ctx)
    const temporary = `${file}.${process.pid}.tmp`
    try {
      writeFileSync(temporary, bytes)
      renameSync(temporary, file)
    } catch (e) {
      rmSync(temporary, {force: true})
      throw fileError('save', file, e)
    }
    this.file = file
    this.saved = digest(bytes)
    this.changed = false
    return {path: file, bytes: bytes.length, report}
  }

  /** Something ran that may have changed the document. Stage 2 makes its checkpoint from the same place. */
  touched() {
    this.changed = undefined
  }

  /**
   * Whether saving now would write something else than what was last saved or opened. Two saves of one document
   * have the same bytes. What was opened is saved again to compare with, since a file's own bytes can differ from
   * that. A document that can't be saved counts as changed.
   */
  get unsaved(): boolean {
    this.changed ??= this.saved === undefined || this.digest() !== this.saved
    return this.changed
  }

  close() {
    this.session[Symbol.dispose]()
  }

  private digest(): string | undefined {
    try {
      return digest(cdcc.saveLibrary(this.ctx).bytes)
    } catch (e) {
      if (e instanceof ScriptError) return undefined
      throw e
    }
  }
}
