/**
 * Documents whose changes were not saved when the MCP server ended. Each is saved as a file that document_open can read,
 * with a small JSON file beside it that records which document it was. Several servers may write and remove here at the
 * same time.
 */
import {existsSync, mkdirSync, readdirSync, readFileSync, realpathSync, renameSync, rmSync, statSync, utimesSync, writeFileSync} from 'node:fs'
import {homedir} from 'node:os'
import {basename, dirname, join, parse, resolve} from 'node:path'

import type {Checkpoint} from './messages.ts'

/** How many are kept. */
export const recoveredLimit = 10

/** The folder: `FORGEDCC_RECOVERED` names another than the user's. */
export function recoveredFolder(env: NodeJS.ProcessEnv = process.env, platform = process.platform): string {
  if (env.FORGEDCC_RECOVERED) return resolve(env.FORGEDCC_RECOVERED)
  const data =
    platform === 'win32'
      ? env.LOCALAPPDATA || join(homedir(), 'AppData', 'Local')
      : env.XDG_STATE_HOME || join(homedir(), '.local', 'state')
  return join(data, 'forgedcc', 'recovered')
}

export interface Recovered {
  path: string
  /** The document's own file; null if it was never saved. */
  file: string | null
  /** When it was written, in ISO 8601. */
  time: string
}

/* Only files with such a name are ever removed: <name>.<time>.<document's id>, .forge or .json, and .tmp while written. */
const ours = /^(.+\.\d{4}-\d\d-\d\dT\d\d-\d\d-\d\d-\d{3}Z\.doc-[0-9a-f]{8})\.(forge|json)(\.tmp)?$/
const day = 24 * 60 * 60 * 1000

/** The start of a file's name, for one that this system may not allow as it is, or that is very long. */
const stemOf = (file: string | null) =>
  file === null ? 'untitled' : [...parse(file).name.replace(/[\x00-\x1f<>:"/\\|?*]/g, '_')].slice(0, 40).join('') || 'untitled'

/** A path for comparing: one file has one, however it is written. */
function sameForm(path: string): string {
  let full = resolve(path)
  try {
    full = realpathSync.native(full)
  } catch {
    /* It isn't there any more. */
  }
  return process.platform === 'win32' ? full.toLowerCase() : full
}

const modified = (path: string) => statSync(path, {throwIfNoEntry: false})?.mtimeMs

/** On Windows a scanner may hold a new file for a moment. */
function rename(from: string, to: string) {
  for (let i = 1; ; i++) {
    try {
      renameSync(from, to)
      return
    } catch (e) {
      if (i >= 10) throw e
      Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 10)
    }
  }
}

export class RecoveredFiles {
  constructor(readonly folder: string) {}

  /** Writes a document, and removes what is over the limit. Returns the file. Throws if it can't be written. */
  keep({id, file, bytes}: Pick<Checkpoint, 'id' | 'file' | 'bytes'>): string {
    const now = new Date()
    const of = (file !== null && this.about(file)) || {file}
    const name = `${stemOf(of.file)}.${now.toISOString().replace(/[:.]/g, '-')}.${id}`
    mkdirSync(this.folder, {recursive: true, mode: 0o700})
    /* Write the JSON file first, so that every saved document has its description beside it. */
    this.put(`${name}.json`, JSON.stringify({file: of.file, time: now.toISOString()}), now)
    let path: string
    try {
      path = this.put(`${name}.forge`, bytes, now)
    } catch (e) {
      this.remove(join(this.folder, `${name}.forge`))
      throw e
    }
    this.prune(path)
    return path
  }

  /** Those that are there, the newest first. */
  list(): Recovered[] {
    return this.names()
      .filter((name) => name.endsWith('.forge'))
      .flatMap((name) => this.about(join(this.folder, name)) ?? [])
      .sort((a, b) => (a.time < b.time ? 1 : -1))
  }

  /** What is said of a file here. Undefined for any other, and for one that somebody has saved to since: it is theirs. */
  about(path: string): Recovered | undefined {
    const name = ours.exec(basename(path))
    if (!name || sameForm(dirname(path)) !== sameForm(this.folder)) return undefined
    try {
      const {file, time} = JSON.parse(readFileSync(join(this.folder, `${name[1]}.json`), 'utf8')) as Recovered
      const written = modified(path)
      /* Some file systems keep times only to 2 seconds. */
      if (written === undefined || !(Math.abs(written - Date.parse(time)) <= 2000)) return undefined
      return {path, file: typeof file === 'string' ? file : null, time}
    } catch {
      return undefined
    }
  }

  /** The newest one of the same document as @p path that is newer than that file. */
  newerThan(path: string): Recovered | undefined {
    const at = modified(path)
    const file = this.about(path)?.file ?? path
    const [form, own] = [sameForm(file), sameForm(path)]
    return this.list().find(
      (r) => r.file !== null && sameForm(r.file) === form && sameForm(r.path) !== own && Date.parse(r.time) > (at ?? 0)
    )
  }

  /** Removes one that has no use any more. */
  remove(path: string) {
    try {
      rmSync(path, {force: true})
      if (path.endsWith('.forge')) rmSync(path.replace(/\.forge$/, '.json'), {force: true})
    } catch {
      /* Somebody has it open: the next server that writes tries again. */
    }
  }

  private names(): string[] {
    try {
      return readdirSync(this.folder).filter((name) => ours.test(name))
    } catch {
      return []
    }
  }

  /** Writes a file whole or not at all. Its time says later whether it is still as it was written. */
  private put(name: string, data: string | Uint8Array, time: Date): string {
    const path = join(this.folder, name)
    const temporary = `${path}.tmp`
    try {
      writeFileSync(temporary, data, {mode: 0o600})
      utimesSync(temporary, time, time)
      rename(temporary, path)
      return path
    } catch (e) {
      rmSync(temporary, {force: true})
      throw e
    }
  }

  /** Removes the copies over the limit. It never removes @p last, even if other writers' clocks give that copy an older
   * time. */
  private prune(last: string) {
    const others = this.list().filter(({path}) => path !== last)
    for (const {path} of others.slice(recoveredLimit - 1)) this.remove(path)
    /* What a server left that was killed while it wrote. A day, since another may be writing now. */
    for (const name of this.names()) {
      const path = join(this.folder, name)
      const half = name.endsWith('.tmp') || (name.endsWith('.json') && !existsSync(path.replace(/\.json$/, '.forge')))
      if (half && Date.now() - (modified(path) ?? Infinity) > day) this.remove(path)
    }
  }
}
