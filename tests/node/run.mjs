// The ctest forgedcc_smoke: forgedcc.node under plain Node, through coredcc's TS layer. The steps
// are those of coredcc's tests/wasm/run.mjs. tools/bundle-ts.mjs has those that tools/headless.mjs needs too.
//
//   node run.mjs --addon <forgedcc.node> [--out <scratch dir>] [--suites a.test.ts,b.test.ts]
//                [--prepare | --prepared <scratch dir of a run with --prepare>]
//
// 1. generates the bindings' TS with coredcc's generator, run against the addon;
// 2. generates the document's typed paths (gen-paths: gen_paths.ts writes <out>/gen/forgedcc/paths.ts);
// 3. type-checks them with coredcc's TS layer, forgedcc's and UberTopo's TS libraries and the suites;
// 4. bundles the suites with esbuild, and runs them under node:test.
// ctest has several runs of suites, and steps 1 to 3 are the same for all of them. So the ctest forgedcc_ts does them once
// with --prepare, for every suite in this folder, and the others are given its folder with --prepared.
// --suites picks some suites (forgedcc_script_geometry runs the geometry ones); the default is the smoke set.
// Exits 77 (a ctest skip) when the dev dependencies aren't installed (`npm ci` here). A skip or a
// todo inside the suite fails the run.
// A step that hangs is stopped here, before ctest's own limit (300 s) would end it without a word. For the
// suite, hang.mjs first prints the case it is in and writes a minidump of each process to <out>/hang.
import {spawn} from 'node:child_process'
import {existsSync, mkdirSync, readdirSync, readFileSync, rmSync, writeFileSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {dirname, join, resolve} from 'node:path'
import {fileURLToPath} from 'node:url'
import {parseArgs} from 'node:util'

import {bundle as bundleTs, compilerOptions, forgedccTs, generateBindings, installed, root, run, tsc} from '../../tools/bundle-ts.mjs'
import {reportHang} from './hang.mjs'

const here = dirname(fileURLToPath(import.meta.url))
const smokeSuites = ['smoke.test.ts', 'network.test.ts', 'image.test.ts', 'uv.test.ts', 'scatter.test.ts', 'script_geometry.test.ts']

const {values: opts} = parseArgs({
  options: {addon: {type: 'string'}, out: {type: 'string'}, suites: {type: 'string'}, prepare: {type: 'boolean'}, prepared: {type: 'string'}},
})
const suites = opts.prepare
  ? readdirSync(here).filter((f) => f.endsWith('.test.ts'))
  : opts.suites ? opts.suites.split(',').filter((s) => s) : smokeSuites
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
const gen = join(opts.prepared ? resolve(opts.prepared) : out, 'gen')
if (!opts.prepared) {
  rmSync(gen, {recursive: true, force: true})
}
mkdirSync(opts.prepared ? out : gen, {recursive: true})

/* Seconds. The suite gets what is left of ctest's 300 once the steps before it are done, less 30 for the hang report.
 * On a busy CI runner, with --full, the steps took 50 s and the smoke suite more than 150 s (run 51447683535). */
const ctestLimit = 300
const reportTime = 30
if (!installed()) {
  console.error(`skipped: missing dev dependencies; run "npm ci" in ${here}`)
  process.exit(77)
}
/* The MCP client has CommonJS packages in it, which ask for Node's own modules with require. */
const withRequire = "--banner:js=import {createRequire as makeRequire} from 'node:module'; const require = makeRequire(import.meta.url);"
const bundle = (entry, outfile) => bundleTs(entry, outfile, gen, 'inherit', [withRequire])

/* Steps 1 to 3. */
function prepare() {
  console.log('== generating the bindings TS')
  if (generateBindings(addonPath, gen, out) !== 0) {
    process.exit(1)
  }

  console.log('== gen-paths')
  const pathsBundle = join(out, 'gen_paths.mjs')
  if (bundle(join(here, 'gen_paths.ts'), pathsBundle) !== 0 || run([pathsBundle, addonPath, join(gen, 'forgedcc', 'paths.ts')]) !== 0) {
    process.exit(1)
  }

  console.log('== tsc: generated TS + coredcc TS layer + forgedcc and UberTopo TS + suites')
  const headless = ['front.ts', 'mcp/serve.ts', 'worker.ts'].map((f) => join(root, 'source/forgedcc/ts/headless', f))
  const pluginBuild = join(root, 'source/forgedcc/ts/plugin_build.ts')
  const tsconfig = join(out, 'tsconfig.json')
  writeFileSync(
    tsconfig,
    JSON.stringify(
      {
        compilerOptions: compilerOptions(gen),
        files: [forgedccTs, pluginBuild, ...headless, ...suites.map((s) => join(here, s))],
        include: [join(gen, '**', '*.ts')],
      },
      null,
      2
    )
  )
  if (run([tsc, '-p', tsconfig]) !== 0) {
    process.exit(1)
  }
}

if (opts.prepared) {
  if (!existsSync(join(gen, 'forgedcc', 'paths.ts'))) {
    console.error(`${opts.prepared} has no generated TypeScript; run this with --prepare --out ${opts.prepared} first`)
    process.exit(1)
  }
} else {
  prepare()
}
if (opts.prepare) {
  process.exit(0)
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
  {stdio: 'inherit', env: {...process.env, FORGEDCC_ADDON: addonPath, FORGEDCC_PROGRESS: progress, FORGEDCC_ROOT: root, FORGEDCC_OUT: out}}
)
const suiteLimit = Number(process.env.FORGEDCC_SMOKE_LIMIT ?? Math.max(60, Math.floor(ctestLimit - reportTime - process.uptime())))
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
