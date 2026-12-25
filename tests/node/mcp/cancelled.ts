/** Calls that are cancelled while they run, and what the next call is told. */
import assert from 'node:assert/strict'
import {existsSync, mkdirSync, rmSync, writeFileSync} from 'node:fs'
import {join} from 'node:path'
import {after, before, describe, test} from 'node:test'

import {gone, inWorker, out, type Any} from '../headless/client.ts'
import {eras, textOf, Tools} from './client.ts'

const folder = join(out, 'cancelled')
rmSync(folder, {recursive: true, force: true})
mkdirSync(folder, {recursive: true})

/* While the first file is there, a request waits after it began. The second says that one does. */
const [hold, held] = [join(folder, 'hold'), join(folder, 'held')]
const waits = `const fs = require('node:fs')
  const [hold, held] = ${JSON.stringify([hold, held])}
  if (fs.existsSync(hold)) {
    fs.writeFileSync(held, '')
    for (const end = Date.now() + 20000; fs.existsSync(hold) && Date.now() < end; );
    fs.rmSync(held, {force: true})
  }`
const holding = () => inWorker('holds', waits)
const pause = (ms: number) => new Promise((done) => setTimeout(done, ms))

/** Lets a call begin, runs @p meanwhile, and lets the call finish. */
async function during(call: () => Promise<unknown>, meanwhile: () => unknown) {
  writeFileSync(hold, '')
  try {
    const running = call()
    for (let i = 0; !existsSync(held); i++) {
      assert.ok(i < 1000, 'the call never began')
      await pause(10)
    }
    await meanwhile()
    rmSync(hold)
    await running
    /* A cancelled call is over for the client before the process goes on. The next one must not take this file for its own. */
    for (let i = 0; existsSync(held) && i < 1000; i++) await pause(10)
  } finally {
    rmSync(hold, {force: true})
  }
}

/** Makes a call, and cancels it once it runs. */
function cancel(t: Tools, name: string, args: Any = {}) {
  const c = new AbortController()
  return during(
    () => assert.rejects(t.about(name, args, c.signal)),
    async () => {
      c.abort()
      /* Until the server has heard of it. */
      await pause(50)
    }
  )
}

const box = {id: 'ubertopo.complex.box'}
const location = 'scene.objects[0].transform.location'
const cancelled = 'was cancelled while it ran, but finished all the same'
const notRun = 'This request was not run: send it again if it still fits\\.'

describe('cancelling a call that runs', () => {
  let t: Tools
  const count = () => t.get('complexes.length')
  /** The next call is refused with a notice, once. */
  const told = async (text: string) => {
    const r = await t.fails('path_get', {path: 'scene.name'}, new RegExp(`^${text} ${notRun}\\n\\{"status":"NotRun"\\}$`))
    assert.equal(await t.get('scene.name'), 'Scene', 'said once')
    return r
  }
  before(async () => {
    t = await Tools.start({env: holding()})
  })
  after(() => t.close())

  test('a command, a value and a script: they stay, and undo takes them back', async () => {
    await t.open()
    const done = (what: string) => `An earlier request, ${what}, ${cancelled}, as one undo step\\. undo takes it back\\.`
    await cancel(t, 'command_run', box)
    const {notice} = JSON.parse(textOf(await t.raw('info')))
    assert.match(notice, /command_run of ubertopo\.complex\.box, was cancelled/)
    await told(done('command_run of ubertopo\\.complex\\.box'))
    assert.equal(await count(), 1)

    await cancel(t, 'path_set', {path: location, value: [1, 2, 3]})
    await told(done('path_set of scene\\.objects\\[0\\]\\.transform\\.location'))
    assert.deepEqual(await t.get(location), [1, 2, 3])
    await t.call('undo')
    assert.deepEqual(await t.get(location), [0, 0, 0])

    await cancel(t, 'script_run', {code: 'forgedcc.box(ctx, [1, 1, 1]); forgedcc.box(ctx, [1, 1, 1])'})
    await told(done('script_run'))
    assert.equal(await count(), 3)
    await t.call('undo')
    assert.equal(await count(), 1)
  })

  test('undo and redo, and a change that undo does not take back', async () => {
    await t.open({discard: true})
    await t.call('command_run', box)
    await cancel(t, 'undo')
    await told(`An earlier request, undo, ${cancelled}: it took back one step\\. redo does that step again\\.`)
    assert.equal(await count(), 0)
    await cancel(t, 'redo')
    await told(`An earlier request, redo, ${cancelled}: it did one step again\\. undo takes it back\\.`)
    assert.equal(await count(), 1)
    await cancel(t, 'script_run', {code: 'cdcc.setScene(ctx, undefined)'})
    await t.fails('undo', {}, new RegExp(`script_run, ${cancelled}\\. It changed the document in a way that undo doesn't take back\\.`))
    assert.equal(await count(), 1)
  })

  test('a new document and an opened one: the notice has the id, whichever id the next call names', async () => {
    await t.open({discard: true})
    const old = t.document
    const path = join(folder, 'opened.forge')
    await t.call('document_save', {path})
    await cancelRaw('document_new', {discard: true})
    const made = await t.fails('path_get', {path: 'scene.name'}, new RegExp(`document_new, ${cancelled}: a new document, doc-\\w+, is open now\\.`))
    t.document = /doc-\w+/.exec(made)![0]
    assert.notEqual(t.document, old)
    assert.equal(await t.get('scene.name'), 'Scene')
    await cancelRaw('document_open', {path})
    const opened = await t.fails('path_get', {path: 'scene.name'}, /: the document doc-\w+, from .*opened\.forge, is open now\./)
    t.document = /doc-\w+/.exec(opened)![0]
    assert.equal(await t.get('scene.name'), 'Scene')
    /* Trying again instead leaves nothing to tell. */
    await cancelRaw('document_open', {path})
    t.document = JSON.parse(textOf(await t.raw('document_open', {path}))).document
    assert.equal(await t.get('scene.name'), 'Scene')
  })

  /** As `cancel`, for a tool that takes no document. */
  function cancelRaw(name: string, args: Any) {
    const c = new AbortController()
    return during(() => assert.rejects(t.raw(name, args, c.signal)), async () => (c.abort(), pause(50)))
  }

  test('files that were written are named, also if another document was opened since', async () => {
    await t.open({discard: true})
    await t.call('command_run', box)
    const [path, png] = [join(folder, 'saved.forge'), join(folder, 'drawn.png')]
    await cancel(t, 'render_to_file', {path: png, size: 64})
    assert.ok((await told(`An earlier request, render_to_file, ${cancelled}: it wrote .*drawn\\.png\\.`)).includes(png))
    await cancel(t, 'document_save', {path})
    await cancelRaw('document_new', {})
    const both = await t.fails('path_get', {path: 'scene.name'}, /document_save.*saved\.forge\.\n.*document_new.*is open now\.\nThis request was not run/)
    assert.ok(both.includes(path) && existsSync(path) && existsSync(png))
  })

  test('calls that only read, that were refused or that changed nothing leave no notice', async () => {
    await t.open({discard: true})
    const quiet: [string, Any][] = [
      ['path_get', {path: 'scene.name'}],
      ['render', {size: 64}],
      ['command_run', {id: 'none.such'}],
      ['command_run', {...box, inputs: {sise: 1}}],
      ['script_run', {code: "return cdcc.get(ctx, 'scene.name')"}],
      ['script_run', {code: "forgedcc.box(ctx, [1, 1, 1]); throw new Error('no')"}],
      ['undo', {}],
      ['document_save', {path: join(folder, 'none', 'x.forge')}],
    ]
    for (const [name, args] of quiet) {
      await cancel(t, name, args)
      assert.equal(await t.get('scene.name'), 'Scene', name)
    }
    assert.equal(await count(), 0)
  })

  test('a script that failed and cost the undo history says so', async () => {
    await t.open({discard: true})
    await t.call('command_run', box)
    await cancel(t, 'script_run', {code: "cdcc.setScene(ctx, undefined); throw new Error('no')"})
    await told('An earlier request, script_run, was cancelled while it ran, and failed\\. The document is as it was before it, but its undo history is gone\\.')
    assert.equal(await count(), 1)
  })

  test('a call that ends the process: the next one hears that the undo history is gone', async () => {
    await t.open({discard: true})
    await t.call('command_run', box)
    await cancel(t, 'script_run', {code: 'forgedcc.box(ctx, [1, 1, 1]); process.exit(3)'})
    await told(
      "forgedcc's process ended during script_run, an earlier request that was cancelled while it ran \\(exit code 3\\)\\. " +
        `The document ${t.document} is back at its state after the last successful request, and its undo history is gone\\.`
    )
    assert.equal(await count(), 1)
  })

  test('no notice is lost: not with a refusal that nobody got, and not when the process ends', async () => {
    await t.open({discard: true})
    await cancel(t, 'command_run', box)
    await cancel(t, 'path_get', {path: 'scene.name'})
    /* `info` waits for both and uses up no notice. Without it, the process could end before the command is done. */
    assert.match(JSON.parse(textOf(await t.raw('info'))).notice, /command_run of .*as one undo step/)
    const pid = t.workerPids().at(-1)!
    process.kill(pid, 'SIGKILL')
    await gone(pid)
    const text = await t.fails('undo', {}, /command_run of .*as one undo step\.\nforgedcc's process ended after an earlier answer.*undo history is gone\.\nThis request was not run/)
    assert.doesNotMatch(text, /undo takes it back/, 'it no longer can')
    assert.equal(await count(), 1)
  })
})

for (const [version, mode] of eras) {
  test(`over the protocol of ${version}, closing the connection while a call runs is no cancellation: it is finished`, async () => {
    const t = await Tools.start({mode, env: holding()})
    await t.open()
    const path = join(folder, `closed-${version}.forge`)
    await during(
      () => t.about('document_save', {path}).catch(() => {}),
      () => {
        void t.close()
        return pause(100)
      }
    )
    await gone(t.workerPids()[0])
    assert.ok(existsSync(path))
  })
}
