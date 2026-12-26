// Builds the spike beside a finished build of forgedcc_napi (native-clang, RelWithDebInfo): forgedcc.node again, with
// its symbols exported, and the plugins linked to it. Run it in the VS environment:
//   tools\devshell.cmd node spikes/plugins/build.mjs
import {spawnSync} from 'node:child_process'
import {copyFileSync, mkdirSync, readFileSync, rmSync, statSync, writeFileSync} from 'node:fs'
import {basename, dirname, join, resolve} from 'node:path'
import {fileURLToPath} from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const root = resolve(here, '../..')
const build = join(root, 'build/native-clang')
const out = join(root, 'build/plugin-spike')
mkdirSync(out, {recursive: true})

const sh = (exe, args, opts = {}) => {
  const t = performance.now()
  const r = spawnSync(exe, args, {cwd: build, encoding: 'utf8', maxBuffer: 1 << 30, ...opts})
  if (r.status !== 0) {
    console.error(basename(exe), 'failed', r.status, r.error?.message ?? '', (r.stdout + r.stderr).slice(-6000))
    process.exit(1)
  }
  return {out: r.stdout, ms: Math.round(performance.now() - t)}
}
const size = (f) => (statSync(f).size / 1e6).toFixed(2) + ' MB'
const split = (s) => (s.match(/(?:[^\s"]|"[^"]*")+/g) ?? []).map((a) => a.replace(/"([^"]*)"/g, '$1'))

const db = JSON.parse(sh('ninja', ['-f', 'build-RelWithDebInfo.ninja', '-t', 'compdb', '-x']).out)
const link = db.find((c) => /lld-link\.exe.*RelWithDebInfo\\forgedcc\.node/s.test(c.command)).command
const lib = split(link.slice(link.indexOf('lld-link.exe') + 12, link.indexOf('&&', link.indexOf('lld-link.exe'))))
const flagsOf = (source) => {
  const c = db.find((e) => e.file.replaceAll('/', '\\').endsWith(source) && e.command.includes('clang-cl.exe')).command
  return split(c.slice(c.indexOf('clang-cl.exe') + 12))
    .filter((a) => !/^(\/Fo|\/Fd|-clang:-M|-c$|--$)/.test(a) && !a.endsWith(source.split('\\').pop()))
    .map((a) => a.replaceAll('\\"', '"'))
}
const compile = (flags, source, obj, more = []) =>
  sh('clang-cl', [...flags, ...more, '-I' + here, '/Fo' + obj, '-c', '--', resolve(here, source)]).ms

/* every object of the static libraries of coredcc, UberTopo, litestl and forgedcc's host that the image links */
const libs = lib.filter((a) => a.endsWith('.lib') && /^(coredcc|extern\\UberTopo|source\\forgedcc\\RelWithDebInfo\\forgedcc_host|kits)/i.test(a))
const objs = libs.flatMap((l) => sh('llvm-ar', ['t', l]).out.split(/\r?\n/).filter((x) => x.endsWith('.obj')))
writeFileSync(join(out, 'objs.txt'), [...new Set(objs)].join('\n') + '\n')
const cmake = /[^"]*Microsoft\\CMake\\CMake\\bin\\cmake\.exe/.exec(link)[0]
const nm = sh('where', ['llvm-nm']).out.split(/\r?\n/)[0]
const def = join(out, 'exports.def')
rmSync(def, {force: true}) /* kept as it is when it is newer than the objects */
const tDef = sh(cmake, ['-E', '__create_def', def, join(out, 'objs.txt'), '--nm=' + nm]).ms
const names = readFileSync(def, 'utf8').split('\n').filter((x) => x.startsWith('\t'))
console.log(`exports: ${names.length} (${names.filter((n) => n.includes('DATA')).length} data) from ${objs.length} objects of ${libs.length} libraries, ${tDef} ms`)

const tHost = compile(flagsOf('source\\forgedcc\\napi\\addon.cc'), 'addon.cc', join(out, 'addon.obj'))
const node = join(out, 'forgedcc.node')
const args = lib
  .map((a) => (/addon\.cc\.obj$/.test(a) ? join(out, 'addon.obj') : a))
  .filter((a) => !/^\/(out|implib|pdb):/.test(a))
  .concat('/out:' + node, '/implib:' + join(out, 'forgedcc.lib'), '/pdb:' + join(out, 'forgedcc.pdb'), '/def:' + def)
writeFileSync(join(out, 'link.rsp'), args.map((a) => `"${a}"`).join('\n'))
const tLink = sh('lld-link', ['@' + join(out, 'link.rsp')]).ms
const plain = join(build, 'source/forgedcc/RelWithDebInfo')
for (const f of ['forgedcc_dawn.dll', 'dxcompiler.dll', 'dxil.dll', 'slang-compiler.dll']) copyFileSync(join(plain, f), join(out, f))
console.log(`forgedcc.node: ${size(join(plain, 'forgedcc.node'))} as built, ${size(node)} with exports; import library ${size(join(out, 'forgedcc.lib'))}; compiled in ${tHost} ms, linked in ${tLink} ms`)

const flags = flagsOf('host\\box.cc')
const pch = ['/Fp' + join(out, 'plugin.pch')]
const tPch = compile(flags, 'pch.cc', join(out, 'pch.obj'), ['/Ycpch.h', ...pch])
console.log(`precompiled header: ${size(join(out, 'plugin.pch'))} in ${tPch} ms`)
for (const v of [1, 2, 3, 4]) {
  const obj = join(out, `poke${v}.obj`)
  const dll = join(out, `poke${v}.dll`)
  const plain = v === 1 ? compile(flags, 'poke.cc', obj, ['-DPOKE_VERSION=1']) : 0
  /* a macro on the command line would have to be the precompiled header's too */
  const source = join(out, `poke${v}.cc`)
  writeFileSync(source, `#include "pch.h"\n#define POKE_VERSION ${v}\n#include "poke.cc"\n`)
  const c = compile(flags, source, obj, ['/Yupch.h', ...pch])
  const l = sh('lld-link', ['/nologo', '/dll', '/debug', '/machine:x64', obj, join(out, 'pch.obj'), join(out, 'forgedcc.lib'), '/out:' + dll, '/pdb:' + dll.replace('.dll', '.pdb')]).ms
  console.log(`poke${v}.dll: ${size(dll)}, compiled in ${c} ms${plain ? ` (${plain} without the precompiled header)` : ''}, linked in ${l} ms`)
}
