/** What the plugin tests of both front ends share. */
import assert from 'node:assert/strict'
import {execFile} from 'node:child_process'
import {mkdirSync, readFileSync, writeFileSync} from 'node:fs'
import {join} from 'node:path'
import {test} from 'node:test'
import {promisify} from 'node:util'

import {out} from '../headless/client.ts'
import {pause} from '../headless/hold.ts'

/** Set by tests/CMakeLists.txt: whether this image was built to load plugins. */
export const expected = process.env.FORGEDCC_PLUGINS === '1'
/** A test for a build that can. The others don't have it: run.mjs refuses skips. */
export const pluginTest = (name: string, fn: () => Promise<void>) => void (expected && test(name, fn))

const folder = join(out, 'plugins')
mkdirSync(folder, {recursive: true})

/** Writes a source file, and returns its path. */
export function sourceFile(name: string, text: string): string {
  const path = join(folder, name)
  writeFileSync(path, text)
  return path
}

const poke = readFileSync(join(process.env.FORGEDCC_ROOT as string, 'tests/node/plugins/poke.cc'), 'utf8')
/** The text of poke.cc, as version @p n. */
export const pokeText = (n: number) => poke.replace('#define VERSION 1', `#define VERSION ${n}`)

/** The ids of the processes that @p pid started and that are compilers or linkers. */
async function compilersOf(pid: number): Promise<number[]> {
  const query = `Get-CimInstance Win32_Process -Filter 'ParentProcessId=${pid}' | Where-Object Name -match 'clang|link' | ForEach-Object ProcessId`
  const {stdout} = await promisify(execFile)('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command', query], {windowsHide: true})
  return stdout.split(/\s+/).filter(Boolean).map(Number)
}

/** Waits until the front process @p pid has a compiler running, and returns its id. */
export async function compilerOf(pid: number): Promise<number> {
  for (let i = 0; i < 100; i++) {
    const [compiler] = await compilersOf(pid)
    if (compiler !== undefined) return compiler
    await pause(50)
  }
  assert.fail('no compiler was started')
}
export const noCompiler = async (pid: number) => assert.deepEqual(await compilersOf(pid), [])
