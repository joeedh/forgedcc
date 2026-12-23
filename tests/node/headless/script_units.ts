/** The parts of script.run that need no process: removing types, results as JSON, and what is printed. */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import {Ref} from 'coredcc-script'

import {compile, ScriptMistake, thrownAt} from '../../../source/forgedcc/ts/headless/script/compile.ts'
import {Printed} from '../../../source/forgedcc/ts/headless/script/printed.ts'
import {resultJson} from '../../../source/forgedcc/ts/headless/script/result.ts'

const run = (code: string) => compile(code, () => {})(1, 2, 3, 4)
const mistake = (code: string): ScriptMistake => {
  try {
    compile(code, () => {})
  } catch (e) {
    if (e instanceof ScriptMistake) return e
    throw e
  }
  return assert.fail(`compiled: ${code}`)
}

test('scripts: types go, a return works, and errors are at the line and column that were written', () => {
  assert.equal(run('return (ctx as number) + cdcc + forgedcc + console'), 10)
  assert.equal(run('interface A {a: number}\nconst f = <T,>(a: A, b: T): T => b; return f<number>({a: 1}, 5)! // a comment'), 5)
  for (const [code, line, column] of [
    ['null.x', 1, 6],
    ['const a: "é世😀" = 1 as any; null.x', 1, 34],
    ['type A = {\n  b: "é"\n}\n  null.x', 4, 8],
    ['const a = 1\r\nnull.x', 2, 6],
  ] as const) {
    let e: unknown
    try {
      run(code)
    } catch (thrown) {
      e = thrown
    }
    assert.deepEqual(thrownAt(e), {line, column}, code)
  }
  assert.throws(() => run('leaked = 1'), ReferenceError)
  assert.equal(thrownAt('text'), undefined)
})

test('scripts: mistakes have their place, and advice where there is some', () => {
  for (const [code, message, place] of [
    ['const a = 1; const a = 2', /'a' has already been declared/, {line: 1, column: 20}],
    ['\n\nlet x = 08', /strict mode/, {line: 3, column: 9}],
    ['const a = 1\n\n  enum B {}', /enum doesn't work/, {line: 3, column: 3}],
    ['return 1 +', /not closed at the end of the script/, undefined],
    ['if (1) {', /not closed at the end of the script/, undefined],
    ['return 1}); (function(){', /Unexpected token '\}'/, {line: 1, column: 9}],
    ['export default 1', /import and export don't work/, {line: 1, column: 1}],
    ['return import.meta.url', /import and export don't work/, {line: 1, column: 15}],
    ['for await (const x of []) {}', /await doesn't work/, {line: 1, column: 5}],
    ['class A {\n  constructor(private x: number) {}\n}', /a parameter property doesn't work.*write it in JavaScript/, {line: 2, column: 23}],
  ] as const) {
    const e = mistake(code)
    assert.match(e.message, message, code)
    assert.deepEqual(e.place, place, code)
  }
})

test('results: every kind of value has a form, and none is an error', () => {
  const json = (x: unknown) => JSON.parse(JSON.stringify(resultJson(x).result))
  class Part {
    size = 1
  }
  const cases: [unknown, unknown][] = [
    [undefined, null], [-0.5, -0.5], [NaN, 'NaN'], [5n, '5'], [new Ref('@block(a, 1)'), {ref: '@block(a, 1)'}],
    [[1, , 'a'], [1, null, 'a']], [{path: 'x'}, {struct: {path: 'x'}}], [Object.create(null), {}],
    [new Uint8Array([1, 255]), {hex: '01ff'}], [new Uint8Array([1, 2]).buffer, {hex: '0102'}], [new BigInt64Array([1n]), ['1']],
    [new Set([1, [2]]), [1, [2]]], [new Map([[{a: 1}, 2]]), [[{a: 1}, 2]]], [new Date(0), '1970-01-01T00:00:00.000Z'], [new Date(NaN), 'Invalid Date'],
    [new Part(), 'Part { size: 1 }'], [Part, '[class Part]'], [() => 1, '[Function (anonymous)]'], [Symbol('s'), 'Symbol(s)'],
    [new TypeError('t'), 'TypeError: t'], [/a/g, '/a/g'], [{w: new WeakSet()}, {w: 'WeakSet { <items unknown> }'}],
    [{get a() { throw new Error('no') }, b: 1}, {a: "[can't be read: Error: no]", b: 1}],
    [{toJSON: () => 5}, {toJSON: '[Function: toJSON]'}],
    [new Proxy({}, {ownKeys() { throw new Error('trap') }}), "[can't be read: Error: trap]"],
  ]
  for (const [value, want] of cases) assert.deepEqual(json(value), want)
  const {proxy, revoke} = Proxy.revocable({}, {})
  revoke()
  assert.match(json([proxy])[0], /can't be read/)
  /* The same object twice is no cycle. */
  const shared = {a: 1}
  assert.deepEqual(json([shared, shared]), [{a: 1}, {a: 1}])
})

test('results: a limit on size and depth, which the answer reports', () => {
  assert.deepEqual(resultJson([1, 2, 3], 1000), {result: [1, 2, 3]})
  assert.deepEqual(resultJson('x'.repeat(100), 24), {result: 'x'.repeat(20), resultCut: true})
  const long = resultJson(new Array(2 ** 32 - 1), 1000)
  assert.ok(long.resultCut)
  assert.equal((long.result as unknown[]).at(-1), '[left out]')
  /* Each level twice in the next: 2^60 values if all were written. */
  let twice: unknown = 1
  for (let i = 0; i < 60; i++) twice = [twice, twice]
  assert.ok(resultJson(twice, 10_000).resultCut)
  let deep: unknown = 1
  for (let i = 0; i < 100_000; i++) deep = [deep]
  assert.match(JSON.stringify(resultJson(deep)), /\[more than 100 levels deep\]/)
})

test('printed: every method of console works and is in order, up to the limit', () => {
  const p = new Printed()
  const {console: c} = p
  c.log('a %d', 1)
  c.group('g')
  c.warn({b: 2})
  c.groupEnd()
  c.error('c')
  c.count()
  c.profile()
  c.assert(false, 'd')
  c.table([{x: 1}])
  c.time('t')
  c.timeEnd('t')
  c.dir([1])
  assert.match(p.result.printed, /^a 1\ng\n  \{ b: 2 \}\nc\ndefault: 1\nAssertion failed: d\n┌[^]*┘\nt: .+\n\[ 1 \]\n$/)
  assert.equal(p.result.printedDropped, undefined)
  const small = new Printed(5)
  small.console.log('123😀')
  small.console.log('more')
  assert.deepEqual(small.result, {printed: '123😀', printedDropped: 6})
})
