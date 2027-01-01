/**
 * What the viewer asks for after a crash of forgedcc's process (apps/viewer/shown.mjs), with the viewer's own client of the headless
 * mode in place of its window.
 */
import assert from 'node:assert/strict'
import {join} from 'node:path'
import {test} from 'node:test'
import {pathToFileURL} from 'node:url'

import {Client, StreamableHTTPClientTransport} from '@modelcontextprotocol/client'

import {out, type Any} from '../headless/client.ts'
import {fin, highFin, MAKE_FIN} from '../plugins/nodes.ts'
import {crash, small} from '../plugins/sources.ts'
import {pluginTest} from '../plugins/support.ts'

const token = 'test-token-0123456789-0123456789'
/* A name that the bundler doesn't follow: the viewer's files are run as they are. */
const viewer = (file: string): Promise<Any> => import(pathToFileURL(join(process.env.FORGEDCC_ROOT as string, 'apps/viewer', file)).href)

test('the viewer waits after a crash with nodes from plugins, until a plugin changes or a person asks', async () => {
  const {mayAsk, waitingAfter, whyWaiting} = await viewer('shown.mjs')
  const nodes = ['proc.plugin.mytools.fin']
  assert.equal(waitingAfter(null, 'crashed', {nodes: []}), null, 'without such nodes it goes on as before')
  assert.equal(waitingAfter(nodes, 'crashed', {nodes: []}), null, 'the plugin was not loaded again')
  assert.deepEqual(waitingAfter(null, 'crashed', {nodes}), nodes)
  assert.equal(waitingAfter(nodes, 'plugins'), null)
  for (const method of ['changed', 'shot', 'listening', 'failed']) {
    assert.equal(waitingAfter(nodes, method, {}), nodes)
    assert.equal(waitingAfter(null, method, {}), null)
  }
  assert.deepEqual([mayAsk(null, false), mayAsk(null, true), mayAsk(nodes, false), mayAsk(nodes, true)], [true, true, false, true])
  assert.match(whyWaiting(nodes), /proc\.plugin\.mytools\.fin.*waits until the model loads or removes a plugin.*Reload/s)
})

pluginTest('the viewer with a model whose node crashes: it asks once, says why it waits, and goes on after the correction', async () => {
  const [{Headless}, {Shown}] = [await viewer('headless.mjs'), await viewer('shown.mjs')]
  /* Ask for WARP, because the viewer uses the graphics card by default. */
  process.env.FORGEDCC_ADAPTER ??= 'warp'
  const notices: [string, Any][] = []
  let listening = (_url: string) => {}
  const url = new Promise<string>((done) => (listening = done))
  const headless = new Headless({port: 0, token}, (method: string, params: Any) => {
    shown.notice(method, params)
    if (method === 'listening') listening(params.url)
    else notices.push([method, params])
  }, ['--bundles', join(out, 'bundles'), '--log', join(out, 'mcp-viewer.log')])
  const asked: string[] = []
  const shown: Any = new Shown({call: (method: string, params: Any) => (asked.push(method), headless.call(method, params))}, {discard: false})
  /** Waits for a viewer request and returns its answer along with the methods it called on forgedcc. */
  const ask = async (answer: Promise<Any>) => {
    const {result, ...rest} = await answer
    return {result, ...rest, asked: asked.splice(0)}
  }
  headless.start()
  try {
    const client = new Client({name: 'test', version: '1'})
    await client.connect(new StreamableHTTPClientTransport(new URL(await url), {requestInit: {headers: {authorization: `Bearer ${token}`}}}))
    const raw = async (name: string, args: Any = {}) => (await client.callTool({name, arguments: args}, {timeout: 120_000})) as Any
    const call = async (name: string, args: Any = {}) => {
      const r = await raw(name, args)
      assert.ok(!r.isError, r.content[0].text)
      return JSON.parse(r.content[0].text)
    }
    const {document} = await call('document_new')
    await call('plugin_load', {code: highFin})
    assert.deepEqual(notices.map(([method]) => method), ['changed', 'plugins', 'changed'])
    const node = (await call('script_run', {document, code: MAKE_FIN})).result
    assert.equal((await ask(shown.current(false))).result.objects[0].name, 'Fin')

    /* Setting the value runs no graph. The viewer's request does, and ends the process. */
    await call('path_set', {document, path: `${node}.inputs.span`, value: 950})
    notices.length = 0
    const first = await ask(shown.current(false))
    assert.deepEqual(first.asked, ['info', 'document.summary'])
    assert.match(first.waits, /proc\.plugin\.mytools\.fin/)
    assert.deepEqual(notices, [['crashed', {nodes: ['proc.plugin.mytools.fin']}]])
    for (const request of [shown.current(false), shown.render({size: 64}), shown.current(false)]) {
      const {waits, asked: none} = await ask(request)
      assert.deepEqual([waits, none], [first.waits, []])
    }
    /* A person may try, and it still crashes. */
    const reloaded = await ask(shown.current(true))
    assert.deepEqual([reloaded.waits, reloaded.asked], [first.waits, ['info', 'document.summary']])
    assert.deepEqual((await ask(shown.render({size: 64}))).asked, [])

    await call('plugin_load', {code: fin})
    assert.deepEqual(notices.slice(-2).map(([method]) => method), ['plugins', 'changed'])
    assert.equal(shown.waits, false)
    const {result} = await ask(shown.current(false))
    assert.equal(result.objects[0].bounds.max[0], 950)
    assert.match((await raw('document_summary', {document})).content[0].text, /ended during the viewer's, document_summary/)

    /* A crash with no nodes from plugins: the viewer asks as before. */
    await call('plugin_remove', {id: 'mytools'})
    await call('plugin_load', {code: small('a', {exec: `if (x < 0) { ${crash} }`})})
    assert.ok((await raw('command_run', {document, id: 'a.twice', inputs: {x: -1}})).isError)
    assert.deepEqual(notices.slice(-2), [['crashed', {nodes: []}], ['changed', undefined]])
    assert.equal((await ask(shown.current(false))).result.objects[0].name, 'Fin')
    await client.close()
  } finally {
    await headless.close()
  }
})
