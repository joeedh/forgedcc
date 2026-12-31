/** C++ plugins as tools: what differs from the headless mode, which headless/plugins.ts tests. */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import {gone, type Any} from '../headless/client.ts'
import {during, holding, pause} from '../headless/hold.ts'
import {failsLate, fin, highFin, MAKE_FIN} from '../plugins/nodes.ts'
import {crash, slow, small} from '../plugins/sources.ts'
import {compilerOf, expected, noCompiler, pluginTest} from '../plugins/support.ts'
import {spoils, textOf, Tools, type ToolsOptions} from './client.ts'

/** The plugin tools name no document. */
async function plugin(t: Tools, name: string, args: Any = {}): Promise<Any> {
  const r = await t.raw(name, args)
  assert.ok(!r.isError, textOf(r))
  return JSON.parse(textOf(r))
}
async function opened(options?: ToolsOptions) {
  const t = await Tools.start(options)
  await t.open()
  return t
}
const ids = async (t: Tools) => (await plugin(t, 'plugin_list')).map((p: Any) => p.id)
const twice = async (t: Tools, id: string, x: number) => (await t.call('command_run', {id: `${id}.twice`, inputs: {x}})).y
const slowCode = () => small('slow', {before: `/* ${Date.now()} */${slow(80)}`})

test('plugin_info says whether plugins work here, and where they do not, plugin_load gives the same reason', async () => {
  const t = await Tools.start()
  const info = await plugin(t, 'plugin_info')
  assert.equal(info.supported, expected, info.reason)
  if (expected) {
    assert.match(info.example, /topic "plugins" of guide/)
  } else {
    const r = await t.raw('plugin_load', {code: small('a')})
    assert.equal(r.isError, true)
    assert.ok(textOf(r).startsWith(info.reason))
    assert.match(textOf(r), /"Unsupported"/)
  }
  await t.close()
})

pluginTest('a plugin as tools: a mistake, its correction, running it, and removing it', async () => {
  const t = await opened()
  const wrong = await t.raw('plugin_load', {code: small('a', {exec: 'return nothing;'})})
  assert.equal(wrong.isError, true)
  assert.match(textOf(wrong), /^the plugin was not built: .*plugin\.cc:\d+:\d+: .*nothing.*\n\{"status":"CompileFailed",.*"source":"return nothing;"/)
  const loaded = await plugin(t, 'plugin_load', {code: small('a')})
  assert.deepEqual(loaded.commands.map((c: Any) => c.id), ['a.twice'])
  assert.equal(await twice(t, 'a', 21), 42)
  assert.deepEqual(await ids(t), ['a'])
  assert.deepEqual(await plugin(t, 'plugin_remove', {id: 'a'}), {id: 'a', commands: ['a.twice'], nodes: []})
  await t.fails('command_run', {id: 'a.twice'}, /a\.twice/)
  await t.close()
})

pluginTest('a plugin with a node: what the tools say of it, and the way out when it crashes in every call', async () => {
  const t = await opened()
  const [node] = (await plugin(t, 'plugin_load', {code: highFin})).nodes
  assert.deepEqual([node.type, node.inputs.map((i: Any) => i.name)], ['proc.plugin.mytools.fin', ['span', 'height', 'width']])
  assert.deepEqual((await plugin(t, 'plugin_list')).map((p: Any) => p.nodes), [[node.type]])
  const path = (await t.call('script_run', {code: MAKE_FIN})).result
  const shown = async () => (await t.call('document_summary', {list: 'objects'})).objects.items[0].bounds?.max.map((x: number) => Number(x.toFixed(3)))
  assert.deepEqual(await shown(), [4, 0.3, 5])
  await t.call('path_set', {path: `${path}.inputs.span`, value: 950})
  const wayOut = 'If it ended the process, .*such as document_summary or a render\\. First load a corrected plugin with plugin_load, or remove it with plugin_remove'
  for (let i = 0; i < 2; i++) await t.fails('document_summary', {}, new RegExp(wayOut))
  await t.fails('document_summary', {}, new RegExp(`ended 3 times.*It was started again.*${wayOut}`))
  await plugin(t, 'plugin_load', {code: fin})
  assert.deepEqual(await shown(), [950, 0.3, 2.5])
  assert.deepEqual(await plugin(t, 'plugin_remove', {id: 'mytools'}), {id: 'mytools', commands: [], nodes: [node.type]})
  assert.equal(await shown(), undefined)
  await t.close()
})

pluginTest('a cancelled call ends the compiler, and the next call runs; so does a client that goes away', async () => {
  const t = await opened()
  const cancel = new AbortController()
  const loading = assert.rejects(t.raw('plugin_load', {code: slowCode()}, cancel.signal))
  const first = await compilerOf(t.pid)
  cancel.abort()
  await loading
  assert.equal(await t.get('scene.name'), 'Scene', 'there is nothing to say')
  await gone(first)
  await noCompiler(t.pid)
  assert.deepEqual(await ids(t), [])

  const lost = assert.rejects(t.raw('plugin_load', {code: slowCode()}))
  const second = await compilerOf(t.pid)
  const {pid} = t
  await t.close()
  await lost
  await gone(second)
  await gone(pid)
})

pluginTest('a call that is cancelled after the compiler finishes all the same, and the next call is told', async () => {
  const t = await opened({env: holding()})
  const cancelled = (name: string, args: Any) => {
    const c = new AbortController()
    return during(
      () => assert.rejects(t.raw(name, args, c.signal)),
      async () => {
        c.abort()
        await pause(50)
      }
    )
  }
  await cancelled('plugin_load', {code: small('a')})
  /* The notice holds for whatever document is open. */
  await t.open()
  await t.fails('path_get', {path: 'scene.name'}, /plugin_load, was cancelled while it ran, but finished all the same: the plugin a is loaded\./)
  assert.equal(await twice(t, 'a', 1), 2)
  await cancelled('plugin_remove', {id: 'a'})
  await t.fails('path_get', {path: 'scene.name'}, /plugin_remove, was cancelled while it ran, but finished all the same: the plugin a is removed\./)
  assert.deepEqual(await ids(t), [])

  /* One that fails and takes the loaded version with it. */
  await plugin(t, 'plugin_load', {code: small('a')})
  await cancelled('plugin_load', {code: failsLate('a')})
  await t.fails('path_get', {path: 'scene.name'}, /plugin_load, was cancelled while it ran, and failed: .*no plugin a is loaded now\./)
  assert.deepEqual(await ids(t), [])
  await t.close()
})

pluginTest('the plugins outlive a process that is given up, and are in the one that takes its place', async () => {
  const t = await opened()
  await plugin(t, 'plugin_load', {code: small('a', {exec: `if (x < 0) { ${crash} }`})})
  await plugin(t, 'plugin_load', {code: small('b')})
  const die = {id: 'a.twice', inputs: {x: -1}}
  for (let i = 0; i < 2; i++) await t.fails('command_run', die, /Loaded again, as before this request: the plugins a, b\./)
  await t.fails('command_run', die, /ended 3 times without a successful request between.*It was started again/)
  assert.deepEqual(await ids(t), ['a', 'b'])
  assert.deepEqual([await twice(t, 'a', 1), await twice(t, 'b', 2)], [2, 4])
  assert.equal(t.workerPids().length, 4)
  await t.close()
})

pluginTest('they are kept as well when the document can not be opened again', async () => {
  const t = await opened({env: spoils()})
  await plugin(t, 'plugin_load', {code: small('a', {exec: `if (x < 0) { ${crash} }`})})
  await t.fails('command_run', {id: 'a.twice', inputs: {x: -1}}, /could not be opened again.*no document is open now\./)
  assert.deepEqual(await ids(t), ['a'])
  await t.open()
  assert.equal(await twice(t, 'a', 1), 2)
  await t.close()
})
