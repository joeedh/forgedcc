/** The parts of the MCP server that need no process: the tools' texts and marks, and results as content. */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import {instructions} from '../../../source/forgedcc/ts/headless/mcp/instructions.ts'
import {asTool, referenceTools} from '../../../source/forgedcc/ts/headless/mcp/reference.ts'
import {errorContent, errorLimit, resultContent, textLimit} from '../../../source/forgedcc/ts/headless/mcp/results.ts'
import {howToShorten, tools as methodTools} from '../../../source/forgedcc/ts/headless/mcp/tools.ts'
import {methodTable} from '../../../source/forgedcc/ts/headless/methods/index.ts'
import {styleOf} from '../../../source/forgedcc/ts/headless/style.ts'
import {dottedNames, picturesOf, textOf} from './client.ts'

const tools = [...referenceTools('').map(asTool), ...methodTools]
const names = tools.map((t) => t.name)
const reading = ['guide', 'script_api', 'info', 'document_summary', 'catalog', 'path_get', 'path_describe', 'plugin_list', 'plugin_info', 'render']

test('there is a tool for each method but shutdown and cancel, one that renders to a file and two that explain, and each is marked', () => {
  const methods = [...methodTable(styleOf('headless')).keys()].filter((m) => m !== 'shutdown' && m !== 'cancel')
  assert.deepEqual([...names].sort(), [...methods.map((m) => m.replace('.', '_')), 'render_to_file', 'guide', 'script_api'].sort())
  for (const {name, annotations, inputSchema} of tools) {
    assert.match(name, /^[a-z_]{1,64}$/)
    assert.deepEqual(annotations, {readOnlyHint: reading.includes(name), openWorldHint: ['script_run', 'plugin_load'].includes(name)}, name)
    assert.equal(inputSchema.type, 'object')
  }
  const file = tools.find((t) => t.name === 'render_to_file')!
  assert.ok(file.inputSchema.required!.includes('path'))
  assert.ok(!('path' in tools.find((t) => t.name === 'render')!.inputSchema.properties!))
})

test('no text for a model has a name of the headless mode, and no text of the headless mode a name of a tool', () => {
  const texts = [instructions, JSON.stringify(tools), ...names.map(howToShorten)]
  for (const text of texts) assert.deepEqual(dottedNames(text), [])
  const headless = JSON.stringify([...methodTable(styleOf('headless')).values()])
  assert.deepEqual(names.filter((name) => name.includes('_') && headless.includes(name)), [])
  assert.doesNotMatch(headless, /\bguide\b/)
})

test('the instructions and descriptions fit in what Claude Code keeps, and the instructions name real tools', () => {
  assert.ok(instructions.length < 4096, String(instructions.length))
  for (const {name, description} of tools) assert.ok(description!.length < 4096, name)
  const named = instructions.match(/\b(document|command|path|script|plugin)_[a-z_]+/g)!
  assert.deepEqual(named.filter((name) => !names.includes(name)), [])
  assert.match(instructions, /\bguide\b/)
  assert.ok(named.includes('script_api'))
})

test('a long result is cut, and says how long it was and how to get less', () => {
  const at = (length: number) => textOf(resultContent('x'.repeat(length), 'Ask for less.', false))
  assert.equal(at(textLimit), 'x'.repeat(textLimit))
  const long = at(textLimit + 1)
  assert.ok(long.length <= textLimit)
  assert.match(long, /^x+\n\[Cut: this is only the start of 30001 characters\. Ask for less\.\]$/)
  /* Never half a character. */
  for (const start of ['', 'x']) {
    const text = textOf(resultContent(start + '😀'.repeat(textLimit), '', false))
    assert.equal(Buffer.from(text).toString(), text)
  }
})

test("a render's pictures follow the text, which says which is which; a script's png is its own", () => {
  const show = (body: object, pictures = true) => {
    const r = resultContent(JSON.stringify(body), '', pictures)
    return [textOf(r), picturesOf(r).map(String)]
  }
  const b64 = (s: string) => Buffer.from(s).toString('base64')
  assert.deepEqual(show({id: 'r', png: b64('one')}), ['{"id":"r"}', ['one']])
  assert.deepEqual(show({id: 'r', png: b64('one'), changes: {same: false, png: b64('two')}}), [
    '{"id":"r","changes":{"same":false}}\nTwo pictures follow: the scene as it is now, and the same with the changes marked.',
    ['one', 'two'],
  ])
  assert.deepEqual(show({id: 'r', changes: {same: true}}), [
    '{"id":"r","changes":{"same":true}}\nThere is no picture, since no pixel changed.', [],
  ])
  assert.deepEqual(show({id: 'r', path: 'a.png'}), ['{"id":"r","path":"a.png"}', []])
  assert.deepEqual(show({result: 1, png: 'abc'}, false), ['{"result":1,"png":"abc"}', []])
  const [text, pictures] = show({id: 'r', warnings: ['w'.repeat(textLimit)], png: b64('one'), changes: {png: b64('two')}})
  assert.ok(text.length <= textLimit)
  assert.match(text as string, /\[Cut: .*\nTwo pictures follow/s)
  assert.equal(pictures.length, 2, 'a cut text keeps its pictures')
})

test('an error has its message first, then the status, within the limit', () => {
  const short = errorContent({message: 'no such thing', data: {status: 'NotFound'}})
  assert.deepEqual([short.isError, textOf(short)], [true, 'no such thing\n{"status":"NotFound"}'])
  const long = textOf(errorContent({message: 'm'.repeat(50_000), data: {status: 'ScriptThrew', printed: 'p'.repeat(50_000)}}))
  assert.ok(long.length <= errorLimit)
  assert.match(long, /^m+\n\[Cut: .*\{"status":"ScriptThrew","printed":"p+\n\[Cut: /s)
})
