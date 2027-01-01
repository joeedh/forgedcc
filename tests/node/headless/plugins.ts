/** C++ plugins through the pipes: loading, replacing, removing, errors, cancelling, and what a crash leaves (docs/plugins.md). */
import assert from 'node:assert/strict'
import {copyFileSync, mkdirSync, readFileSync, rmSync, statSync, symlinkSync, unlinkSync, utimesSync, writeFileSync} from 'node:fs'
import {basename, join} from 'node:path'
import {test} from 'node:test'

import {pluginBuilds, pluginDescription} from 'forgedcc-script/plugin_build.ts'

import {crash, leaves, quoted, slow, small} from '../plugins/sources.ts'
import {compilerOf, expected, noCompiler, pluginTest, pokeText, sourceFile} from '../plugins/support.ts'
import {addon, Client, DocumentClient, gone, out, type Any, type ClientOptions} from './client.ts'
import {during, holding} from './hold.ts'

/** A session with a new document. */
async function opened(options?: ClientOptions): Promise<DocumentClient> {
  const c = new DocumentClient(options)
  await c.open()
  return c
}
const ids = async (c: Client) => (await c.call('plugin.list')).map((p: Any) => p.id)
/** A command of `small` that ends the worker when it is given a number below 0. */
const fragile = (id: string) => small(id, {exec: `if (x < 0) { ${crash} }`})
const twice = async (c: DocumentClient, id: string, x: number) => (await c.run(`${id}.twice`, {x})).y
/** Ends the worker by the command of a fragile plugin, and returns the error. */
async function crashed(c: DocumentClient, id: string) {
  const {error} = await c.request('command.run', {document: c.document, id: `${id}.twice`, inputs: {x: -1}})
  assert.deepEqual([error?.code, error?.data?.status], [-32002, 'Ended'], JSON.stringify(error))
  return error!.message
}

test('plugin.info says whether plugins work here; where they do not, loading says why and all else works', async () => {
  const c = await opened()
  const info = await c.call('plugin.info')
  assert.equal(info.supported, expected, info.reason)
  assert.deepEqual(await c.call('plugin.list'), [])
  if (expected) {
    assert.deepEqual(Object.keys(info.headers), ['coredcc', 'litestl', 'ubertopo', 'renderkit', 'forgedcc'])
    assert.match(info.example, /COREDCC_PLUGIN\("mytools", setup\)/)
  } else {
    assert.ok(info.reason.length > 10)
    const {message} = await c.refused('plugin.load', {code: small('a')}, /./, 'Unsupported')
    assert.equal(message, info.reason)
  }
  await c.refused('plugin.load', {}, /takes either path or code/)
  await c.refused('plugin.load', {path: 'a.cc', code: 'int a;'}, /takes either path or code/)
  await c.refused('plugin.load', {path: 5}, /'path' must be of type string/)
  await c.refused('plugin.load', {path: 'a.cc', sources: []}, /no parameter 'sources'/)
  await c.refused('plugin.remove', {id: 'none'}, /no plugin 'none' is loaded: there is none/, 'NotFound')
  await c.run('ubertopo.complex.box')
  await c.close()
})

pluginTest('the example of the guide, by its text: it edits a complex, and its commands are like any other', async () => {
  const c = await opened()
  const {example} = await c.call('plugin.info')
  const loaded = await c.call('plugin.load', {code: example})
  assert.deepEqual([loaded.id, loaded.loads, loaded.warnings], ['mytools', 1, undefined])
  assert.equal(readFileSync(loaded.path, 'utf8'), example)
  const [poke] = loaded.commands
  assert.deepEqual([poke.id, poke.inputs.map((i: Any) => i.name)], ['mytools.poke', ['block', 'keys', 'ids', 'height']])
  assert.deepEqual(await c.about('catalog', {command: 'mytools.poke'}), poke)
  const faces = 'forgedcc.topology(ctx, "Box").count("face")'
  await c.run('ubertopo.complex.box', {name: 'Box', size: [2, 2, 2]})
  /* From a script, as one undo step with the rest. */
  const count = await c.script(`const keys = [...forgedcc.topology(ctx, "Box").faces()].map((f) => f.key())
    cdcc.run(ctx, "mytools.poke", {block: cdcc.get(ctx, 'complexes["Box"]'), keys: keys.slice(0, 2)})
    return ${faces}`)
  assert.equal(count, 12)
  await c.about('undo')
  assert.equal(await c.script(`return ${faces}`), 6)
  /* What the guide says about a face that was forgotten. */
  const checked = await c.run('ubertopo.complex.validate', {block: {path: 'complexes["Box"]'}})
  assert.deepEqual([checked.valid, checked.openEdgeCount], [true, 0])

  /* The guide's second whole plugin. It also has pieces of code, which don't compile by themselves. */
  const code = [...readFileSync(join(process.env.FORGEDCC_ROOT as string, 'docs/plugins.md'), 'utf8').matchAll(/^```cpp\r?\n(.*?)^```/gms)].map((m) => m[1])
  const [, measure] = code.filter((text) => text.includes('COREDCC_PLUGIN('))
  await c.call('plugin.load', {code: measure})
  assert.deepEqual(await c.run('measure.length', {block: {path: 'complexes["Box"]'}}), {length: 24})
  await c.close()
})

pluginTest('sheets that a plugin makes may cross if it calls set_may_cross in the same txn', async () => {
  const c = await opened()
  await c.call('plugin.load', {code: leaves})
  await c.run('ubertopo.complex.box', {name: 'Box'})
  const block = {path: 'complexes["Box"]'}
  await c.refused('command.run', {document: c.document, id: 'leaves.add', inputs: {block, crossing: false}}, /FaceIntersection.*If these sheets are meant to cross/s)
  await c.run('leaves.add', {block, crossing: true})
  const {valid, crossingFaces, crossings} = await c.run('ubertopo.complex.validate', {block})
  assert.deepEqual([valid, crossingFaces, crossings.length], [true, 2, 1])
  await c.about('undo')
  await c.about('redo')
  assert.equal(await c.script('return forgedcc.topology(ctx, "Box").count("face")'), 8)
  await c.close()
})

pluginTest('a new version takes the place of the old one, whose steps are undone and redone by their own code', async () => {
  const c = await opened()
  await c.run('ubertopo.complex.box', {name: 'Box', size: [2, 2, 2]})
  const keys: string[] = await c.script('return [...forgedcc.topology(ctx, "Box").faces()].map((f) => f.key())')
  const block = {path: 'complexes["Box"]'}
  const faces = () => c.script('return forgedcc.topology(ctx, "Box").count("face")')
  const path = sourceFile('replaced.cc', pokeText(1))
  const first = await c.call('plugin.load', {path, id: 'mytools'})
  assert.equal(first.compiled !== undefined && first.path, path)
  assert.deepEqual(first.commands.map((x: Any) => x.id).sort(), ['mytools.area', 'mytools.poke'])
  await c.run('mytools.poke', {block, keys: [keys[1]], height: 0.25})

  sourceFile('replaced.cc', pokeText(2))
  const second = await c.call('plugin.load', {path})
  assert.deepEqual([second.loads, second.commands.length], [2, 1])
  assert.deepEqual(second.commands[0].inputs.at(-1).name, 'scale')
  await c.refuses('command.run', {id: 'mytools.area', inputs: {width: 1, height: 1}}, /mytools\.area/, 'NotFound')
  await c.run('mytools.poke', {block, keys: [keys[0]], scale: 0.1})
  assert.equal(await faces(), 12)
  for (const [step, count] of [['undo', 9], ['undo', 6], ['redo', 9], ['redo', 12]] as const) {
    await c.about(step)
    assert.equal(await faces(), count, step)
  }

  assert.deepEqual(await c.call('plugin.remove', {id: 'mytools'}), {id: 'mytools', commands: ['mytools.poke'], nodes: []})
  assert.deepEqual(await c.call('plugin.list'), [])
  assert.deepEqual(await c.about('catalog', {match: 'mytools'}), [])
  await c.about('undo')
  assert.equal(await faces(), 9)
  await c.about('redo')

  /* A document never needs a plugin for what its commands did. */
  const saved = join(out, 'poked.forge')
  await c.about('document.save', {path: saved})
  await c.open('document.open', {path: saved})
  assert.equal(await faces(), 12)
  await c.close()
  rmSync(saved)
})

pluginTest('an error in the source is refused with its file and line, and what was loaded stays', async () => {
  const c = await opened()
  await c.call('plugin.load', {code: small('a')})
  const text = pokeText(4)
  const line = text.split('\n').findIndex((l) => l.includes('height = nothing;')) + 1
  const path = sourceFile('wrong.cc', text)
  const error = await c.refused('plugin.load', {path}, new RegExp(`wrong\\.cc:${line}:\\d+: .*nothing`), 'CompileFailed')
  const [first] = error.data!.diagnostics as Any[]
  assert.deepEqual([basename(first.file), first.line, first.severity, first.source], ['wrong.cc', line, 'error', 'height = nothing;'])
  /* Of a text, the errors name the file that it was put into. */
  const other = await c.refused('plugin.load', {code: text}, /plugin\.cc:\d+:\d+: /, 'CompileFailed')
  assert.equal(readFileSync(other.data!.path as string, 'utf8'), text)
  await c.refused('plugin.load', {path: join(out, 'none.cc')}, /none\.cc: there is no such file/, 'NotFound')
  await c.refused('plugin.load', {code: small('a'), id: 'b'}, /the plugin's id is 'a', and 'b' was asked for/, 'CompileFailed')
  assert.deepEqual(await ids(c), ['a'])
  assert.equal(await twice(c, 'a', 4), 8)
  await c.close()
})

pluginTest('a warning comes with the answer, also when the kept build is loaded', async () => {
  const c = new Client()
  const code = small('warns', {before: '#warning look at this'})
  for (let i = 0; i < 2; i++) {
    const {warnings, compiled} = await c.call('plugin.load', {code})
    if (i === 1) assert.equal(compiled, false)
    assert.match(warnings[0].text, /look at this/)
    assert.equal(warnings[0].source, '#warning look at this')
  }
  await c.close()
})

pluginTest('plugins loaded before there is a document are in every document', async () => {
  const c = new DocumentClient()
  await c.call('plugin.load', {code: small('a')})
  await c.call('plugin.load', {code: small('b')})
  await c.open()
  assert.equal(await twice(c, 'a', 1), 2)
  const path = join(out, 'with-plugins.forge')
  await c.about('document.save', {path})
  await c.call('plugin.remove', {id: 'a'})
  await c.open('document.open', {path})
  assert.equal(await twice(c, 'b', 2), 4)
  await c.refuses('command.run', {id: 'a.twice'}, /a\.twice/, 'NotFound')
  /* A script that fails is taken back by loading the copy: that is another document too. */
  await c.scriptFails('cdcc.clearHistory?.(ctx); forgedcc.box(ctx, [1, 1, 1]); throw new Error("no")', /no/)
  assert.equal(await twice(c, 'b', 3), 6)
  assert.deepEqual(await ids(c), ['b'])
  await c.close()
  rmSync(path)
})

pluginTest("the worker's time limit does not count the compiler", async () => {
  const limit = 4
  const c = await opened({args: ['--time-limit', String(limit)]})
  const [pid] = c.workerPids()
  /* Another text each time, or the build would be kept. */
  const code = small('slow', {before: `/* ${Date.now()} */${slow(40)}`})
  const start = performance.now()
  assert.equal((await c.call('plugin.load', {code})).compiled, true)
  const took = (performance.now() - start) / 1000
  assert.ok(took > limit, `compiling took only ${took} s: give slow() more parts`)
  assert.equal(await twice(c, 'slow', 5), 10)
  assert.deepEqual(c.workerPids(), [pid])
  await c.close()
})

pluginTest('cancelling a request ends its compiler; one that waits never runs, and one that runs is not stopped', async () => {
  const c = await opened({env: holding()})
  const code = small('slow', {before: `/* ${Date.now()} */${slow(80)}`})
  const loading = c.request('plugin.load', {code}, 'load')
  const waiting = c.request('command.run', {document: c.document, id: 'ubertopo.complex.box'}, 'box')
  const compiler = await compilerOf(c.child.pid as number)
  assert.deepEqual(await c.call('cancel', {id: 'box'}), {cancelled: true})
  assert.deepEqual((await waiting).error?.data, {status: 'Cancelled'})
  assert.deepEqual(await c.call('cancel', {id: 'load'}), {cancelled: true})
  const {error} = await loading
  assert.deepEqual([error?.code, error?.data?.status], [-32000, 'Cancelled'])
  await gone(compiler)
  await noCompiler(c.child.pid as number)

  assert.deepEqual(await c.call('plugin.list'), [])
  assert.equal(await c.get('complexes.length'), 0)
  assert.equal((await c.call('cancel', {id: 'load'})).cancelled, false)
  await c.refused('cancel', {id: [1]}, /'id' must be a text or a number/)
  await c.refused('cancel', {}, /needs the parameter 'id'/)
  await during(
    () => c.request('command.run', {document: c.document, id: 'ubertopo.complex.box'}, 'runs'),
    async () => {
      const r = await c.call('cancel', {id: 'runs'})
      assert.equal(r.cancelled, false)
      assert.match(r.reason, /can't be stopped/)
    }
  )
  assert.equal(await c.get('complexes.length'), 1)
  await c.close()
})

pluginTest('a plugin that crashes in a command: the document is back, and the plugins are loaded again', async () => {
  const c = await opened()
  for (const id of ['a', 'b']) await c.call('plugin.load', {code: fragile(id)})
  await c.run('ubertopo.complex.box', {name: 'Box'})
  const said = await crashed(c, 'a')
  assert.match(said, /The document doc-\w+ is back at its state after the last successful request.*Loaded again, as before this request: the plugins a, b\./)
  assert.equal(await c.get('complexes.length'), 1)
  assert.deepEqual([await twice(c, 'a', 1), await twice(c, 'b', 2)], [2, 4])
  assert.deepEqual((await c.call('plugin.list')).map((p: Any) => [p.id, p.loads, p.commands]), [['a', 1, ['a.twice']], ['b', 1, ['b.twice']]])
  assert.equal(c.workerPids().length, 2)
  await c.close()
})

pluginTest('a plugin that crashes while it is loaded is not loaded, and the version before it is back', async () => {
  const c = await opened()
  await c.call('plugin.load', {code: small('a')})
  const {error} = await c.request('plugin.load', {code: small('a', {setup: crash})})
  assert.equal(error?.data?.status, 'Ended')
  assert.match(error!.message, /The plugin was not loaded\..*Loaded again, as before this request: the plugin a\./)
  assert.equal(await twice(c, 'a', 1), 2)
  assert.equal((await c.call('plugin.list'))[0].loads, 1)
  await c.close()
})

pluginTest('of several plugins, one that crashes at a restart is left out, and the client is told once', async () => {
  const c = await opened()
  const stop = join(out, 'crash-at-restart')
  rmSync(stop, {force: true})
  const code = small('b', {setup: `if (exists(${quoted(stop)})) { ${crash} }`})
  for (const text of [fragile('a'), code, small('c')]) await c.call('plugin.load', {code: text})
  writeFileSync(stop, '')

  /* During a request, whose error says it. */
  const said = await crashed(c, 'a')
  assert.match(said, /the plugins a, c\. The plugin b is not loaded any more, since loading it again ended forgedcc's process \(.+\)\. .*plugin\.cc\.$/)
  assert.deepEqual(await ids(c), ['a', 'c'])
  assert.equal(await c.get('scene.name'), 'Scene', 'nothing more is said')
  assert.equal(c.workerPids().length, 3)

  /* Kill the worker between two requests. The next request about the document is then refused, and reports this. */
  rmSync(stop)
  await c.call('plugin.load', {code})
  writeFileSync(stop, '')
  const pid = c.workerPid()
  process.kill(pid)
  await gone(pid)
  assert.deepEqual(await ids(c), ['a', 'c'])
  const r = await c.request('path.get', {document: c.document, path: 'scene.name'})
  assert.deepEqual([r.error?.code, r.error?.data?.status], [-32002, 'NotRun'])
  assert.match(r.error!.message, /ended after an earlier answer.*\nThe plugin b is not loaded any more/s)
  assert.equal(await c.get('scene.name'), 'Scene')
  assert.deepEqual([await twice(c, 'a', 1), await twice(c, 'c', 2)], [2, 4])
  await c.close()
  rmSync(stop)
})

pluginTest('a forgedcc that was built again refuses the kept build, and one without plugins says why', async () => {
  /* A copy of the image whose build id is changed, as a build does, with the same kept builds. */
  const folder = join(out, 'built-again')
  rmSync(folder, {recursive: true, force: true})
  mkdirSync(folder)
  const copy = join(folder, basename(addon))
  copyFileSync(addon, copy)
  copyFileSync(pluginDescription(addon), pluginDescription(copy))
  symlinkSync(pluginBuilds(addon), pluginBuilds(copy), 'junction')
  const {mtime} = statSync(copy)
  const marker = 'coredcc-plugin-host:'
  const buildAgain = async (id: string) => {
    const image = readFileSync(copy)
    const at = image.indexOf(marker, 0, 'latin1')
    assert.ok(at > 0)
    image.write(id, at + marker.length, 'latin1')
    /* A worker whose process is gone can still hold its image for a moment on Windows. */
    const deadline = Date.now() + 10_000
    for (;;) {
      try {
        writeFileSync(copy, image)
        /* The bundled TypeScript is for an image of this time, and still fits. */
        utimesSync(copy, mtime, mtime)
        return
      } catch (e) {
        const code = (e as {code?: string}).code ?? ''
        if (!['EBUSY', 'EPERM', 'EACCES'].includes(code) || Date.now() > deadline) {
          throw e
        }
        await new Promise((resolve) => setTimeout(resolve, 50))
      }
    }
  }
  const options = {args: ['--addon', copy]}
  const c = await opened(options)
  const {path} = await c.call('plugin.load', {code: small('a')})
  await c.run('ubertopo.complex.box')
  /* The copy in memory is made after the answer, and before the next request. */
  await c.get('scene.name')
  const pid = c.workerPid()
  process.kill(pid)
  await gone(pid)
  await buildAgain('1234567890abcdef'.repeat(2))
  const r = await c.request('path.get', {document: c.document, path: 'complexes.length'})
  assert.equal(r.error?.data?.status, 'NotRun')
  assert.match(r.error!.message, /The plugin a was not loaded again: .*another build.*Load it again with plugin\.load, from /)
  assert.ok(r.error!.message.includes(path))
  assert.equal(await c.get('complexes.length'), 1)
  assert.deepEqual(await ids(c), [])
  await c.close()

  await buildAgain('0'.repeat(32))
  const none = await opened(options)
  const {supported, reason} = await none.call('plugin.info')
  assert.equal(supported, false)
  await none.refused('plugin.load', {code: small('a')}, /./, 'Unsupported')
  assert.ok(reason.length > 10)
  await none.run('ubertopo.complex.box')
  await none.close()
  /* Only the link: never what it leads to. */
  unlinkSync(pluginBuilds(copy))
  rmSync(folder, {recursive: true, force: true, maxRetries: 20, retryDelay: 50})
})
