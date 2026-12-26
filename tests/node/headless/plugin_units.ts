/** The parts of the plugin methods that need no process and no compiler. */
import assert from 'node:assert/strict'
import {existsSync, mkdirSync, readFileSync, rmSync, statSync, utimesSync} from 'node:fs'
import {dirname, join} from 'node:path'
import {test} from 'node:test'

import {pluginCode} from 'forgedcc-script/plugin_build.ts'

import {keepCode} from '../../../source/forgedcc/ts/headless/plugins/code_files.ts'
import {compilePlugin, wantedPlugin} from '../../../source/forgedcc/ts/headless/plugins/compiler.ts'
import {important} from '../../../source/forgedcc/ts/headless/plugins/diagnostics.ts'
import {slow, small} from '../plugins/sources.ts'
import {pluginTest} from '../plugins/support.ts'
import {addon, out} from './client.ts'

const folder = join(out, 'plugin-units')
rmSync(folder, {recursive: true, force: true})
mkdirSync(folder, {recursive: true})

test('only a plugin.load whose parameters the worker accepts is compiled', () => {
  const wanted = (params: unknown, method = 'plugin.load') =>
    wantedPlugin({kind: 'request', id: 1, method, text: JSON.stringify({jsonrpc: '2.0', id: 1, method, params})}, 'headless')
  assert.deepEqual(wanted({path: 'a.cc', id: 'a', optimize: true}), {path: 'a.cc', id: 'a', optimize: true})
  assert.deepEqual(wanted({code: ''}), {code: ''})
  for (const params of [undefined, {}, {path: 'a', code: 'b'}, {path: 1}, {path: 'a', optimize: 1}, {path: 'a', more: 1}, {path: null}]) {
    assert.equal(wanted(params), undefined, JSON.stringify(params))
  }
  assert.equal(wanted({path: 'a.cc'}, 'plugin.list'), undefined)
  assert.equal(wanted({path: 'a.cc'}, 'plugin_load'), undefined)
})

test('the same text has the same file, which is written again if it was changed, and files that nobody used go', () => {
  const image = join(folder, 'image.node')
  const file = keepCode(image, 'one')
  assert.equal(readFileSync(file, 'utf8'), 'one')
  assert.ok(file.startsWith(pluginCode(image)))
  rmSync(file)
  assert.equal(keepCode(image, 'one'), file)
  assert.equal(readFileSync(file, 'utf8'), 'one')
  const other = keepCode(image, 'two')
  assert.notEqual(other, file)
  const old = new Date(Date.now() - 40 * 24 * 3600 * 1000)
  for (const f of [file, other]) utimesSync(dirname(f), old, old)
  /* Being used again keeps it. */
  keepCode(image, 'two')
  assert.ok(Date.now() - statSync(dirname(other)).mtimeMs < 60_000)
  keepCode(image, 'three')
  assert.deepEqual([existsSync(file), existsSync(other)], [false, true])
})

test('of many messages the errors come first, then the notes, and each has its line', () => {
  const file = join(folder, 'lines.cc')
  keepCode(join(folder, 'x.node'), '')
  const at = (severity: 'error' | 'warning' | 'note', text: string, line = 1) => ({file, line, column: 1, severity, text})
  const few = important([at('warning', 'w'), at('error', 'e'), at('note', 'n')], 'error')
  assert.deepEqual([few.diagnostics.map((d) => d.text), few.omitted], [['w', 'e', 'n'], undefined])
  const many = important([...Array(30).keys()].flatMap((i) => [at('note', `n${i}`), at('error', `e${i}`)]), 'error')
  assert.deepEqual(many.diagnostics.map((d) => d.text), [...Array(20).keys()].map((i) => `e${i}`))
  assert.equal(many.omitted, 40)
  const long = important([at('error', 'x'.repeat(5000)), ...Array(19).fill(at('note', 'y'.repeat(5000)))], 'error')
  assert.ok(JSON.stringify(long).length < 6000)
  assert.ok(long.diagnostics.length > 1)
})

pluginTest('a build that takes too long is ended', async () => {
  const code = small('late', {before: `/* ${Date.now()} */${slow(80)}`})
  const start = performance.now()
  const r = await compilePlugin({addon, folder, limit: 1000}, {code}, new AbortController().signal)
  assert.ok('error' in r)
  assert.equal(r.error.data?.status, 'TimedOut')
  assert.match(r.error.message, /took longer than 1 s/)
  assert.ok(performance.now() - start < 15_000)
})
