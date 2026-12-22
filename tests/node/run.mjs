// The ctest forgedcc_smoke: forgedcc.node under plain Node, through coredcc's TS layer. The steps
// are those of coredcc's tests/wasm/run.mjs, with litestl's TS runtime taken from the litestl the
// image is built with (UberTopo's), not coredcc's own extern/litestl.
//
//   node run.mjs --addon <forgedcc.node> [--out <scratch dir>] [--suites a.test.ts,b.test.ts]
//
// 1. generates the bindings' TS with coredcc's generator, run against the addon;
// 2. generates the document's typed paths (gen-paths: gen_paths.ts writes <out>/gen/forgedcc/paths.ts);
// 3. type-checks them with coredcc's TS layer, forgedcc's and UberTopo's TS libraries and the suites;
// 4. bundles the suites with esbuild, and runs them under node:test.
// --suites picks some suites (forgedcc_script_geometry runs the geometry ones); the default is the smoke set.
// Exits 77 (a ctest skip) when the dev dependencies aren't installed (`npm ci` here). A skip or a
// todo inside the suite fails the run.
// A step that hangs is stopped here, before ctest's own limit (300 s) would end it without a word. For the
// suite, hang.mjs first prints the case it is in and writes a minidump of each process to <out>/hang.
import {spawn, spawnSync} from 'node:child_process'
import {existsSync, mkdirSync, readFileSync, rmSync, writeFileSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {dirname, join, resolve} from 'node:path'
import {fileURLToPath} from 'node:url'
import {parseArgs} from 'node:util'

import {reportHang} from './hang.mjs'

const here = dirname(fileURLToPath(import.meta.url))
const root = resolve(here, '../..')
const runtime = join(root, 'extern/UberTopo/source/litestl/binding/typescriptRuntime/index.ts')
const coredccTs = join(root, 'extern/coredcc/source/coredcc/bind/ts')
const script = join(coredccTs, 'index.ts')
const genPaths = join(coredccTs, 'gen_paths.ts')
const genScript = join(coredccTs, 'gen.ts')
/* forgedcc's TS library and UberTopo's, which it re-exports (docs/plans/2026-12-22-script-geometry.md §3.9). */
const forgedccTs = join(root, 'source/forgedcc/ts/index.ts')
const ubertopoTs = join(root, 'extern/UberTopo/source/ubertopo/dcc/ts/index.ts')
const smokeSuites = ['smoke.test.ts', 'network.test.ts', 'image.test.ts', 'uv.test.ts', 'scatter.test.ts', 'script_geometry.test.ts']

const {values: opts} = parseArgs({options: {addon: {type: 'string'}, out: {type: 'string'}, suites: {type: 'string'}}})
const suites = opts.suites ? opts.suites.split(',').filter((s) => s) : smokeSuites
for (const s of suites) {
  if (!existsSync(join(here, s))) {
    console.error(`no suite ${s} in ${here}`)
    process.exit(2)
  }
}
if (!opts.addon) {
  console.error('usage: node run.mjs --addon <forgedcc.node> [--out <dir>]')
  process.exit(2)
}
const addonPath = resolve(opts.addon)
const out = resolve(opts.out ?? join(tmpdir(), 'forgedcc-smoke'))
const gen = join(out, 'gen')
rmSync(gen, {recursive: true, force: true})
mkdirSync(gen, {recursive: true})

const tools = {
  tsc: join(here, 'node_modules', 'typescript', 'bin', 'tsc'),
  esbuild: join(here, 'node_modules', 'esbuild-wasm', 'bin', 'esbuild'),
}
/* Seconds: a preparing step takes a few, the suite up to 40 on CI. */
const stepLimit = 60
const suiteLimit = Number(process.env.FORGEDCC_SMOKE_LIMIT ?? 150)
const run = (args, tries = 1) => {
  for (let i = 1; ; i++) {
    const r = spawnSync(process.execPath, args, {stdio: 'inherit', timeout: stepLimit * 1000})
    if (r.error) console.error(`${r.error.message}: ${args[0]} (limit ${stepLimit} s)`)
    if (r.error?.code !== 'ETIMEDOUT' || i >= tries) return r.status ?? 1
    console.error(`trying it again (${i + 1} of ${tries})`)
  }
}
if (!existsSync(tools.tsc) || !existsSync(tools.esbuild)) {
  console.error(`skipped: missing dev dependencies; run "npm ci" in ${here}`)
  process.exit(77)
}
const aliases = [
  `--alias:@litestl/typescript-runtime=${runtime}`,
  `--alias:coredcc-script/gen_paths.ts=${genPaths}`,
  `--alias:coredcc-script=${script}`,
  `--alias:coredcc-gen=${gen}`,
  `--alias:forgedcc-script=${forgedccTs}`,
  `--alias:ubertopo-dcc=${ubertopoTs}`,
]
/* Twice: esbuild-wasm sometimes gets stuck on CI (docs/debugging.md, "forgedcc_smoke times out in esbuild"). */
const bundle = (entry, outfile) =>
  run(
    [
      tools.esbuild,
      entry, '--bundle', '--platform=node', '--format=esm', '--target=node20',
      ...aliases, `--outfile=${outfile}`, '--log-level=warning',
    ],
    2
  )

console.log('== generating the bindings TS')
const genBundle = join(out, 'gen.mjs')
/* The third argument names a WASM module's manager export; an addon ignores it. */
if (bundle(genScript, genBundle) !== 0 || run([genBundle, addonPath, gen, 'unused']) !== 0) {
  process.exit(1)
}

console.log('== gen-paths')
const pathsBundle = join(out, 'gen_paths.mjs')
if (bundle(join(here, 'gen_paths.ts'), pathsBundle) !== 0 || run([pathsBundle, addonPath, join(gen, 'forgedcc', 'paths.ts')]) !== 0) {
  process.exit(1)
}

console.log('== tsc: generated TS + coredcc TS layer + forgedcc and UberTopo TS + suites')
const tsconfig = join(out, 'tsconfig.json')
writeFileSync(
  tsconfig,
  JSON.stringify(
    {
      compilerOptions: {
        target: 'ES2022',
        module: 'ESNext',
        moduleResolution: 'bundler',
        strict: true,
        noEmit: true,
        skipLibCheck: true,
        isolatedModules: true,
        allowImportingTsExtensions: true,
        lib: ['ES2022', 'DOM', 'ESNext.Disposable'],
        types: ['node'],
        typeRoots: [join(here, 'node_modules', '@types')],
        paths: {
          '@litestl/typescript-runtime': [runtime],
          'coredcc-script': [script],
          'coredcc-script/gen_paths.ts': [genPaths],
          'coredcc-gen/*': [join(gen, '*')],
          'forgedcc-script': [forgedccTs],
          'ubertopo-dcc': [ubertopoTs],
        },
      },
      files: [forgedccTs, ...suites.map((s) => join(here, s))],
      include: [join(gen, '**', '*.ts')],
    },
    null,
    2
  )
)
if (run([tools.tsc, '-p', tsconfig]) !== 0) {
  process.exit(1)
}

console.log('== suite')
const mjs = (s) => join(out, s.replace(/\.ts$/, '.mjs'))
if (suites.some((s) => bundle(join(here, s), mjs(s)) !== 0)) {
  process.exit(1)
}
const tap = join(out, 'results.tap')
const progress = join(out, 'progress.txt')
const hang = join(out, 'hang')
rmSync(hang, {recursive: true, force: true})
writeFileSync(progress, '')
const suite = spawn(
  process.execPath,
  ['--test', '--test-reporter=spec', '--test-reporter-destination=stdout', '--test-reporter=tap', `--test-reporter-destination=${tap}`, ...suites.map(mjs)],
  {stdio: 'inherit', env: {...process.env, FORGEDCC_ADDON: addonPath, FORGEDCC_PROGRESS: progress}}
)
const watchdog = setTimeout(() => {
  console.error(`the suite is still running after ${suiteLimit} s`)
  reportHang(suite.pid, progress, hang, addonPath)
  process.exit(1)
}, suiteLimit * 1000)
const status = await new Promise((done) => {
  suite.on('error', (e) => (console.error(e.message), done(1)))
  suite.on('exit', (code) => done(code ?? 1))
})
clearTimeout(watchdog)
/* A todo is a skip that passes: both fail the run. */
const summary = readFileSync(tap, 'utf8')
for (const [kind, re] of [['skipped', /^# skipped (\d+)/m], ['todo', /^# todo (\d+)/m]]) {
  const n = Number(re.exec(summary)?.[1] ?? NaN)
  if (status === 0 && n !== 0) {
    console.error(Number.isNaN(n) ? `no ${kind} count in ${tap}` : `${n} tests were ${kind}: that is a failure here`)
    process.exit(1)
  }
}
process.exit(status)
