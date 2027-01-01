/**
 * The open document: its session, its file, whether it has changes that were not saved, and the copy of it in memory
 * that a script which throws, or a new worker, goes back to.
 */
import {createHash, randomBytes} from 'node:crypto'
import {readFileSync, renameSync, rmSync, writeFileSync} from 'node:fs'
import {basename, resolve} from 'node:path'

import * as cdcc from 'coredcc-script'
import {Ref, ScriptError, StatusCode, type Context, type LoadReport, type SaveReport, type Session} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'

import {Refusal} from './errors.ts'
import {hostOf} from './host_session.ts'
import type {Checkpoint} from './messages.ts'
import type {PluginSet} from './plugins/loaded.ts'
import {KeptRenders} from './render/kept.ts'

const digest = (bytes: Uint8Array) => createHash('sha256').update(bytes).digest('hex')

/** An error of the file system, as a refusal that names the file. */
export function fileError(doing: string, path: string, e: unknown): Refusal {
  const {code, message} = e as NodeJS.ErrnoException
  if (code === 'ENOENT') return new Refusal('NotFound', `can't ${doing} ${path}: there is no such file or folder`)
  return new Refusal('FailedPrecondition', `can't ${doing} ${path}: ${message}`)
}

/** Makes the first scene the active one. A file without a scene opens too: the document then has none. */
function useFirstScene(session: Session) {
  const status = fd.useFirstScene(hostOf(session.ctx))
  try {
    if (!status.ok() && status.code() !== StatusCode.NotFound) throw ScriptError.from(status)
  } finally {
    status[Symbol.dispose]()
  }
}

/** Loads @p bytes into a document of its own, with the plugins. @p useScene then picks the active scene. */
function load(plugins: PluginSet, bytes: Uint8Array, sourceName: string, useScene: (session: Session) => void) {
  const session = plugins.emptySession()
  try {
    const report = cdcc.loadLibrary(session.ctx, bytes, {sourceName})
    useScene(session)
    return {session, report}
  } catch (e) {
    session[Symbol.dispose]()
    throw e
  }
}

const loadCopy = (plugins: PluginSet, bytes: Uint8Array, scene: string | null, file: string | null) =>
  load(plugins, bytes, file === null ? '' : basename(file), ({ctx}) => cdcc.setScene(ctx, scene === null ? undefined : new Ref(scene)))

/** The document as it was after a request. */
interface Copy {
  bytes: Uint8Array
  /** Of the bytes. */
  digest: string
  scene: string | null
}

export class OpenDocument {
  /** What later renders can be compared with. They don't outlive the session: a reload may change what a save gives. */
  readonly renders = new KeptRenders()
  /** The last copy. When the document can't be saved it is older than it should be, and `failure` says why. */
  private copy: Copy | undefined
  private failure: string | undefined
  /** Something ran since the last copy. */
  private stale = true
  /** The front process doesn't have the last copy yet, or the file and the unsaved state that go with it. */
  private unsent = true
  /** The digest of the copy that was last saved or opened; undefined if it isn't known. */
  private saved: string | undefined
  /** Whether a script left something behind that can run, and change the document, at any time. */
  private loose = false

  private constructor(
    private session: Session,
    private readonly plugins: PluginSet,
    /** Where it was opened from or last saved to. */
    public file: string | null,
    /** Never used twice, in this session or another. */
    readonly id = `doc-${randomBytes(4).toString('hex')}`
  ) {
    this.keep()
    this.saved = this.copy?.digest
  }

  /** The document that another worker had open. */
  static restore({id, file, unsaved, scene, bytes}: Checkpoint, plugins: PluginSet): OpenDocument {
    const {session, report} = loadCopy(plugins, bytes, scene, file)
    if (report.issues.total > 0) console.error('issues of the restored document:', report.issues)
    const document = new OpenDocument(session, plugins, file, id)
    if (unsaved) document.saved = undefined
    return document
  }

  static make(plugins: PluginSet): OpenDocument {
    return new OpenDocument(plugins.newSession(), plugins, null)
  }

  static open(path: string, plugins: PluginSet): {document: OpenDocument; report: LoadReport} {
    const file = resolve(path)
    let bytes: Uint8Array
    try {
      bytes = readFileSync(file)
    } catch (e) {
      throw fileError('open', file, e)
    }
    const {session, report} = load(plugins, bytes, basename(file), useFirstScene)
    return {document: new OpenDocument(session, plugins, file), report}
  }

  get ctx(): Context {
    return this.session.ctx
  }

  get history(): cdcc.HistoryState {
    return cdcc.historyState(this.ctx)
  }

  /** Writes the file through a temporary one beside it, so a failure leaves the old file whole. */
  save(path: string | undefined): {path: string; bytes: number; report: SaveReport} {
    if (path === undefined && this.file === null) {
      throw new Refusal('FailedPrecondition', 'the document has no file yet: give a path')
    }
    const file = path === undefined ? (this.file as string) : resolve(path)
    const {bytes, report} = cdcc.saveLibrary(this.ctx)
    if (this.loose) this.stale = true
    const temporary = `${file}.${process.pid}.tmp`
    try {
      writeFileSync(temporary, bytes)
      renameSync(temporary, file)
    } catch (e) {
      rmSync(temporary, {force: true})
      throw fileError('save', file, e)
    }
    this.file = file
    /* The copy's bytes differ from the file's (`saveCopy`), so what was saved is known by the copy. If that can't be
     * made, the file is written all the same, and the document counts as changed. */
    this.countAsSaved()
    /* Set this even if the bytes are unchanged, because the file path or the saved state may have changed. */
    this.unsent = true
    return {path: file, bytes: bytes.length, report}
  }

  /** The document as saved to memory now; undefined if it can't be saved. */
  current(): Readonly<Copy> | undefined {
    if (this.loose) this.stale = true
    this.keep()
    return this.failure === undefined ? this.copy : undefined
  }

  /** Something ran that may have changed the document. */
  touched() {
    this.stale = true
  }

  /**
   * Runs @p change, which loads, replaces or removes a C++ plugin and says whether node types changed. The document's bytes
   * then differ, because they have the sockets of every node. That isn't an unsaved change: nobody edited anything.
   */
  whilePluginsChange(change: () => {nodesChanged: boolean}) {
    const wasSaved = !this.unsaved
    let nodesChanged = true /* If it throws. */
    try {
      nodesChanged = change().nodesChanged
    } finally {
      if (nodesChanged) {
        this.stale = true
        if (wasSaved) this.countAsSaved()
      }
    }
  }

  /** A script is about to run: makes sure that `backToCopy` goes back to the document as it is now. */
  beforeScript() {
    if (this.loose) this.stale = true
    this.keep()
  }

  /** A script ran. @p loose: it started a timer, a promise or the like. */
  ranScript(loose: boolean) {
    this.stale = true
    this.loose ||= loose
  }

  /**
   * Whether saving now would write something else than what was last saved or opened. Two copies of one document
   * have the same bytes. A file's own bytes differ from those, so the copies made when it was opened or saved are
   * compared. A document that can't be saved counts as changed.
   */
  get unsaved(): boolean {
    const now = this.current()
    return !now || now.digest !== this.saved
  }

  /**
   * After a script that failed: whether the document is as it was before it. If not, the copy is loaded in its place,
   * so the undo history is gone. Undefined if it could not be saved before the script either, so nobody can tell.
   */
  backToCopy(): 'same' | 'loaded' | undefined {
    const before = this.copy
    if (!before || this.failure !== undefined) return undefined
    let now: Copy | undefined
    try {
      now = this.saveCopy()
    } catch {
      /* Not even that works any more. */
    }
    if (now?.digest === before.digest && now.scene === before.scene) {
      this.stale = false
      return 'same'
    }
    const {session} = loadCopy(this.plugins, before.bytes, before.scene, this.file)
    this.renders.clear()
    this.session[Symbol.dispose]()
    this.session = session
    /* A save after loading can differ from what was loaded, so what counts from here on is a new one. */
    const wasSaved = this.saved === before.digest
    this.stale = true
    this.keep()
    this.saved = wasSaved ? this.copy?.digest : undefined
    return 'loaded'
  }

  /** What the front process should keep now; without `document` if it has that already. */
  takeCheckpoint(): {document?: Checkpoint; failed?: string} {
    this.keep()
    if (!this.copy || this.failure !== undefined) return {failed: this.failure}
    if (!this.unsent) return {}
    this.unsent = false
    const {bytes, digest: now, scene} = this.copy
    return {document: {id: this.id, file: this.file, unsaved: now !== this.saved, scene, bytes}}
  }

  close() {
    this.renders.clear()
    this.session[Symbol.dispose]()
  }

  /** Makes the copy current, and takes it as what was saved. */
  private countAsSaved() {
    this.keep()
    this.saved = this.failure === undefined ? this.copy?.digest : undefined
  }

  /** Makes the copy current. */
  private keep() {
    if (!this.stale) return
    try {
      this.use(this.saveCopy())
    } catch (e) {
      if (!(e instanceof ScriptError)) throw e
      this.failure = e.message
    }
    this.stale = false
  }

  private use(next: Copy) {
    const same = this.copy?.digest === next.digest && this.copy.scene === next.scene
    if (!same || this.failure !== undefined) this.unsent = true
    this.copy = next
    this.failure = undefined
  }

  /**
   * Saves the document to memory. This happens after every request that may have changed it, so it is a repeated save:
   * compressed less than a file, and with the parts that didn't change taken from the last one.
   */
  private saveCopy(): Copy {
    const {bytes} = cdcc.saveLibrary(this.ctx, {repeated: true})
    const scene = cdcc.get(this.ctx, 'scene')
    return {bytes, digest: digest(bytes), scene: scene instanceof Ref ? scene.text : null}
  }
}
