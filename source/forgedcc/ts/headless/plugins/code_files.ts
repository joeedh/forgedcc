/**
 * Files for the plugins that a client sends as text. They lie beside forgedcc.node, named after their text: the compiler's
 * errors then name a file that can be read, a new worker or session finds the build of the same text again, and a client
 * can go on with the file. They aren't in the folder of the builds, where coredcc deletes what it doesn't know.
 */
import {createHash} from 'node:crypto'
import {mkdirSync, readdirSync, readFileSync, renameSync, rmSync, statSync, utimesSync, writeFileSync} from 'node:fs'
import {join} from 'node:path'

import {pluginCode} from 'forgedcc-script/plugin_build.ts'

const day = 24 * 60 * 60 * 1000
/** As long as coredcc keeps builds. */
const keepDays = 30

function has(file: string, code: string): boolean {
  try {
    return readFileSync(file, 'utf8') === code
  } catch {
    return false
  }
}

/** Writes @p code into a file for the image @p addon, unless it is there, and returns its path. */
export function keepCode(addon: string, code: string): string {
  const root = pluginCode(addon)
  const folder = join(root, createHash('sha256').update(code).digest('hex').slice(0, 16))
  const file = join(folder, 'plugin.cc')
  if (has(file, code)) {
    utimesSync(folder, new Date(), new Date())
    return file
  }
  removeOld(root)
  mkdirSync(folder, {recursive: true})
  /* By way of another file, since another session may read or write the same one now. */
  const temporary = `${file}.${process.pid}.tmp`
  writeFileSync(temporary, code)
  try {
    renameSync(temporary, file)
  } catch (e) {
    rmSync(temporary, {force: true})
    if (!has(file, code)) throw e
  }
  return file
}

function removeOld(root: string) {
  let names: string[] = []
  try {
    names = readdirSync(root)
  } catch {
    /* There is none yet. */
  }
  for (const name of names.filter((n) => /^[0-9a-f]{16}$/.test(n))) {
    const folder = join(root, name)
    try {
      if (Date.now() - statSync(folder).mtimeMs > keepDays * day) rmSync(folder, {recursive: true, force: true})
    } catch {
      /* Another session removes it too, or has it open. */
    }
  }
}
