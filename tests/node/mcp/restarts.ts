/** forgedcc's process ends three times in a row, or can't go on: the server does. */
import assert from 'node:assert/strict'
import {existsSync, rmSync, writeFileSync} from 'node:fs'
import {join} from 'node:path'
import {test} from 'node:test'

import {inWorker, out, recoveredFiles} from '../headless/client.ts'
import {textOf, Tools} from './client.ts'

const die = {code: 'process.exit(4)'}
const count = (t: Tools) => t.get('complexes.length')

/** A document with a box, which was never saved. */
async function withBox(env?: Record<string, string>): Promise<Tools> {
  const t = await Tools.start({env})
  await t.open()
  await t.call('command_run', {id: 'ubertopo.complex.box'})
  return t
}

test('after three ends in a row the server goes on, with the document', async () => {
  const t = await withBox()
  const back = new RegExp(`The document ${t.document} is back at its state after the last successful request, and its undo history is gone\\.`)
  for (let round = 0; round < 2; round++) {
    for (let i = 0; i < 2; i++) await t.fails('script_run', die, /ended during this request \(exit code 4\)\. The document/)
    const third = await t.fails('script_run', die, /ended during this request \(exit code 4\)\. It ended 3 times without a successful request between\. It was started again\./)
    assert.match(third, back)
    assert.match(third, /\{"status":"Ended"\}$/)
    assert.doesNotMatch(third, /session is over/)
  }
  /* The third is cancelled: the next call gets what it would have said. */
  for (let i = 0; i < 2; i++) await t.fails('script_run', die, /ended during/)
  const c = new AbortController()
  const third = t.about('script_run', {code: 'const end = Date.now() + 500; while (Date.now() < end); process.exit(4)'}, c.signal)
  setTimeout(() => c.abort(), 250)
  await assert.rejects(third)
  const told = await t.fails('path_get', {path: 'scene.name'}, /ended during script_run, an earlier request that was cancelled while it ran.*3 times.*started again.*This request was not run/)
  assert.match(told, back)
  assert.equal(await count(t), 1)
  assert.equal(JSON.parse(textOf(await t.raw('info'))).document.unsaved, true)
  assert.equal(t.workerPids().length, 10)
  await t.close()
})

const spoils = () => inWorker('spoils', '', "if (m.type === 'restore' && m.document) m.document.bytes.fill(0)")

test('a document that can not be opened again is written to a file, and the server goes on without it', async () => {
  const t = await withBox(spoils())
  const text = await t.fails('script_run', die, /could not be opened again \(.+\)\. It was written to .+ as it was after the last successful request, and no document is open now\./)
  const path = /written to (.+\.forge) as it/.exec(text)![1]
  assert.ok(path.startsWith(recoveredFiles) && existsSync(path))
  await t.fails('path_get', {path: 'scene.name'}, /^no document is open/)
  const {recovered} = JSON.parse(textOf(await t.raw('info')))
  assert.deepEqual([recovered[0].path, recovered[0].file], [path, null])
  t.document = JSON.parse(textOf(await t.raw('document_open', {path}))).document
  assert.equal(await count(t), 1)
  await t.close()
})

test('a document that can not be written either stays in memory, and the server ends all the same', async () => {
  const file = join(out, 'no-folder')
  writeFileSync(file, '')
  const t = await withBox({...spoils(), FORGEDCC_RECOVERED: join(file, 'recovered')})
  await t.fails('script_run', die, /could not be opened again.*nor written to a file \(.+\)\. It is still in memory\. The next call tries once more\./)
  await t.fails('path_get', {path: 'scene.name'}, /^forgedcc's process was not running\. .*nor written to a file.*This request was not run/)
  const pid = t.pid
  await t.close()
  assert.match(t.stderr, /the unsaved changes of a document that was never saved are lost: .+/)
  assert.throws(() => process.kill(pid, 0))
})

test('a process that can not start is tried again at the next call, and the document is kept', async () => {
  const stop = join(out, 'no-start')
  const module = join(out, 'may_not_start.cjs')
  writeFileSync(module, `if (process.send && require('node:fs').existsSync(${JSON.stringify(stop)})) process.exit(5)`)
  const t = await withBox({NODE_OPTIONS: `--require "${module.replaceAll('\\', '/')}"`})
  writeFileSync(stop, '')
  await t.fails('script_run', die, /could not be started again: exit code 5\. The document doc-\w+ is kept as it was after the last successful request\. The next call tries once more\./)
  await t.fails('path_get', {path: 'scene.name'}, /was not running\. It could not be started again.*This request was not run/)
  rmSync(stop)
  assert.equal(await count(t), 1)
  await t.close()
})
