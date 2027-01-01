/** JSON-RPC over the pipes: framing, ids, order, and errors about the request itself. */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import {Client, DocumentClient, type Response} from './client.ts'

const line = (o: unknown) => JSON.stringify(o) + '\n'
const brief = (r: Response) => [r.id, r.error?.code ?? 'ok']

test('requests are read whatever way their bytes arrive', async () => {
  const c = new Client()
  const id = 'héllo 世 😀'
  const answer = c.answer(id)
  const bytes = Buffer.from(`\r\n   \n{"jsonrpc":"2.0","id":${JSON.stringify(id)},"method":"info"}\r\n`)
  /* One byte a write, with pauses, so that lines and characters arrive in parts. */
  for (let i = 0; i < bytes.length; i++) {
    c.write(bytes.subarray(i, i + 1))
    if (i % 8 === 0) await new Promise((done) => setTimeout(done, 1))
  }
  assert.equal((await answer).id, id)
  const both = Promise.all([c.answer('a'), c.answer('b')])
  c.write(line({jsonrpc: '2.0', id: 'a', method: 'info'}) + line({jsonrpc: '2.0', id: 'b', method: 'info'}))
  await both
  assert.equal(c.responses.length, 3)
  await c.close()
})

test('what is no valid request is refused, in order, and the session goes on', async () => {
  const c = new Client()
  const info = {jsonrpc: '2.0', method: 'info'}
  c.write('{bad\n')
  c.write(Buffer.from([0x22, 0xff, 0x22, 0x0a]))
  c.write(line([{...info, id: 1}]))
  c.write('7\nnull\n')
  c.write(line({id: 2, method: 'info'}))
  c.write(line({...info, id: 3, method: 5}))
  c.write(line({...info, id: 4, params: [1]}))
  c.write(line({...info, id: {}}))
  c.write('{"jsonrpc":"2.0","id":12345678901234567890,"method":"info"}\n')
  c.write(line({...info, id: 5, method: 'toString'}))
  c.write(line({...info, id: 6, params: {verbose: true}}))
  c.write('{"jsonrpc":"2.0","id":7,"method":"info","params":{"x":1e999}}\n')
  c.write(line({...info, id: null}))
  c.write(line({...info, id: 8}))
  await c.answer(8)
  assert.deepEqual(c.responses.map(brief), [
    [null, -32700], [null, -32700], [null, -32600], [null, -32600], [null, -32600], [2, -32600], [3, -32600], [4, -32602],
    [null, -32600], [null, -32600], [5, -32601], [6, -32602], [7, -32602], [null, 'ok'], [8, 'ok'],
  ])
  assert.match(c.responses[10].error!.message, /no method 'toString': there are info, /)
  assert.match(c.responses[11].error!.message, /info has no parameter 'verbose': it takes none/)
  await c.close()
})

test('a notification runs and is not answered, also when it fails', async () => {
  const c = new DocumentClient()
  await c.open()
  c.write(line({jsonrpc: '2.0', method: 'command.run', params: {document: c.document, id: 'ubertopo.complex.box'}}))
  c.write(line({jsonrpc: '2.0', method: 'nope'}))
  c.write(line({jsonrpc: '2.0', method: 'info', params: [1]}))
  assert.equal(await c.get('complexes.length'), 1)
  assert.equal(c.responses.length, 2)
  await c.close()
})

test('a line over 16 MB is refused without being kept, and one just under it is read', async () => {
  const c = new DocumentClient()
  await c.open()
  const send = (length: number, id: string) => {
    const start = `{"jsonrpc":"2.0","id":"${id}","method":"path.set","params":{"document":"${c.document}","path":"scene.name","value":"`
    c.write(start + 'x'.repeat(length - start.length - 3) + '"}}\n')
  }
  const limit = 16 * 1024 * 1024
  const refusal = c.answer(null)
  send(limit + 1, 'over')
  assert.match((await refusal).error!.message, /at most 16 MB/)
  const taken = c.answer('fits')
  send(limit, 'fits')
  /* The server reads the whole line, so any error must come from coredcc and not from the size limit. */
  assert.notEqual((await taken).error?.code, -32600)
  await c.call('info')
  await c.close()
})

test("parameters are checked by the method's schema", async () => {
  const c = new DocumentClient()
  await c.refused('document.new', {discard: 'yes'}, /document\.new: 'discard' must be of type boolean, not string/)
  await c.refused('document.open', {}, /document\.open needs the parameter 'path'/)
  await c.refused('path.get', {path: 'scene'}, /path\.get needs the parameter 'document'/)
  await c.refused('path.get', {document: 'doc-1', path: 'scene'}, /no document is open/, 'FailedPrecondition')
  await c.open()
  await c.refuses('command.run', {id: 'ubertopo.complex.box', inputs: [1]}, /'inputs' must be of type object, not array/)
  await c.refuses('command.run', {id: 'ubertopo.complex.box', input: {}}, /no parameter 'input': it takes document, id, inputs/)
  await c.refuses('path.set', {path: 'scene.name'}, /needs the parameter 'value'/)
  await c.close()
})
