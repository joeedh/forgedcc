/**
 * The MCP server over HTTP, with a parent process as the viewer is one (mcp/http.ts): the client's calls and the
 * parent's lines work on one document, and only those with the token are taken.
 */
import assert from 'node:assert/strict'
import {spawn} from 'node:child_process'
import {request} from 'node:http'
import {createInterface} from 'node:readline'
import {join} from 'node:path'
import {describe, test} from 'node:test'

import {Client} from '@modelcontextprotocol/client'
import {StreamableHTTPClientTransport} from '@modelcontextprotocol/client'

import {addon, launcher, out, type Any} from '../headless/client.ts'

const token = 'test-token-0123456789-0123456789'

async function start() {
  const child = spawn(
    process.execPath,
    [launcher, '--mcp', '--http', '0', '--addon', addon, '--bundles', join(out, 'bundles'), '--log', join(out, 'mcp-http.log')],
    {env: {...process.env, FORGEDCC_MCP_TOKEN: token}, cwd: out}
  )
  child.stderr.resume()
  const waiting = new Map<number, (m: Any) => void>()
  const notices: string[] = []
  const shots: number[] = []
  let listening = (_url: string) => {}
  const url = new Promise<string>((done) => (listening = done))
  createInterface({input: child.stdout}).on('line', (line) => {
    const m = JSON.parse(line) as Any
    if (m.method === 'listening') listening(m.params.url)
    else if (m.method === 'shot') shots.push(m.params.aspect)
    else if (m.method) notices.push(m.method)
    else waiting.get(m.id)!(m)
  })
  let ids = 0
  const parent = (method: string, params: Any = {}) =>
    new Promise<Any>((done) => {
      waiting.set(++ids, done)
      child.stdin.write(`${JSON.stringify({id: ids, method, params})}\n`)
    })
  const ended = new Promise<number | null>((done) => child.on('close', done))
  return {child, parent, notices, shots, ended, url: await url}
}

/** The status of a request with these headers, which node:http sends as they are. */
const status = (url: string, headers: Record<string, string>) =>
  new Promise<number>((done, failed) => {
    const r = request(url, {method: 'POST', headers}, (res) => {
      res.resume()
      done(res.statusCode!)
    })
    r.on('error', failed)
    r.end('{}')
  })

describe('MCP over HTTP', () => {
  for (const [era, mode] of [['2025-11-25', 'legacy'], ['2026-07-28', {pin: '2026-07-28'}]] as const) {
    test(`a client of ${era} and the parent share a document`, async () => {
      const {child, parent, notices, shots, ended, url} = await start()
      const client = new Client({name: 'test', version: '1'}, {versionNegotiation: {mode}})
      await client.connect(new StreamableHTTPClientTransport(new URL(url), {requestInit: {headers: {authorization: `Bearer ${token}`}}}))
      const raw = async (name: string, args: Any = {}) => (await client.callTool({name, arguments: args}, {timeout: 120_000})) as Any
      const call = async (name: string, args: Any = {}) => {
        const r = await raw(name, args)
        assert.ok(!r.isError, r.content[0].text)
        return JSON.parse(r.content[0].text)
      }

      const {document} = await call('document_new')
      await call('command_run', {document, id: 'ubertopo.complex.box', inputs: {name: 'Box'}})
      assert.deepEqual(notices, ['changed', 'changed'])
      await call('document_summary', {document})
      assert.equal(notices.length, 2, 'reading changes nothing')

      const seen = (await parent('info')).result.document.document
      assert.equal(seen, document)
      const list = await parent('document.summary', {document, list: 'objects'})
      assert.deepEqual(list.result.objects.items.map((o: Any) => o.name), ['Box'])

      /* More than the 4 renders that are kept. */
      const before = await raw('render', {document, size: 64})
      const {id} = JSON.parse(before.content[0].text)
      for (let i = 0; i < 5; i++) {
        const r = await parent('render', {document, size: 64, eye: [3, -3, 2 + i], target: [0, 0, 0]})
        assert.ok(r.result.png && !r.result.id)
      }
      assert.ok(!(await raw('render', {document, compareWith: id})).isError, 'the client keeps its render')

      await call('command_run', {document, id: 'render.camera.newObject', inputs: {location: [0, -9, 1]}})
      await raw('render', {document, views: ['camera'], width: 160, height: 90})
      assert.deepEqual(shots, [160 / 90], "the parent is told the shape of the camera's picture")

      /* Over the SDK's own limit of 4 MB. */
      await call('script_run', {document, code: `return 1 /*${'x'.repeat(5 * 1024 * 1024)}*/`})

      assert.match((await parent('document.save', {document})).error.message, /no method/)
      const saved = join(out, `http-${era}.forge`)
      await call('document_save', {document, path: saved})
      assert.ok((await parent('document.open', {path: saved})).result)
      const refused = await raw('document_summary', {document})
      assert.match(refused.content[0].text, /The person at the viewer opened/)

      await client.close()
      child.stdin.end()
      assert.equal(await ended, 0)
    })
  }

  test('a request without the token, or from a web page, is refused', async () => {
    const {child, ended, url} = await start()
    const authorization = `Bearer ${token}`
    assert.equal(await status(url, {}), 401)
    assert.equal(await status(url, {authorization: 'Bearer wrong'}), 401)
    assert.equal(await status(url, {authorization, origin: 'http://example.com'}), 403)
    assert.equal(await status(url, {authorization, host: 'example.com'}), 403)
    assert.equal(await status(url.replace('/mcp', '/other'), {authorization}), 404)
    child.stdin.end()
    assert.equal(await ended, 0)
  })
})
