/**
 * C++ plugins of forgedcc by script (docs/plugins.md): plugins/poke.cc is compiled for the image that the test loads, loaded, run on
 * a complex, replaced and removed, and the undo steps of every version keep working. Where this build of forgedcc can't load plugins
 * (another compiler or configuration), it says so and why.
 */
import assert from 'node:assert/strict'
import {copyFileSync, existsSync, mkdirSync, readFileSync, writeFileSync} from 'node:fs'
import {basename, join} from 'node:path'
import {test, type TestContext} from 'node:test'

import * as cdcc from 'coredcc-script'
import {loadPlugin, plugins, removePlugin, ScriptError, StatusCode, type Context} from 'coredcc-script'
import {box, listColumns, topology, undoGroup} from 'forgedcc-script'
import {buildPlugin, pluginBuilds, pluginDescription} from 'forgedcc-script/plugin_build.ts'

import {addonPath, gpu, hostOf, open, renderer, rendered, settings} from './support.ts'

/* Set by tests/CMakeLists.txt: whether this image was built to load plugins. */
const expected = process.env.FORGEDCC_PLUGINS === '1'
/* Only the first case is for the other builds. They aren't skipped there, because run.mjs refuses skips. */
const pluginTest = (name: string, fn: (t: TestContext) => Promise<void>) => void (expected && test(name, fn))

const poke = readFileSync(join(process.env.FORGEDCC_ROOT as string, 'tests/node/plugins/poke.cc'), 'utf8')
const sources = join(process.env.FORGEDCC_OUT as string, 'plugins')
mkdirSync(sources, {recursive: true})

/** A file with the text of poke.cc, as version @p n. */
const source = (n: number) => {
  const path = join(sources, `poke${n}.cc`)
  const text = poke.replace('#define VERSION 1', `#define VERSION ${n}`)
  if (!existsSync(path) || readFileSync(path, 'utf8') !== text) writeFileSync(path, text)
  return path
}
const built = async (n: number) => {
  const build = await buildPlugin(addonPath, {path: source(n), id: 'mytools'})
  assert.ok(build.ok, build.output)
  assert.deepEqual(build.diagnostics, [])
  return build
}
const refused = (code: StatusCode, text: RegExp) => (e: unknown) => {
  assert.ok(e instanceof ScriptError, String(e))
  assert.equal(StatusCode[e.code], StatusCode[code], e.message)
  assert.match(e.message, text)
  return true
}

const counts = (ctx: Context) => (['vert', 'edge', 'face'] as const).map((kind) => topology(ctx, 'Box').count(kind))
const PLAIN = [8, 12, 6]
const ONCE = [9, 16, 9]
const TWICE = [10, 20, 12]
const heights = (ctx: Context) => [...topology(ctx, 'Box').verts()].map((v) => v.position()[2]).sort((a, b) => a - b)
/** A box of edge 2, and its faces' keys: the bottom, the top, the walls. */
const makeBox = (ctx: Context) => {
  const keys = box(ctx, [2, 2, 2], {name: 'Box'}).faceKeys()
  assert.deepEqual(counts(ctx), PLAIN)
  return keys
}
const run = (ctx: Context, keys: string[], more: {height?: number; scale?: number} = {}) =>
  cdcc.run(ctx, 'mytools.poke', {block: cdcc.get(ctx, 'complexes["Box"]') as cdcc.Ref, keys, ...more})
/** The undos and redos since the last call, each with the version of the plugin whose code ran. */
let seen = 0
const calls = () => {
  const all = process.env.FORGEDCC_POKE_CALLS ?? ''
  const since = all.slice(seen).trim()
  seen = all.length
  return since
}
/** The key in a face's pointer, as `faceAt` gives it. */
const faceKey = (pointer: string) => /\.faces\["(\w+)"\]/.exec(pointer)?.[1] ?? pointer
const commandOf = (ctx: Context) => cdcc.apiCatalog(ctx).commands.find((c) => c.id === 'mytools.poke')

test('plugins: whether this build can load them, and why not', async () => {
  using session = open()
  const list = plugins(session.ctx)
  assert.equal(list.supported, expected, list.reason)
  assert.equal(existsSync(pluginDescription(addonPath)), expected)
  assert.deepEqual(list.plugins, [])
  if (expected) {
    assert.match(list.hostBuild ?? '', /^[0-9a-f]+$/)
    return
  }
  assert.ok(list.reason)
  assert.throws(() => loadPlugin(session.ctx, 'any.dll'), refused(StatusCode.Unsupported, /./))
  await assert.rejects(buildPlugin(addonPath, {path: source(1)}))
})

pluginTest('plugins: a command is compiled, loaded, run, undone and redone', async (t) => {
  using session = open()
  const ctx = session.ctx
  const keys = makeBox(ctx)
  const build = await built(1)
  assert.equal(build.id, 'mytools')
  assert.ok(build.dll.startsWith(pluginBuilds(addonPath)))
  const start = performance.now()
  const again = await built(1)
  t.diagnostic(`an unchanged plugin: ${(performance.now() - start).toFixed(1)} ms`)
  assert.equal(again.kept, true)
  assert.equal(again.dll, build.dll)

  const info = loadPlugin(ctx, build.dll)
  assert.deepEqual({...info, commands: [...info.commands].sort(), path: basename(info.path)}, {
    id: 'mytools',
    path: basename(build.dll),
    commands: ['mytools.area', 'mytools.poke'],
    parts: [],
    loads: 1,
  })
  assert.deepEqual(plugins(ctx).plugins, [info])
  assert.deepEqual(commandOf(ctx)?.inputs.map((i) => i.name), ['block', 'keys', 'ids', 'height'])

  run(ctx, [keys[1]])
  assert.deepEqual(counts(ctx), ONCE)
  assert.equal(heights(ctx).at(-1), 2.5)
  calls()
  cdcc.undo(ctx)
  assert.deepEqual(counts(ctx), PLAIN)
  /* a run that finds nothing to do and says so is no step, and leaves the redo */
  run(ctx, [keys[1]], {height: 0})
  assert.equal(cdcc.canUndo(ctx), true)
  cdcc.redo(ctx)
  assert.deepEqual(counts(ctx), ONCE)
  assert.equal(calls(), 'undo1 redo1')
  /* a function of a kit that forgedcc links */
  assert.equal(cdcc.run(ctx, 'mytools.area', {width: 3, height: 2}).area, 6)
})

pluginTest('plugins: a new version replaces the old one, whose steps keep their own code', async () => {
  using session = open()
  const ctx = session.ctx
  const keys = makeBox(ctx)
  loadPlugin(ctx, (await built(1)).dll)
  run(ctx, [keys[1]], {height: 0.25})
  assert.equal(loadPlugin(ctx, (await built(2)).dll).loads, 2)
  assert.deepEqual(commandOf(ctx)?.inputs.map((i) => i.name), ['block', 'keys', 'ids', 'height', 'scale'])
  assert.throws(() => cdcc.run(ctx, 'mytools.area', {width: 3, height: 2}), refused(StatusCode.NotFound, /mytools\.area/))

  /* the height is version 1's last used, and version 2 puts the corner inside */
  run(ctx, [keys[0]], {scale: 2})
  assert.deepEqual(counts(ctx), TWICE)
  assert.equal(heights(ctx)[4], 0.5)
  calls()
  cdcc.undo(ctx)
  assert.equal(calls(), 'undo2')
  assert.deepEqual(counts(ctx), ONCE)
  cdcc.undo(ctx)
  assert.equal(calls(), 'undo1')
  assert.deepEqual(counts(ctx), PLAIN)
  cdcc.redo(ctx)
  cdcc.redo(ctx)
  assert.equal(calls(), 'redo1 redo2')
  assert.deepEqual(counts(ctx), TWICE)
})

pluginTest('plugins: a column that a version added outlives it', async () => {
  using session = open()
  const ctx = session.ctx
  const keys = makeBox(ctx)
  const marked = () => listColumns(ctx, 'Box').some((c) => c.name === 'mytools.mark')
  loadPlugin(ctx, (await built(3)).dll)
  run(ctx, [keys[1]])
  assert.ok(marked())
  loadPlugin(ctx, (await built(1)).dll)
  run(ctx, [keys[2]])
  assert.deepEqual(counts(ctx), TWICE)
  assert.ok(marked())
  cdcc.undo(ctx)
  cdcc.undo(ctx)
  assert.equal(marked(), false)
  assert.deepEqual(counts(ctx), PLAIN)
  cdcc.redo(ctx)
  assert.ok(marked())
  assert.deepEqual(counts(ctx), ONCE)
})

pluginTest('plugins: after a removal the command is gone and its steps can be undone', async () => {
  using session = open()
  const ctx = session.ctx
  const keys = makeBox(ctx)
  loadPlugin(ctx, (await built(1)).dll)
  run(ctx, [keys[1]])
  removePlugin(ctx, 'mytools')
  assert.deepEqual(plugins(ctx).plugins, [])
  assert.equal(commandOf(ctx), undefined)
  assert.throws(() => run(ctx, [keys[2]]), refused(StatusCode.NotFound, /mytools\.poke/))
  assert.throws(() => removePlugin(ctx, 'mytools'), refused(StatusCode.NotFound, /mytools/))
  cdcc.undo(ctx)
  assert.deepEqual(counts(ctx), PLAIN)
  cdcc.redo(ctx)
  assert.deepEqual(counts(ctx), ONCE)
  assert.equal(loadPlugin(ctx, (await built(1)).dll).loads, 2)
  run(ctx, [keys[2]])
  assert.deepEqual(counts(ctx), TWICE)
})

pluginTest('plugins: an edit that UberTopo refuses changes nothing', async () => {
  using session = open()
  const ctx = session.ctx
  const keys = makeBox(ctx)
  loadPlugin(ctx, (await built(1)).dll)
  /* the corner comes out below the box */
  assert.throws(() => run(ctx, [keys[1]], {height: -3}), refused(StatusCode.FailedPrecondition, /mytools\.poke/))
  assert.deepEqual(counts(ctx), PLAIN)
  run(ctx, [keys[1]], {height: 0.5})
  assert.deepEqual(counts(ctx), ONCE)
})

pluginTest('plugins: an error in the source is reported with its line', async () => {
  const path = source(4)
  const line = readFileSync(path, 'utf8').split('\n').findIndex((l) => l.includes('height = nothing;')) + 1
  const build = await buildPlugin(addonPath, {path})
  assert.equal(build.ok, false)
  const error = build.diagnostics.find((d) => d.severity === 'error')
  assert.equal(error?.line, line)
  assert.equal(basename(error?.file ?? ''), 'poke4.cc')
  assert.match(error?.text ?? '', /nothing/)
})

pluginTest('plugins: one that was built for another build of forgedcc, and other files, are refused', async () => {
  using session = open()
  const ctx = session.ctx
  const {dll} = await built(1)
  const other = join(sources, 'other.dll')
  copyFileSync(dll, other)
  writeFileSync(`${other}.build`, `coredcc-plugin 1\n${'0'.repeat(32)}\n`)
  assert.throws(() => loadPlugin(ctx, other), refused(StatusCode.FailedPrecondition, /another build/))
  assert.throws(() => loadPlugin(ctx, join(sources, 'missing.dll')), ScriptError)
  assert.deepEqual(plugins(ctx).plugins, [])
  assert.equal(commandOf(ctx), undefined)
})

pluginTest('plugins: loading and removing wait for the end of an undo group', async () => {
  using session = open()
  const ctx = session.ctx
  const {dll} = await built(1)
  assert.throws(() => undoGroup(ctx, 'a group', () => loadPlugin(ctx, dll)), refused(StatusCode.Busy, /./))
  loadPlugin(ctx, dll)
  assert.throws(() => undoGroup(ctx, 'a group', () => removePlugin(ctx, 'mytools')), refused(StatusCode.Busy, /./))
  assert.equal(plugins(ctx).plugins.length, 1)
})

if (!gpu) pluginTest('plugins: what a plugin made is drawn', async (t) => {
  using session = open()
  const ctx = session.ctx
  const keys = makeBox(ctx)
  using s = settings(128, 128)
  s.view = 'top'
  s.frameAll = true
  s.faces = true
  const facesSeen = () => {
    using r = rendered(renderer()(hostOf(ctx), s))
    t.diagnostic(`adapter ${r.adapter}`)
    const found = new Set<string>()
    for (let y = 4; y < 128; y += 8) for (let x = 4; x < 128; x += 8) if (r.hit(x, y)) found.add(faceKey(r.faceAt(x, y)))
    return found
  }
  assert.deepEqual(facesSeen(), new Set([keys[1]]))
  loadPlugin(ctx, (await built(1)).dll)
  run(ctx, [keys[1]])
  const sides = facesSeen()
  assert.equal(sides.size, 4)
  assert.ok(!sides.has(keys[1]))
  cdcc.undo(ctx)
  assert.deepEqual(facesSeen(), new Set([keys[1]]))
})
