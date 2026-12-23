/** Starting and ending: the launcher, the two processes, stdout and the log. */
import assert from 'node:assert/strict'
import {spawnSync} from 'node:child_process'
import {mkdirSync, readdirSync, readFileSync, rmSync, utimesSync, writeFileSync} from 'node:fs'
import {join} from 'node:path'
import {test} from 'node:test'

import {Client, DocumentClient, addon, alive, gone, inWorker, launcher, out} from './client.ts'

test('two sessions that start at once with no bundle both work, leave one, and remove old ones that nobody uses', async () => {
  /* The folder of all sessions here, so this test comes first and the others find its bundle. */
  const folder = join(out, 'bundles')
  rmSync(folder, {recursive: true, force: true})
  /* No process has the id 2^22 + 1: Windows gives multiples of 4, and Linux stops at 2^22. */
  const [unused, used, recent, foreign] = ['a'.repeat(16), 'b'.repeat(16), 'c'.repeat(16), 'mine']
  for (const [name, pid, days] of [[unused, 2 ** 22 + 1, 2], [used, process.pid, 2], [recent, 2 ** 22 + 1, 0], [foreign, 2 ** 22 + 1, 2]] as const) {
    mkdirSync(join(folder, name), {recursive: true})
    writeFileSync(join(folder, name, `used-by-${pid}`), '')
    const then = Date.now() / 1000 - days * 24 * 3600
    utimesSync(join(folder, name), then, then)
  }
  const clients = [1, 2].map(() => new Client())
  const infos = await Promise.all(clients.map((c) => c.call('info')))
  assert.deepEqual(infos.map((i) => i.document), [null, null])
  const kept = () => readdirSync(folder).filter((f) => ![used, recent, foreign].includes(f))
  const [bundle, ...others] = kept()
  assert.deepEqual(others, [])
  const marks = () => readdirSync(join(folder, bundle)).filter((f) => f.startsWith('used-by-'))
  assert.deepEqual(marks().sort(), clients.map((c) => `used-by-${c.child.pid}`).sort())
  await Promise.all(clients.map((c) => c.close()))
  assert.deepEqual(marks(), [])
  for (const name of [used, recent, foreign]) rmSync(join(folder, name), {recursive: true})
  assert.deepEqual(readdirSync(folder), [bundle])
})

test('the launcher says what is wrong on stderr, and nothing on stdout', () => {
  const launch = (...args: string[]) => {
    const r = spawnSync(process.execPath, [launcher, ...args], {encoding: 'utf8', input: '{"jsonrpc":"2.0","id":1,"method":"info"}\n'})
    assert.equal(r.stdout, '')
    return [r.status, r.stderr] as const
  }
  const [missing, why] = launch('--addon', join(out, 'none.node'))
  assert.equal(missing, 1)
  assert.match(why, /there is no .*none\.node/)
  const [wrong, usage] = launch('--adon', addon)
  assert.equal(wrong, 2)
  assert.match(usage, /usage: node tools\/headless\.mjs/)
  for (const limit of ['0', 'soon', '1e9']) {
    const [status, message] = launch('--addon', addon, '--time-limit', limit)
    assert.equal(status, 2)
    assert.match(message, /--time-limit takes a number of seconds above 0/)
  }
  /* A file that is no addon. */
  const folder = join(out, 'bad-bundles')
  const [bad, bundling] = launch('--addon', launcher, '--bundles', folder)
  assert.equal(bad, 1)
  assert.match(bundling, /could not be bundled/)
  assert.deepEqual(readdirSync(folder), [], 'nothing half made stays')
})

test('closing stdin answers what was sent, says that changes are lost, and leaves no process', async () => {
  const c = new DocumentClient()
  await c.open()
  const pid = c.workerPid()
  assert.ok(alive(pid))
  const boxes = [1, 2, 3].map(() => c.run('ubertopo.complex.box'))
  const count = c.get('complexes.length')
  /* The last line has no end. */
  const last = c.answer('last')
  c.write('{"jsonrpc":"2.0","id":"last","method":"info"}')
  await c.close()
  assert.equal((await Promise.all(boxes)).length, 3)
  assert.equal(await count, 3)
  assert.equal((await last).result.document.unsaved, true)
  assert.match(c.stderr, /unsaved changes of a document that was never saved are lost/)
  assert.ok(!alive(pid))
})

test('shutdown ends the session while stdin stays open; what was sent after it is refused', async () => {
  const c = new DocumentClient()
  await c.open()
  const pid = c.workerPid()
  /* One write, so that all three are there when the first runs. */
  const answers = Promise.all(['down', 'a', 'b'].map((id) => c.answer(id)))
  c.write(['shutdown', 'info', 'info'].map((method, i) => JSON.stringify({jsonrpc: '2.0', id: ['down', 'a', 'b'][i], method}) + '\n').join(''))
  const [down, ...late] = await answers
  assert.deepEqual(down.result, {unsaved: false})
  for (const r of late) assert.equal(r.error?.code, -32001)
  assert.equal(await c.ended, 0)
  c.checkClean()
  assert.doesNotMatch(c.stderr, /unsaved/)
  assert.ok(!alive(pid))
})

test('killing the front process ends the worker too', async () => {
  const c = new DocumentClient()
  await c.open()
  const pid = c.workerPid()
  c.child.kill('SIGKILL')
  await c.ended
  await gone(pid)
})

/* 4 MB a request, more than a pipe holds: from JS, and past it as printf does. */
const prints = `for (let i = 0; i < 20; i++) { console.log('JS' + 'x'.repeat(1e5)); writeSync(1, 'NATIVE' + 'y'.repeat(1e5) + '\\n') }`

test('what the worker prints goes to the log, never to stdout, and an unread stderr stops nothing', async () => {
  const c = new DocumentClient({env: inWorker('prints', prints), ignoreStderr: true})
  await c.open()
  await c.run('ubertopo.complex.box')
  assert.equal(await c.get('complexes.length'), 1)
  await c.close()
  const log = readFileSync(c.log, 'utf8')
  assert.ok(log.includes('JSxxx') && log.includes('NATIVEyyy'))
  assert.ok(log.length > 8e6)
})

test('a worker that cannot start ends the session, with an error for each request', async () => {
  const file = join(out, 'no_start.cjs')
  writeFileSync(file, 'if (process.send) process.exit(5)')
  const c = new Client({env: {NODE_OPTIONS: `--require "${file.replaceAll('\\', '/')}"`}})
  for (const r of await Promise.all([c.request('info'), c.request('info')])) {
    assert.equal(r.error?.code, -32001)
    assert.match(r.error!.message, /can't start: exit code 5\. The session is over/)
  }
  assert.equal(await c.ended, 1)
  c.checkClean()
})
