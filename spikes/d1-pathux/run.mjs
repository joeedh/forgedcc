// The D1 spike: path.ux's widgets under Node on a real coredcc document (see spike.ts).
//
//   node run.mjs --addon <forgedcc.node> --pathux <path.ux checkout> [--out <scratch dir>]
//
// The addon must be built from this repository's coredcc pin, and not in Debug. The submodules must be checked out,
// or --root names a forgedcc checkout where they are. path.ux supplies esbuild and happy-dom.
import {spawnSync} from 'node:child_process'
import {mkdirSync, rmSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {dirname, join, resolve} from 'node:path'
import {fileURLToPath, pathToFileURL} from 'node:url'
import {parseArgs} from 'node:util'

const here = dirname(fileURLToPath(import.meta.url))
const {values: opts} = parseArgs({
  options: {addon: {type: 'string'}, pathux: {type: 'string'}, out: {type: 'string'}, root: {type: 'string'}},
})
if (!opts.addon || !opts.pathux) {
  console.error('usage: node run.mjs --addon <forgedcc.node> --pathux <path.ux checkout> [--out <dir>] [--root <dir>]')
  process.exit(2)
}
const root = resolve(opts.root ?? join(here, '../..'))
const pathux = resolve(opts.pathux)
const addon = resolve(opts.addon)
const out = resolve(opts.out ?? join(tmpdir(), 'forgedcc-d1-spike'))
const gen = join(out, 'gen')
rmSync(gen, {recursive: true, force: true})
mkdirSync(gen, {recursive: true})

const coredccTs = join(root, 'extern/coredcc/source/coredcc/bind/ts')
const run = (args) => {
  const {status} = spawnSync(process.execPath, args, {stdio: 'inherit'})
  if (status !== 0) process.exit(status ?? 1)
}
const bundle = (entry, outfile) =>
  run([
    join(pathux, 'node_modules/esbuild/bin/esbuild'),
    entry, '--bundle', '--platform=node', '--format=esm', '--target=es2022', '--log-level=error',
    `--alias:@litestl/typescript-runtime=${join(root, 'extern/UberTopo/source/litestl/binding/typescriptRuntime/index.ts')}`,
    `--alias:coredcc-script/gen_paths.ts=${join(coredccTs, 'gen_paths.ts')}`,
    `--alias:coredcc-script=${join(coredccTs, 'index.ts')}`,
    `--alias:coredcc-gen=${gen}`,
    `--alias:pathux=${join(pathux, 'scripts')}`,
    `--outfile=${outfile}`,
  ])

bundle(join(coredccTs, 'gen.ts'), join(out, 'gen.mjs'))
run([join(out, 'gen.mjs'), addon, gen, 'unused'])
bundle(join(here, 'spike.ts'), join(out, 'spike.mjs'))

// path.ux's modules define custom elements as they load, so the DOM comes first
const {GlobalWindow} = await import(pathToFileURL(join(pathux, 'node_modules/happy-dom/lib/index.js')).href)
const window = new GlobalWindow({url: 'http://localhost/'})
for (let o = window; o && o !== Object.prototype; o = Object.getPrototypeOf(o)) {
  for (const name of Object.getOwnPropertyNames(o)) {
    if (name in globalThis || name === 'constructor') continue
    const value = window[name]
    const bound = typeof value === 'function' && !value.prototype ? value.bind(window) : value
    Object.defineProperty(globalThis, name, {value: bound, writable: true, configurable: true})
  }
}
for (const name of ['Event', 'EventTarget', 'CustomEvent', 'MessageEvent']) globalThis[name] = window[name]
globalThis.window = globalThis
globalThis.addEventListener = window.addEventListener.bind(window)
globalThis.removeEventListener = window.removeEventListener.bind(window)
globalThis.dispatchEvent = window.dispatchEvent.bind(window)

process.env.FORGEDCC_ADDON = addon
await import(pathToFileURL(join(out, 'spike.mjs')).href)
process.exit(process.exitCode ?? 0)
