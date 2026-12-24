/** The files a front process keeps for a session: the log, and a folder for the worker's temporary files. */
import {closeSync, mkdirSync, mkdtempSync, openSync, rmSync, writeSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {dirname, join} from 'node:path'

export class SessionFiles {
  /** Open, for the worker to print to. */
  readonly logFile: number
  readonly scratch: string

  constructor(log: string) {
    mkdirSync(dirname(log), {recursive: true, mode: 0o700})
    this.logFile = openSync(log, 'a')
    this.scratch = mkdtempSync(join(tmpdir(), 'forgedcc-headless-'))
  }

  readonly log = (text: string) => {
    writeSync(this.logFile, `[front ${new Date().toISOString()}] ${text}\n`)
  }

  /** Removes the temporary files and closes the log. */
  close() {
    try {
      rmSync(this.scratch, {recursive: true, force: true, maxRetries: 5})
    } catch (e) {
      this.log(`could not remove ${this.scratch}: ${(e as Error).message}`)
    }
    closeSync(this.logFile)
  }
}
