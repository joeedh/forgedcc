/** The parts of the headless mode that need no process: lines, and values as JSON. */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import {Ref, type Context} from 'coredcc-script'

import {LineReader} from '../../../source/forgedcc/ts/headless/lines.ts'
import {fromJson, parseJson, toJson} from '../../../source/forgedcc/ts/headless/values.ts'

/* Pointers by path need a document; the rest never looks at it. */
const ctx = undefined as unknown as Context

const read = (limit: number, chunks: string[]) => {
  const got: string[] = []
  const r = new LineReader(limit, (l) => got.push(Buffer.from(l).toString()), () => got.push('<too long>'))
  for (const c of chunks) r.push(Buffer.from(c))
  r.end()
  return got
}

test('lines: any split into chunks, CR LF, the limit, and a last line without an end', () => {
  const text = 'one\r\n\ntwo\nfour is long\nfive5\r\nlast'
  const want = ['one', '', 'two', '<too long>', 'five5', 'last']
  for (let n = 1; n <= text.length; n++) {
    assert.deepEqual(read(5, text.match(new RegExp(`[^]{1,${n}}`, 'g'))!), want, `chunks of ${n}`)
  }
  assert.deepEqual(read(5, ['too long, and never ended']), ['<too long>'])
  assert.deepEqual(read(5, ['123456\n12345\n']), ['<too long>', '12345'])
})

test('lines: a long line in small chunks takes time in proportion to its length', () => {
  const chunk = Buffer.alloc(1024, 'x')
  let length = 0
  const r = new LineReader(64 << 20, (l) => (length = l.length), () => assert.fail('too long'))
  const start = performance.now()
  for (let i = 0; i < 32 << 10; i++) r.push(chunk)
  r.push(Buffer.from('\n'))
  assert.equal(length, 32 << 20)
  /* Searching from the start for each chunk would read 512 GB. */
  assert.ok(performance.now() - start < 5000)
})

test('values out: numbers JSON lacks, enums by their def, and structs that look like something else', () => {
  const plain = (x: unknown) => JSON.parse(JSON.stringify(x))
  const numbers = [Infinity, -Infinity, NaN, 2n ** 60n, 1.5, true, 'a'].map((v) => toJson(v))
  assert.deepEqual(numbers, ['Infinity', '-Infinity', 'NaN', String(2n ** 60n), 1.5, true, 'a'])
  assert.equal(toJson(undefined), null)
  assert.deepEqual(toJson([undefined, new Ref('@block(a, 1)'), new Uint8Array([1, 255])]), [null, {ref: '@block(a, 1)'}, {hex: '01ff'}])
  const items = [{key: 'A', value: 1}, {key: 'B', value: 2}]
  assert.equal(toJson(2, {kind: 'Enum', items}), 'B')
  assert.equal(toJson(7, {kind: 'Enum', items}), 7, 'an item that is gone stays a number')
  assert.deepEqual(toJson(3, {kind: 'Flags', items}), ['A', 'B'])
  assert.deepEqual(plain(toJson([{side: 1}], {item: {fields: [{name: 'side', items}]}})), [{side: 'A'}])
  assert.equal(JSON.stringify(toJson({path: 'x'})), '{"struct":{"path":"x"}}')
  assert.equal(JSON.stringify(toJson({path: 'x', y: 1})), '{"path":"x","y":1}')
})

test('values in: refs, bytes and structs at any depth, and back out the same', () => {
  const back = (json: string) => JSON.stringify(toJson(fromJson(ctx, parseJson(json)) as never))
  for (const json of [
    '{"ref":"@block(a, 1)"}', '[{"ref":"@block(a, 1)"},null]', '{"a":[{"hex":"00ff"}],"b":{"ref":"@block(a, 1)"}}',
    '{"struct":{"path":"x"}}', '{"struct":{"struct":{"struct":{"hex":"00"}}}}', '{"ref":1,"path":2}', '{"__proto__":{"a":1}}', '{}', '[]',
    '[1,2.5,true]', '9007199254740992', '1e+300',
  ]) {
    /* null goes in as null and stands for an absent value, which comes out as null. */
    if (!json.includes('null')) assert.equal(back(json), json)
  }
  assert.deepEqual(fromJson(ctx, [null]), [null])
})

test('values in: what is refused', () => {
  const refused = (json: string, message: RegExp) => assert.throws(() => fromJson(ctx, parseJson(json)), message)
  refused('9007199254740993', /9007199254740993 is a whole number past 2\^53/)
  refused('[-100000000000000000]', /past 2\^53/)
  refused('1e999', /1e999 is too large/)
  refused('{"hex":"0"}', /two hex digits/)
  refused('{"hex":"zz"}', /two hex digits/)
  refused('{"path":1}', /takes a text.*\{"struct": \{"path": \.\.\.\}\}/)
  refused('{"struct":[1]}', /takes an object/)
  refused('['.repeat(70) + ']'.repeat(70), /nested more than 64/)
})
