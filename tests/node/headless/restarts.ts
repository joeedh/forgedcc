/** Checkpoints, workers that die during a request and between two, and the time limit. */
import assert from 'node:assert/strict'
import {rmSync} from 'node:fs'
import {join} from 'node:path'
import {after, before, describe, test} from 'node:test'

import {DocumentClient, gone, inWorker, out, type Any, type Response} from './client.ts'

const abort = 'process.abort()'
/** Ends the worker soon after the script's answer. */
const abortLater = 'setTimeout(() => process.abort(), 1)'

/** Checks the error that says that the worker was started again. */
function restarted(r: Response, status: 'Ended' | 'NotRun', message: RegExp) {
  assert.deepEqual([r.error?.code, r.error?.data?.status], [-32002, status], JSON.stringify(r))
  assert.match(r.error!.message, message)
}

describe('restarts', () => {
  let c: DocumentClient
  before(() => {
    c = new DocumentClient()
  })
  after(() => c.close())
  const fresh = () => c.open('document.new', {discard: true})
  const ask = (method: string, params: Any = {}) => c.request(method, {document: c.document, ...params})
  const info = async () => (await c.call('info')).document

  test('an abort during a request: the document, its scene, id and file are back, and queued requests run on it', async () => {
    await fresh()
    await c.run('ubertopo.complex.box', {name: 'First'})
    await c.script('cdcc.setScene(ctx, cdcc.newScene(ctx, "Two"))')
    const path = join(out, 'restarts.forge')
    await c.about('document.save', {path})
    const {object} = await c.run('ubertopo.complex.box', {name: 'Second'})
    const pid = c.workerPid()
    const [died, scene, made, count] = await Promise.all([
      ask('script.run', {code: `forgedcc.box(ctx, [1, 1, 1], {name: "Lost"}); ${abort}`}),
      c.get('scene.name'), c.run('ubertopo.complex.box', {name: 'Third'}), c.get('complexes.length'),
    ])
    restarted(died, 'Ended', new RegExp(`ended during this request \\(.+\\)\\. The document ${c.document} is back at its state after the last successful request, and its undo history is gone`))
    assert.equal(scene, 'Two')
    assert.ok(made.object.ref)
    assert.equal(count, 3)
    assert.deepEqual(await info(), {document: c.document, path, unsaved: true})
    assert.deepEqual(await c.get('scene.objects["Second"]'), object, 'the same ref')
    assert.equal(await c.get('scene.objects.length'), 2)
    /* Only what ran since can be undone. */
    assert.deepEqual(await c.about('undo'), {canUndo: false, canRedo: true})
    assert.equal(await c.get('complexes.length'), 2)
    await gone(pid)
    rmSync(path)
  })

  test('an abort between two requests: the next one about the document says so and is not run', async () => {
    await fresh()
    await c.run('ubertopo.complex.box', {name: 'Kept'})
    const pid = c.workerPid()
    await c.script(`${abortLater}; forgedcc.box(ctx, [1, 1, 1], {name: "Also"})`)
    await gone(pid)
    const said = (await c.call('info')).restarted
    assert.match(said, /ended after an earlier answer \(.+\).*undo history is gone.*This request was not run/)
    const r = await ask('command.run', {id: 'core.object.delete', inputs: {objects: [{path: 'scene.objects[0]'}]}})
    restarted(r, 'NotRun', /ended after an earlier answer/)
    assert.equal(r.error!.message, said)
    assert.equal((await c.call('info')).restarted, undefined, 'said once')
    assert.equal(await c.get('complexes.length'), 2)
  })

  test('requests sent before the worker is found dead are not blamed for it', async () => {
    await fresh()
    const [ok, first, second] = await Promise.all([
      ask('script.run', {code: 'Promise.reject(new Error("too late")); return 1'}), ask('path.get', {path: 'scene.name'}), ask('path.get', {path: 'scene.name'}),
    ])
    assert.equal(ok.result.result, 1)
    restarted(first, 'NotRun', /a promise was rejected and nothing handled it, from line 1, column 16 of a script: Error: too late/)
    assert.equal(second.result, 'Scene')
  })

  test('a request without an id that ends the worker: the next one says so', async () => {
    await fresh()
    const params = {document: c.document, code: 'process.exit(7)'}
    c.write(JSON.stringify({jsonrpc: '2.0', method: 'script.run', params}) + '\n')
    restarted(await ask('path.get', {path: 'scene.name'}), 'NotRun', /during an earlier request without an id, script\.run \(exit code 7\)/)
    assert.equal(await c.get('scene.name'), 'Scene')
  })

  test('what was saved is still saved after a restart, and an edit still is not', async () => {
    await fresh()
    const path = join(out, 'saved.forge')
    for (const name of ['A', 'B']) await c.run('ubertopo.complex.box', {name})
    /* After this a save differs from one of the same document loaded again. */
    await c.run('core.object.delete', {objects: [{path: 'scene.objects["A"]'}]})
    await c.about('document.save', {path})
    restarted(await ask('script.run', {code: abort}), 'Ended', /./)
    assert.deepEqual(await info(), {document: c.document, path, unsaved: false})
    await c.set('scene.objects["B"].transform.location', [1, 2, 3])
    restarted(await ask('script.run', {code: abort}), 'Ended', /./)
    assert.deepEqual(await info(), {document: c.document, path, unsaved: true})
    assert.deepEqual(await c.get('scene.objects["B"].transform.location'), [1, 2, 3])
    await c.about('document.save')
    assert.equal((await info()).unsaved, false)
    rmSync(path)
  })

  test('undo and a new document are in the checkpoint too', async () => {
    await fresh()
    await c.run('ubertopo.complex.box')
    await c.about('undo')
    restarted(await ask('script.run', {code: abort}), 'Ended', /./)
    assert.equal(await c.get('complexes.length'), 0)
    await c.run('ubertopo.complex.box')
    await fresh()
    restarted(await ask('script.run', {code: abort}), 'Ended', new RegExp(c.document))
    assert.equal(await c.get('complexes.length'), 0)
  })

  test('without a document a restart changes nothing for the client', async () => {
    const other = new DocumentClient()
    await other.call('info')
    const pid = other.workerPid()
    process.kill(pid, 'SIGKILL')
    await gone(pid)
    assert.equal((await other.call('info')).restarted, undefined)
    await other.open()
    assert.equal(await other.get('scene.name'), 'Scene')
    await other.close()
  })
})

test('three deaths in a row end the session; a successful request between them starts the count again', async () => {
  const c = new DocumentClient()
  await c.open()
  await c.run('ubertopo.complex.box')
  const die = () => c.request('script.run', {document: c.document, code: 'process.exit(4)'})
  restarted(await die(), 'Ended', /./)
  restarted(await die(), 'Ended', /./)
  assert.equal(await c.get('complexes.length'), 1)
  const [first, second, third, queued] = await Promise.all([die(), die(), die(), c.request('info')])
  restarted(first, 'Ended', /./)
  restarted(second, 'Ended', /./)
  for (const r of [third, queued]) {
    assert.equal(r.error?.code, -32001)
    assert.match(r.error!.message, /ended during this request \(exit code 4\)\. It ended 3 times without a successful request between\. The session is over/)
  }
  assert.equal(await c.ended, 1)
  c.checkClean()
  assert.match(c.stderr, /The session is over[^]*the unsaved changes of a document that was never saved are lost/)
  for (const pid of c.workerPids()) await gone(pid)
})

test('a worker that dies before the checkpoint after an answer: the next request is told what is lost', async () => {
  const dies = `if (text.includes('ubertopo.complex.prism')) {
    const answer = process.send
    process.send = function (m, ...rest) {
      const sent = answer.call(this, m, ...rest)
      if (m.type === 'answer') process.abort()
      return sent
    }
  }`
  const c = new DocumentClient({env: inWorker('no_checkpoint', '', dies)})
  await c.open()
  await c.run('ubertopo.complex.box')
  await c.run('ubertopo.complex.prism')
  const r = await c.request('path.get', {document: c.document, path: 'complexes.length'})
  restarted(r, 'NotRun', /is back at its state before the last request, command\.run, and its undo history is gone/)
  assert.equal(await c.get('complexes.length'), 1)
  await c.close()
})

/** Ends the first worker that answers @p method, after the answer and before its checkpoint. */
function diesOnceAfter(method: string): Record<string, string> {
  const marker = join(out, `dies_after_${method}`).replaceAll('\\', '/')
  rmSync(marker, {force: true})
  const dies = `if (text.includes('"method":"${method}"') && !require('node:fs').existsSync('${marker}')) {
    require('node:fs').writeFileSync('${marker}', '')
    const answer = process.send
    process.send = function (m, ...rest) {
      const sent = answer.call(this, m, ...rest)
      if (m.type === 'answer') process.abort()
      return sent
    }
  }`
  return inWorker(`dies_after_${method}`, '', dies)
}

test('with no document open, a worker that dies before the checkpoint after info: nothing is said', async () => {
  const c = new DocumentClient({env: diesOnceAfter('info')})
  await c.call('info')
  const pid = c.workerPid()
  await gone(pid)
  assert.equal((await c.call('info')).restarted, undefined)
  assert.notEqual(c.workerPid(), pid)
  await c.close()
})

test('with no document open, a worker that dies before the checkpoint after document.new: the next request is told', async () => {
  const c = new DocumentClient({env: diesOnceAfter('document.new')})
  const made = await c.request('document.new')
  assert.ok(made.result?.document, JSON.stringify(made))
  await gone(c.workerPid())
  assert.match((await c.call('info')).restarted, /What document\.new did is lost\. No document is open\./)
  await c.close()
})

test('a checkpoint that cannot be loaded ends the session', async () => {
  const c = new DocumentClient({env: inWorker('spoils', '', "if (m.type === 'restore') m.document.bytes.fill(0)")})
  await c.open()
  const r = await c.request('script.run', {document: c.document, code: abort})
  assert.equal(r.error?.code, -32001)
  assert.match(r.error!.message, /and the document could not be opened again: .+\. The session is over/)
  assert.equal(await c.ended, 1)
  c.checkClean()
})

test('the time limit ends a script that never returns, counts only the request itself, and holds between requests', async () => {
  const c = new DocumentClient({args: ['--time-limit', '1']})
  await c.open()
  assert.equal((await c.call('info')).timeLimit, 1)
  await c.run('ubertopo.complex.box')
  const start = performance.now()
  const never = await c.request('script.run', {document: c.document, code: 'forgedcc.box(ctx, [1, 1, 1]); for (;;) {}'})
  assert.ok(performance.now() - start >= 1000)
  restarted(never, 'Ended', /ended during this request \(it was stopped after the time limit of 1 s\)/)
  /* A line that takes longer than the limit to arrive. */
  const line = JSON.stringify({jsonrpc: '2.0', id: 'slow', method: 'path.get', params: {document: c.document, path: 'complexes.length'}})
  const slow = c.answer('slow')
  c.write(line.slice(0, 40))
  await new Promise((done) => setTimeout(done, 1200))
  c.write(line.slice(40) + '\n')
  assert.equal((await slow).result, 1)
  /* What a script left running may never return either. */
  await c.script('setTimeout(() => { for (;;) {} }, 0)')
  await new Promise((done) => setTimeout(done, 50))
  restarted(await c.request('path.get', {document: c.document, path: 'scene.name'}), 'NotRun', /after an earlier answer \(it was stopped after the time limit/)
  assert.equal(await c.get('complexes.length'), 1)
  await c.close()
  for (const pid of c.workerPids()) await gone(pid)
})

test('a session that ends while its worker is dead ends well', async () => {
  const c = new DocumentClient()
  await c.open()
  await c.run('ubertopo.complex.box')
  const pid = c.workerPid()
  await c.script(abortLater)
  await gone(pid)
  await c.close()
  assert.match(c.stderr, /the unsaved changes of a document that was never saved are lost/)
  assert.equal(c.workerPids().length, 1)
})
