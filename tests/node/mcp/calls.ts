/** Calling the tools: order, cancelling, errors, limits, files and a process that ends. */
import assert from 'node:assert/strict'
import {existsSync, mkdirSync, readFileSync, rmSync} from 'node:fs'
import {join} from 'node:path'
import {after, before, describe, test} from 'node:test'

import {out, type Any} from '../headless/client.ts'
import {pngPixels} from '../png.ts'
import {eras, picturesOf, textOf, Tools} from './client.ts'

const project = join(out, 'project')
rmSync(project, {recursive: true, force: true})
mkdirSync(project, {recursive: true})
/** Keeps a script busy. */
const busy = (ms: number) => `const until = performance.now() + ${ms}; while (performance.now() < until);`

for (const [version, mode] of eras) {
  describe(`calls over the protocol of ${version}`, () => {
    let t: Tools
    before(async () => {
      t = await Tools.start({mode, env: {CLAUDE_PROJECT_DIR: project}})
    })
    after(() => t.close())

    test('calls sent side by side run one after the other, in their order', async () => {
      await t.open()
      const code = (i: number) => `${busy(100 - 10 * i)} forgedcc.box(ctx, [1, 1, 1], {name: 'Box ${i}'}); return cdcc.get(ctx, 'complexes.length')`
      const counts = await Promise.all(Array.from({length: 8}, (_, i) => t.script(code(i))))
      assert.deepEqual(counts, [1, 2, 3, 4, 5, 6, 7, 8])
      const {objects} = await t.call('document_summary', {list: 'objects'})
      assert.deepEqual(objects.items.map((o: Any) => o.name), counts.map((n) => `Box ${n - 1}`))
    })

    test('a call that is cancelled while it waits never runs; one that runs already is finished', async () => {
      await t.open({discard: true})
      const [waiting, running] = [new AbortController(), new AbortController()]
      const make = (name: string, ms: number) => ({code: `${busy(ms)} forgedcc.box(ctx, [1, 1, 1], {name: '${name}'})`})
      const first = t.about('script_run', make('Ran', 600), running.signal)
      const second = t.about('script_run', make('Waited', 0), waiting.signal)
      const next = t.fails('document_summary', {list: 'complexes'}, /script_run, was cancelled while it ran, but finished.*This request was not run/)
      setTimeout(() => (waiting.abort(), running.abort()), 200)
      await assert.rejects(first)
      await assert.rejects(second)
      await next
      const {complexes} = await t.call('document_summary', {list: 'complexes'})
      assert.deepEqual(complexes.items.map((c: Any) => c.name), ['Ran'])
    })

    test('a render comes as a picture, a comparison as two, and one with no difference as none', async () => {
      await t.open({discard: true})
      await t.call('command_run', {id: 'ubertopo.complex.box', inputs: {name: 'Box'}})
      const r = await t.about('render', {size: 64})
      const {id, png} = JSON.parse(textOf(r))
      assert.equal(png, undefined)
      assert.equal(pngPixels(picturesOf(r)[0]).width, 64)
      const same = await t.about('render', {compareWith: id})
      assert.equal(picturesOf(same).length, 0)
      assert.match(textOf(same), /no pixel changed/)
      await t.call('path_set', {path: 'scene.objects[0].transform.scale', value: [1, 1, 0.5]})
      const changed = await t.about('render', {compareWith: id})
      assert.equal(picturesOf(changed).length, 2)
      const [now, marked] = picturesOf(changed)
      assert.ok(!now.equals(marked))
    })
  })
}

/** The building House that UberTopo keeps, with the block Tower beside it. */
const building = join(process.env.FORGEDCC_ROOT as string, 'extern/UberTopo/source/ubertopo/tests/data/proc/kept/documents/building-1.document')

test('the changed faces of a generated building are named, and each says what it is', async () => {
  const t = await Tools.start()
  t.document = JSON.parse(textOf(await t.raw('document_open', {path: building}))).document
  const {id} = JSON.parse(textOf(await t.about('render', {views: ['front'], size: 128})))
  const graph = await t.get('generated["House"].graph.name')
  await t.call('path_set', {path: `graphs["${graph}"].nodes[#101].sockets[#2].value`, value: 5})
  const {changes} = JSON.parse(textOf(await t.about('render', {compareWith: id})).split('\n')[0])
  const [{ref}] = changes.faces.first
  assert.match(ref, / : ubertopo\.GeneratedFace$/)
  const path = await t.script(`return forgedcc.elementPath(ctx, ${JSON.stringify(ref)})`)
  assert.match(path, /^generated\["(House|Tower)"\]\.faces\["/)
  assert.ok(await t.get(`${path}.class`))
  await t.close()
})

describe('calls', () => {
  let t: Tools
  before(async () => {
    t = await Tools.start({env: {CLAUDE_PROJECT_DIR: project}})
  })
  after(() => t.close())

  test('relative paths start at the project, and render_to_file writes there', async () => {
    await t.open()
    await t.call('command_run', {id: 'ubertopo.complex.box'})
    const saved = await t.call('document_save', {path: 'box.forge'})
    assert.equal(saved.path, join(project, 'box.forge'))
    const r = await t.about('render_to_file', {path: 'box.png', size: 64, views: ['front', 'top']})
    assert.equal(picturesOf(r).length, 0)
    assert.equal(JSON.parse(textOf(r)).path, join(project, 'box.png'))
    assert.equal(pngPixels(readFileSync(join(project, 'box.png'))).width, 128)
    assert.equal(await t.script('return process.cwd()'), project)
    const opened = JSON.parse(textOf(await t.raw('document_open', {path: 'box.forge'})))
    assert.equal(opened.path, join(project, 'box.forge'))
    t.document = opened.document
  })

  test('refusals and wrong parameters are results that a model can read, with the tools by their names', async () => {
    const wrong = await t.fails('command_run', {id: 'ubertopo.complex.box', inputs: {sise: [1, 1, 1]}}, /^ubertopo\.complex\.box has no input 'sise'.*did you mean: size/)
    assert.match(wrong, /\n\{"status":"NotFound"\}$/)
    await t.fails('path_get', {}, /^path_get.*'path'/)
    await t.fails('path_get', {path: 'scene.name', more: 1}, /^path_get.*'more'/)
    await t.fails('document_summary', {from: 5}, /^document_summary: 'from' needs 'list'/)
    await t.fails('render', {path: 'x.png'}, /^render.*'path'/)
    await t.fails('render_to_file', {}, /^render_to_file.*'path'/)
    await t.fails('render_to_file', {path: 'x.jpg'}, /^render_to_file: 'path' must end in \.png/)
    await t.fails('path_get', {document: 'doc-old', path: 'scene.name'}, /info says which one is/)
    await assert.rejects(t.about('shutdown'), {code: -32602, message: /no tool 'shutdown': there are guide, script_api, info, document_new/})
    const thrown = await t.fails('script_run', {code: "console.log('so far')\nthrow new Error('no luck')"}, /^line 2.*no luck/)
    assert.match(thrown, /"status":"ScriptThrew".*so far/)
  })

  test('a call before there is a document says which tools open one', async () => {
    const other = await Tools.start()
    await other.fails('path_get', {document: 'doc-1', path: 'scene.name'}, /use document_new or document_open/)
    await other.close()
  })

  test('long results and errors are cut, and the summary gives 20 items unless asked for more', async () => {
    const long = textOf(await t.about('script_run', {code: "return Array.from({length: 20000}, (_, i) => 'item ' + i)"}))
    assert.ok(long.length <= 30_000 && long.length > 29_000)
    assert.match(long, /item 0.*\[Cut: this is only the start of \d{6} characters\. Return or print less/s)
    const error = await t.fails('script_run', {code: "throw new Error('why '.repeat(1e4))"}, /^line 1.*why why/)
    assert.ok(error.length <= 10_000)
    assert.match(error, /"status":"ScriptThrew"/)

    await t.script("for (let i = 0; i < 30; i++) cdcc.run(ctx, 'core.object.new', {name: 'Object ' + i})")
    const items = async (args: Any = {}) => (await t.call('document_summary', {list: 'objects', ...args})).objects.items.length
    assert.deepEqual([await items(), await items({limit: 25}), await items({from: 20})], [20, 25, 11])
  })

  test('numbers that JSON can not carry are refused, and nothing else is', async () => {
    const path = 'scene.objects[0].transform.location'
    await t.fails('path_set', {path, value: [2 ** 60, 0, 0]}, /^path_set: 1152921504606847000 is a whole number past 2\^53.*script_run/)
    await t.call('path_set', {path, value: [0.1, -3, 1e30]})
    assert.deepEqual((await t.get(path)).slice(0, 2), [0.1, -3])
  })

  test('a call that takes too long ends the process, and the document comes back', async () => {
    /* A server of its own: no other call is held to so short a limit, which a first render can take on a busy machine. */
    const short = await Tools.start({args: ['--time-limit', '3']})
    await short.open()
    await short.call('command_run', {id: 'ubertopo.complex.box'})
    const before = await short.get('scene.objects.length')
    await short.fails('script_run', {code: "forgedcc.box(ctx, [1, 1, 1], {name: 'Lost'}); for (;;) {}"}, /ended during this request.*is back at its state.*undo history is gone/)
    assert.equal(await short.get('scene.objects.length'), before)
    assert.equal(short.workerPids().length, 2)
    await short.close()
  })

  test('a project folder that is not there is reported, and the working folder used', async () => {
    const other = await Tools.start({env: {CLAUDE_PROJECT_DIR: join(project, 'none')}})
    await other.open()
    assert.equal(await other.script('return process.cwd()'), out)
    assert.match(other.stderr, /CLAUDE_PROJECT_DIR is not a folder: .*none/)
    await other.close()
  })
})
