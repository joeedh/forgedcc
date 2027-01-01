/** Work that was not saved when the client closed the server. */
import assert from 'node:assert/strict'
import {existsSync, mkdirSync, readdirSync, readFileSync, rmSync, utimesSync, writeFileSync} from 'node:fs'
import {homedir} from 'node:os'
import {basename, dirname, join} from 'node:path'
import {test} from 'node:test'

import {RecoveredFiles, recoveredFolder, recoveredLimit} from '../../../source/forgedcc/ts/headless/recovered.ts'
import {alive, gone, out, recoveredFiles, type Any} from '../headless/client.ts'
import {textOf, Tools} from './client.ts'

const work = join(out, 'unsaved')
rmSync(work, {recursive: true, force: true})
mkdirSync(work, {recursive: true})
const pause = (ms: number) => new Promise((done) => setTimeout(done, ms))
const id = (n: number) => `doc-${n.toString(16).padStart(8, '0')}`
const bytes = (text: string) => Buffer.from(text)

test('where the files go', () => {
  assert.equal(recoveredFolder({LOCALAPPDATA: 'C:/Local'}, 'win32'), join('C:/Local', 'forgedcc', 'recovered'))
  assert.equal(recoveredFolder({}, 'win32'), join(homedir(), 'AppData', 'Local', 'forgedcc', 'recovered'))
  assert.equal(recoveredFolder({XDG_STATE_HOME: '/state'}, 'linux'), join('/state', 'forgedcc', 'recovered'))
  assert.equal(recoveredFolder({}, 'linux'), join(homedir(), '.local', 'state', 'forgedcc', 'recovered'))
  assert.equal(recoveredFolder({LOCALAPPDATA: 'C:/Local', FORGEDCC_RECOVERED: work}, 'win32'), work)
})

test('the ten newest are kept, documents of one name side by side, and files of others are left alone', async () => {
  const files = new RecoveredFiles(join(work, 'ten'))
  assert.deepEqual(files.list(), [])
  const house = join(work, 'house.forge')
  const first = files.keep({id: id(1), file: house, bytes: bytes('1')})
  const second = files.keep({id: id(2), file: house, bytes: bytes('2')})
  assert.deepEqual([readFileSync(first, 'utf8'), readFileSync(second, 'utf8')], ['1', '2'])
  assert.match(basename(first), /^house\.\d{4}-.*Z\.doc-00000001\.forge$/)
  /* Simulate a user saving to the first copy, which makes it the user's own file. */
  writeFileSync(first, 'theirs')
  utimesSync(first, new Date(), new Date(Date.now() + 60_000))
  /* What a server left that was killed while it wrote: long ago, and just now. */
  const [old, young] = [9, 8].map((n) => join(files.folder, `x.2026-01-01T00-00-00-000Z.${id(n)}.forge.tmp`))
  const alone = join(files.folder, `x.2026-01-01T00-00-00-000Z.${id(7)}.json`)
  const mine = join(files.folder, 'mine.forge')
  for (const f of [old, young, alone, mine]) writeFileSync(f, '')
  const then = Date.now() / 1000 - 2 * 24 * 3600
  for (const f of [old, alone, mine]) utimesSync(f, then, then)

  for (let i = 0; i < recoveredLimit; i++) {
    await pause(3)
    files.keep({id: id(100 + i), file: i % 2 ? null : house, bytes: bytes(String(i))})
  }
  const list = files.list()
  assert.equal(list.length, recoveredLimit)
  assert.deepEqual(list.map((r) => readFileSync(r.path, 'utf8')), ['9', '8', '7', '6', '5', '4', '3', '2', '1', '0'])
  assert.deepEqual(list.slice(0, 2).map((r) => r.file), [null, house])
  assert.deepEqual([first, second, old, young, alone, mine].map((f) => existsSync(f)), [true, false, false, true, false, true])
  assert.equal(readdirSync(files.folder).length, 2 * recoveredLimit + 4, 'each has one file beside it')
})

test('a copy of a copy is one of the first file, and long and strange names are fine', () => {
  const files = new RecoveredFiles(join(work, 'again'))
  const house = join(work, 'house.forge')
  const copy = files.keep({id: id(1), file: house, bytes: bytes('1')})
  assert.equal(files.about(copy)?.file, house)
  const again = files.keep({id: id(2), file: copy, bytes: bytes('2')})
  assert.equal(files.about(again)?.file, house)
  assert.match(basename(again), /^house\./)
  assert.equal(files.about(house), undefined)
  for (const name of ['x'.repeat(250), '\u{1f3e0}'.repeat(100)]) {
    const file = join(work, `${name}.forge`)
    assert.equal(files.about(files.keep({id: id(3), file, bytes: bytes('3')}))?.file, file)
  }
  writeFileSync(join(work, 'blocked'), '')
  assert.throws(() => new RecoveredFiles(join(work, 'blocked', 'in')).keep({id: id(1), file: null, bytes: bytes('')}))
})

const clear = () => rmSync(recoveredFiles, {recursive: true, force: true})
const list = () => new RecoveredFiles(recoveredFiles).list()
const box = (t: Tools) => t.call('command_run', {id: 'ubertopo.complex.box'})
const openIn = async (t: Tools, path: string): Promise<Any> => {
  const r = JSON.parse(textOf(await t.raw('document_open', {path, discard: true})))
  t.document = r.document
  return r
}

/** Closes stdin and, as Claude Code does on Windows, kills what is left after 300 ms. */
async function closeAndKill(t: Tools) {
  const pids = [t.pid, ...t.workerPids()]
  const closed = t.close()
  await pause(300)
  for (const pid of pids) if (alive(pid)) process.kill(pid, 'SIGKILL')
  await closed
  for (const pid of pids) await gone(pid)
}

test('closed while idle and killed after 300 ms: the changes are in a file that opens, and the next server says so', async () => {
  clear()
  const path = join(work, 'table.forge')
  const t = await Tools.start()
  await t.open()
  await box(t)
  await t.call('document_save', {path})
  await box(t)
  await closeAndKill(t)

  const [kept, ...others] = list()
  assert.deepEqual([kept.file, others], [path, []])
  assert.equal(dirname(kept.path), recoveredFiles)
  const next = await Tools.start()
  assert.deepEqual(JSON.parse(textOf(await next.raw('info'))).recovered, [kept])
  const opened = await openIn(next, path)
  assert.equal(await next.get('complexes.length'), 1)
  assert.deepEqual([opened.recovered.path, opened.recovered.time], [kept.path, kept.time])
  const copy = await openIn(next, opened.recovered.path)
  assert.equal(await next.get('complexes.length'), 2)
  assert.deepEqual([copy.recoveredFrom.file, copy.recovered], [path, undefined])
  assert.match(copy.recoveredFrom.note, /Give document_save a path/)
  await next.call('document_save', {path})
  const saved = await openIn(next, path)
  assert.deepEqual([saved.recovered, saved.recoveredFrom], [undefined, undefined], 'the file is the newer one now')
  await next.close()
  assert.deepEqual(list(), [kept], 'a saved document leaves nothing')
})

test('closed during a script that never ends, and killed: the document is there as it was before the script', async () => {
  clear()
  const t = await Tools.start()
  await t.open()
  await box(t)
  void t.about('script_run', {code: 'forgedcc.box(ctx, [1, 1, 1]); for (;;) {}'}).catch(() => {})
  await pause(300)
  await closeAndKill(t)
  const [kept, ...others] = list()
  assert.deepEqual([kept.file, others], [null, []])
  const next = await Tools.start()
  await openIn(next, kept.path)
  assert.equal(await next.get('complexes.length'), 1)
  await next.close()
})

test('a script that ends soon after the client left is kept too, in one file; stderr names it', async () => {
  clear()
  const t = await Tools.start()
  await t.open()
  await box(t)
  void t.about('script_run', {code: 'const end = Date.now() + 700; while (Date.now() < end); forgedcc.box(ctx, [1, 1, 1])'}).catch(() => {})
  await pause(300)
  await t.close()
  const [kept, ...others] = list()
  assert.deepEqual(others, [])
  assert.equal(readdirSync(recoveredFiles).length, 2)
  assert.ok(t.stderr.includes(`the unsaved changes of a document that was never saved are in ${kept.path}`), t.stderr)
  const next = await Tools.start()
  await openIn(next, kept.path)
  assert.equal(await next.get('complexes.length'), 2)
  await next.close()
})

test('several servers that close at once each leave their document, and one without changes leaves none', async () => {
  clear()
  const servers = await Promise.all([1, 2, 3].map(() => Tools.start()))
  await Promise.all(servers.map((t) => t.open()))
  await Promise.all(servers.slice(1).map(box))
  await Promise.all(servers.map((t) => t.close()))
  const ids = list().map((r) => /doc-\w+/.exec(r.path)![0])
  assert.deepEqual(ids.sort(), servers.slice(1).map((t) => t.document).sort())
  assert.doesNotMatch(servers[0].stderr, /unsaved/)
})
