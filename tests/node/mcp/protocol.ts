/** Starting, speaking and ending, seen from the pipes: what a client that isn't the SDK's finds. */
import assert from 'node:assert/strict'
import {spawnSync} from 'node:child_process'
import {existsSync, readdirSync, rmSync} from 'node:fs'
import {join} from 'node:path'
import {test} from 'node:test'

import {alive, addon, Client, gone, launcher, out, type Any} from '../headless/client.ts'
import {eras, Tools} from './client.ts'

test('--prepare bundles, says so on stderr and ends; the next start has nothing to do', () => {
  /* The folder of all servers here, so this test comes first. */
  const folder = join(out, 'bundles')
  rmSync(folder, {recursive: true, force: true})
  const prepare = () => spawnSync(process.execPath, [launcher, '--prepare', '--addon', addon, '--bundles', folder], {encoding: 'utf8'})
  const first = prepare()
  assert.deepEqual([first.status, first.stdout], [0, ''], first.stderr)
  assert.match(first.stderr, /bundling.*\n.*ready to start/)
  const [bundle, ...others] = readdirSync(folder)
  assert.deepEqual(others, [])
  assert.deepEqual(readdirSync(join(folder, bundle)).sort(), ['front.mjs', 'mcp.mjs', 'script-api.json', 'worker.mjs'])
  assert.doesNotMatch(prepare().stderr, /bundling/)
  assert.deepEqual(readdirSync(folder), [bundle])
})

const envelope = {
  _meta: {
    'io.modelcontextprotocol/protocolVersion': '2026-07-28',
    'io.modelcontextprotocol/clientInfo': {name: 'test', version: '1'},
    'io.modelcontextprotocol/clientCapabilities': {},
  },
}
const hello = {protocolVersion: '2025-06-18', capabilities: {}, clientInfo: {name: 'test', version: '1'}}
const mcp = (env?: Record<string, string>) => new Client({args: ['--mcp'], env})
const notify = (c: Client, method: string) => c.write(JSON.stringify({jsonrpc: '2.0', method}) + '\n')
const tool = (c: Client, name: string, args: Any = {}) => c.request('tools/call', {name, arguments: args})

test('a client that only asks server/discover, or nothing at all, starts no process of forgedcc', async () => {
  const [asks, silent] = [mcp(), mcp()]
  const found = await asks.call('server/discover', envelope)
  assert.ok(found.supportedVersions.includes('2026-07-28'), JSON.stringify(found))
  await Promise.all([asks.close(), silent.close()])
  for (const c of [asks, silent]) assert.ok(!existsSync(c.log))
})

test('server/discover and then initialize on one connection: the old protocol goes on, and stdout has only messages', async () => {
  const c = mcp()
  await c.request('server/discover', envelope)
  const about = await c.call('initialize', hello)
  assert.equal(about.protocolVersion, '2025-06-18')
  assert.match(about.instructions, /document_new/)
  notify(c, 'notifications/initialized')
  const {tools} = await c.call('tools/list')
  assert.ok(tools.length > 10)
  const info = await tool(c, 'info')
  assert.equal(JSON.parse(info.result.content[0].text).document, null)
  const pid = c.workerPid()
  assert.ok(alive(pid))
  await c.close()
  assert.ok(!alive(pid))
  assert.equal(c.workerPids().length, 1)
})

test('a line that is no message, and a method that is not there, stop nothing', async () => {
  const c = mcp()
  await c.call('initialize', hello)
  notify(c, 'notifications/initialized')
  c.write('what is this\n')
  assert.equal((await c.request('prompts/list')).error?.code, -32601)
  assert.equal((await c.request('ping')).error, undefined)
  await c.close()
})

test('closing stdin during a script that never ends leaves no process, soon enough for clients that then kill', async () => {
  /* A client gives it 2 s. A busy machine can stall longer than that by itself, but not every time. */
  const took: number[] = []
  while (took.length < 3 && !(took.at(-1)! < 2000)) took.push(await closeDuringScript())
  assert.ok(took.at(-1)! < 2000, `closing took ${took.map((ms) => ms.toFixed()).join(', ')} ms`)
})

/** Closes stdin while a script runs that never ends, and gives the milliseconds until the server has ended. */
async function closeDuringScript(): Promise<number> {
  const c = mcp()
  await c.call('initialize', hello)
  notify(c, 'notifications/initialized')
  const made = await tool(c, 'document_new')
  const {document} = JSON.parse(made.result.content[0].text)
  const pid = c.workerPid()
  void tool(c, 'script_run', {document, code: 'for (;;) {}'}).catch(() => {})
  await tool(c, 'none').catch(() => {})
  await new Promise((done) => setTimeout(done, 300))
  const start = performance.now()
  await c.close()
  const took = performance.now() - start
  await gone(pid)
  assert.equal(c.workerPids().length, 1, 'no other was started')
  return took
}

for (const [version, mode] of [...eras, ['2026-07-28', 'auto']] as const) {
  test(`the SDK's client connects as ${JSON.stringify(mode)}, calls a tool, and leaves no process`, async () => {
    const t = await Tools.start({mode})
    assert.equal(t.client.getNegotiatedProtocolVersion(), version)
    assert.equal(t.client.getServerVersion()?.name, 'forgedcc')
    assert.match(t.client.getInstructions()!, /catalog/)
    assert.equal((await t.client.listTools()).tools.length, 21)
    assert.deepEqual(t.workerPids(), [], 'nothing needed it yet')
    await t.open()
    const pids = [t.pid, ...t.workerPids()]
    assert.equal(pids.length, 2)
    await t.close()
    for (const pid of pids) await gone(pid)
  })
}
