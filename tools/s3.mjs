#!/usr/bin/env node
// Spike S3 (docs/plans/2026-12-01-s3-one-native-image.md): configures, builds and tests one preset of
// the one native image, and writes build/s3/<preset>.txt.
//
//   node tools/s3.mjs native-clang-debug|native-clang-release|... [--full] [--jobs N] [--test-jobs N] [--skip-build] [--skip-deps] [--part build|K/N]
//
// - Leaves out the tests labelled `long` (UberTopo's slow ones) unless --full is given. CI gives it.
// - With --part build, runs only the tests that need the compiler, Node or the build tree. With --part 1/2, builds nothing
//   and runs the first half of the others, on the programs of a build from another machine (tools/s3/parts.mjs).
// - Installs the script tests' dependencies: tests/node (npm ci), and in the coredcc submodule
//   tests/wasm (npm ci) and apps/testapp (pnpm install). Those write only ignored files there; the
//   run checks that the submodule's `git status` stays clean.
// - Waits for 6 GB of free memory before building (other repositories build on this machine).
// - Judges ctest's JUnit as coredcc's gate does: a test that didn't run is a failure, and the
//   required tests must exist. Tests compile only in RelWithDebInfo (docs/plans/2026-12-16-tests-only-in-relwithdebinfo.md):
//   the Debug preset builds and runs only DEBUG_TESTS (the write guard's death cases).
// - The tests that use coredcc's own extern/litestl run first without it, and then, if they failed,
//   again with it initialized at coredcc's gitlink. The report says which.
import {spawnSync} from 'node:child_process'
import {appendFileSync, copyFileSync, existsSync, mkdirSync, readdirSync, readFileSync, rmSync, statSync, writeFileSync} from 'node:fs'
import {freemem} from 'node:os'
import path from 'node:path'
import {fileURLToPath} from 'node:url'
import {parseArgs} from 'node:util'
import {fpReport} from './fp-report.mjs'
import {parsePart, testsOf} from './s3/parts.mjs'

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..')
const {values: opts, positionals} = parseArgs({
  allowPositionals: true,
  options: {
    full: {type: 'boolean', default: false},
    jobs: {type: 'string', default: '4'},
    'test-jobs': {type: 'string', default: '4'},
    'skip-build': {type: 'boolean', default: false},
    'skip-deps': {type: 'boolean', default: false},
    part: {type: 'string'},
  },
})
const preset = positionals[0]
const part = opts.part === undefined ? null : parsePart(opts.part)
if (!/^native-(clang|msvc)-(debug|release)$/.test(preset ?? '') || (opts.part !== undefined && (!part || preset.endsWith('-debug')))) {
  console.error('usage: node tools/s3.mjs native-(clang|msvc)-(debug|release) [--full] [--jobs N] [--test-jobs N] [--skip-build] [--skip-deps] [--part build|K/N]')
  process.exit(2)
}
const configure = preset.replace(/-(debug|release)$/, '')
const config = preset.endsWith('-debug') ? 'Debug' : 'RelWithDebInfo'
/* Another machine built the programs: no compiler, dependencies or build tree here, and no report on them. */
const borrowed = part !== null && !part.build
const label = preset + (part ? `-part-${opts.part.replace('/', 'of')}` : '')
const buildDir = path.join(root, 'build', configure)
const out = path.join(root, 'build', 's3')
mkdirSync(out, {recursive: true})
/* One run at a time: a run initializes coredcc's own extern/litestl, which another run's tests
 * would then see half cloned. */
const lock = path.join(out, 's3.lock')
try {
  writeFileSync(lock, `${process.pid} ${preset}\n`, {flag: 'wx'})
} catch {
  const [pid, other] = readFileSync(lock, 'utf8').trim().split(' ')
  let alive = false
  try {
    process.kill(Number(pid), 0)
    alive = true
  } catch {}
  if (alive) {
    console.error(`[s3] another run (${other}, pid ${pid}) holds ${path.relative(root, lock)}; wait for it`)
    process.exit(1)
  }
  writeFileSync(lock, `${process.pid} ${preset}\n`)
}
process.on('exit', () => rmSync(lock, {force: true}))
const log = path.join(out, `${label}.log`)
writeFileSync(log, '')
const coredcc = path.join(root, 'extern', 'coredcc')

/* Tests that used coredcc's own extern/litestl before coredcc d8eec30. If one fails, the run tries
 * it again with that litestl initialized, and the report says so. */
const SECOND_LITESTL = ['spike_napi', 'testapp_napi']
const DEBUG_TESTS = ['test_dcc_guard']
const REQUIRED = [
  'host_kits', 'napi_load', 'spike_napi', 'napi_load_nw', 'testapp_napi', 'forgedcc_smoke',
  'forgedcc_script_geometry', 'forgedcc_plugins', 'forgedcc_headless', 'forgedcc_headless_plugins', 'forgedcc_mcp',
  'forgedcc_mcp_plugins', 's2_wgsl', 's2_dawn', 'gpu', 'render_world_mat4', 'render_world_bounds',
  'render_world_meshes', 'render_world_validate', 'render_world_view', 'render_world_shadow', 'render_world_frame',
  'render_extract_mesh', 'render_extract_versions', 'render_extract_objects', 'render_extract_materials',
  'render_extract_lights', 'render_extract_reading', 'renderkit_kit', 'renderkit_material', 'renderkit_discard',
  'renderkit_save', 'renderkit_assign', 'renderkit_duplicate', 'renderkit_light', 'renderkit_camera',
  'renderkit_network', 'renderkit_nodes', 'renderkit_newNetwork', 'renderkit_scan', 'renderkit_scan_planted',
  'render_basics', 'scene_pictures', 'network_compile', 'network_kept', 'network_pictures', 'network_nodes',
  'render_rules', 'render_programs', 'environment_hdr', 'environment_sh', 'environment_fit', 'environment_prepare',
  'test_dcc_build', 'test_dcc_commands', 'test_dcc_random', 'test_dcc_guard', 'test_dcc_datapath']

const report = []
const note = (line) => {
  console.log(`[s3] ${line}`)
  report.push(line)
}

function run(exe, args, {cwd = root, devshell = false, allowFail = false} = {}) {
  const [cmd, list] = devshell ? ['cmd.exe', ['/c', path.join(root, 'tools', 'devshell.cmd'), exe, ...args]] : [exe, args]
  /* The build cache's launcher sets these itself; the caller's would be for another server. */
  const env = Object.fromEntries(Object.entries(process.env).filter(([k]) => !/^SCCACHE_/i.test(k)))
  env.MSYS_NO_PATHCONV = '1'
  const r = spawnSync(cmd, list, {cwd, env, encoding: 'utf8', maxBuffer: 1 << 28, shell: !devshell && process.platform === 'win32'})
  const text = (r.stdout ?? '') + (r.stderr ?? '')
  writeFileSync(log, `\n> ${exe} ${args.join(' ')}\n${text}`, {flag: 'a'})
  if (r.status !== 0 && !allowFail) {
    console.error(text.split('\n').slice(-40).join('\n'))
    throw new Error(`${exe} ${args.slice(0, 3).join(' ')} exited ${r.status} (log: ${path.relative(root, log)})`)
  }
  return {status: r.status, text}
}

function waitForMemory() {
  const need = 6 * 1024 ** 3
  for (;;) {
    const free = freemem()
    if (free >= need) return
    console.log(`[s3] ${(free / 1024 ** 3).toFixed(1)} GB free, waiting for 6`)
    Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 60_000)
  }
}

const unescape = (s) =>
  s.replace(/&(lt|gt|quot|apos|amp);/g, (_, e) => ({lt: '<', gt: '>', quot: '"', apos: "'", amp: '&'})[e])

/** Each test's status in a ctest JUnit file: "run" passed, "notrun" skipped or missing, "fail". */
function statuses(junitFile) {
  const map = new Map()
  for (const [, attrs] of readFileSync(junitFile, 'utf8').matchAll(/<testcase\b([^>]*)>/g)) {
    const of = (key) => unescape(new RegExp(`\\b${key}="([^"]*)"`).exec(attrs)?.[1] ?? '')
    map.set(of('name'), of('status') || 'no status')
  }
  return map
}

/* ctest beside the cmake that configured the build, run directly: through cmd.exe (devshell)
 * a regex's | is a pipe. */
const ctestExe = () => {
  const cache = readFileSync(path.join(buildDir, 'CMakeCache.txt'), 'utf8')
  return path.join(path.dirname(/CMAKE_COMMAND:INTERNAL=(.*)/.exec(cache)[1].trim()), 'ctest.exe')
}

/* The VS environment, for tests that configure and build a project of their own (ninja, cl). */
let vsEnv = null
const devshellEnv = () => {
  if (!vsEnv) {
    const text = run('set', [], {devshell: true}).text
    vsEnv = {}
    for (const line of text.split(/\r?\n/)) {
      const i = line.indexOf('=')
      if (i > 0) vsEnv[line.slice(0, i)] = line.slice(i + 1)
    }
    for (const k of Object.keys(vsEnv)) if (/^SCCACHE_/i.test(k)) delete vsEnv[k]
  }
  return vsEnv
}

function ctest(junit, extra) {
  rmSync(junit, {force: true})
  const r = spawnSync(ctestExe(), ['--test-dir', buildDir, '-C', config, '--output-on-failure', '-j', opts['test-jobs'], '--output-junit', junit, ...extra],
    {cwd: root, encoding: 'utf8', maxBuffer: 1 << 28, env: devshellEnv()})
  writeFileSync(log, `\n> ctest ${extra.join(' ')}\n${(r.stdout ?? '') + (r.stderr ?? '')}`, {flag: 'a'})
  if (!existsSync(junit)) throw new Error(`ctest wrote no results (log: ${path.relative(root, log)})`)
  return statuses(junit)
}

/** The names of the tests labelled `long`. */
function longTests() {
  const r = spawnSync(ctestExe(), ['--test-dir', buildDir, '-C', config, '-N', '-L', '^long$'], {cwd: root, encoding: 'utf8', env: devshellEnv()})
  if (r.status !== 0) throw new Error(`ctest couldn't list the long tests: ${r.stderr}`)
  return new Set([...r.stdout.matchAll(/^\s*Test\s+#\d+: (\S+)/gm)].map((m) => m[1]))
}

/** Every test, as ctest lists it: its name, command and properties. */
function allTests() {
  const r = spawnSync(ctestExe(), ['--test-dir', buildDir, '-C', config, '--show-only=json-v1'],
    {cwd: root, encoding: 'utf8', maxBuffer: 1 << 28, env: devshellEnv()})
  if (r.status !== 0) throw new Error(`ctest couldn't list the tests: ${r.stderr}`)
  return JSON.parse(r.stdout).tests
}

const t0 = Date.now()
if (!opts['skip-deps'] && !borrowed) {
  run('npm', ['ci', '--no-audit', '--no-fund'], {cwd: path.join(root, 'tests', 'node')})
  run('npm', ['ci', '--no-audit', '--no-fund'], {cwd: path.join(coredcc, 'tests', 'wasm')})
  run('pnpm', ['install', '--frozen-lockfile'], {cwd: path.join(coredcc, 'apps', 'testapp')})
}

if (!opts['skip-build'] && !borrowed) {
  run('cmake', ['--preset', configure], {devshell: true})
  waitForMemory()
  const b0 = Date.now()
  run('cmake', ['--build', buildDir, '--config', config, '-j', opts.jobs], {devshell: true})
  note(`build: ${((Date.now() - b0) / 60000).toFixed(1)} min with ${opts.jobs} jobs`)
}
/* For the workflow's jobs that run the other parts. */
if (part?.build && process.env.GITHUB_OUTPUT) appendFileSync(process.env.GITHUB_OUTPUT, 'built=true\n')

const addon = path.join(buildDir, 'source', 'forgedcc', config, 'forgedcc.node')
note(`forgedcc.node: ${existsSync(addon) ? `${(readFileSync(addon).length / 1024 ** 2).toFixed(1)} MB` : 'MISSING'}`)

/* 1. Everything, with coredcc's own extern/litestl as the plan leaves it: uninitialized. */
const filter = config === 'Debug' ? ['-R', `^(${DEBUG_TESTS.join('|')})$`] : opts.full ? [] : ['-LE', '^long$']
const long = filter[0] === '-LE' ? longTests() : new Set()
if (long.size) note(`without the ${long.size} tests labelled long (--full runs them)`)
if (config === 'Debug') note(`Debug: only ${DEBUG_TESTS.join(', ')} run (tests compile only in RelWithDebInfo)`)
/* An uploaded build has lost its empty folders. A test without its folder can't start, and gpu_hw below would pass for skipped. */
const every = part ? allTests() : null
for (const t of borrowed ? every : []) {
  const dir = t.properties?.find((p) => p.name === 'WORKING_DIRECTORY')?.value
  if (dir) mkdirSync(dir, {recursive: true})
}
/* The tests of the graphics card (`<case>_hw`) skip when there is none: one says so, and the others aren't started. */
let hardware = true
if (config !== 'Debug') {
  const card = ctest(path.join(out, `${label}-hardware.xml`), ['-R', '^gpu_hw$']).get('gpu_hw')
  hardware = card !== 'notrun'
  if (!hardware) {
    filter.push('-E', '_hw$')
    note('no graphics card (gpu_hw skipped): the _hw tests are left out, each case runs on WARP')
  }
}
/* A part: ctest gets the names in a file. */
let mine = null
if (part) {
  mine = testsOf(part, every, buildDir).filter((t) => (hardware || !/_hw$/.test(t.name)) && !long.has(t.name))
  if (!mine.length) throw new Error(`part ${opts.part} has no tests`)
  const names = path.join(out, `${label}-tests.txt`)
  writeFileSync(names, mine.map((t) => t.name).join('\n') + '\n')
  filter.push('--tests-from-file', names)
  note(`part ${opts.part}: ${mine.length} of ${every.length} tests`)
}
/* The compiled shaders that the tests keep (docs/building.md, "Test programs and their time"). */
const renderCache = () => {
  const folder = path.join(buildDir, 'render-cache')
  const files = existsSync(folder) ? readdirSync(folder) : []
  const bytes = files.reduce((sum, f) => sum + (statSync(path.join(folder, f), {throwIfNoEntry: false})?.size ?? 0), 0)
  return `${files.length} files, ${(bytes / 1024 ** 2).toFixed(1)} MB`
}
const keptBefore = renderCache()
/* What the tests' processes wait for shaders (source/forgedcc/gpu/compile_times.h), a file each. */
const timesDir = path.join(buildDir, 'compile-times')
rmSync(timesDir, {recursive: true, force: true})
mkdirSync(timesDir, {recursive: true})
devshellEnv().FORGEDCC_COMPILE_TIMES = timesDir
function compileTimes() {
  const parts = new Map(), tests = new Map()
  const add = (map, key, ms) => map.set(key, (map.get(key) ?? 0) + ms)
  const files = readdirSync(timesDir)
  for (const file of files) {
    const [folder, ...lines] = readFileSync(path.join(timesDir, file), 'utf8').split(/\r?\n/)
    const test = /[\\/]test-folders[\\/]([^\\/]+)/.exec(folder)?.[1] ?? path.basename(folder)
    for (const line of lines) {
      const [part, ms] = line.split(' ')
      if (!(Number(ms) > 0)) continue
      add(parts, part, Number(ms))
      add(tests, test, Number(ms))
    }
  }
  const list = (map) => [...map].sort((a, b) => b[1] - a[1]).slice(0, 12).map(([k, ms]) => `${k} ${(ms / 1000).toFixed(1)}`).join(', ')
  const total = [...parts.values()].reduce((sum, ms) => sum + ms, 0)
  return [`waiting for shaders, all processes added up (${files.length}): ${(total / 1000).toFixed(1)} s (${list(parts)})`, `  most in: ${list(tests)}`]
}
const c0 = Date.now()
const tests = ctest(path.join(out, `${label}.xml`), filter)
note(`ctest: ${((Date.now() - c0) / 60000).toFixed(1)} min for ${tests.size} tests, ${opts['test-jobs']} at once`)
note(`kept shaders: ${keptBefore} before the tests, ${renderCache()} after`)
compileTimes().forEach(note)
/* What every test printed: ctest's own output has only the failed ones'. */
const all = path.join(buildDir, 'Testing', 'Temporary', 'LastTest.log')
if (existsSync(all)) copyFileSync(all, path.join(out, `${label}-all.log`))
const second = existsSync(path.join(coredcc, 'extern', 'litestl', 'CMakeLists.txt'))
note(`coredcc's own extern/litestl: ${second ? 'initialized (a second checkout, not in the image)' : 'uninitialized'}`)

/* 2. If tests that need it failed, again with it, alone. */
const needed = SECOND_LITESTL.filter((n) => tests.has(n) && tests.get(n) !== 'run')
if (needed.length && !second) {
  note(`without coredcc's own litestl: ${needed.map((n) => `${n} ${tests.get(n)}`).join(', ')}`)
  run('git', ['-C', coredcc, 'submodule', 'update', '--init', 'extern/litestl'])
  const again = ctest(path.join(out, `${label}-second-litestl.xml`), ['-R', `^(${needed.join('|')})$`])
  for (const n of needed) tests.set(n, again.get(n) ?? 'missing')
  note(`with it (coredcc's gitlink, a second litestl checkout used by these tests only): ${needed.map((n) => `${n} ${tests.get(n)}`).join(', ')}`)
}

/* The judgement. */
const groups = {forgedcc: /^forgedcc_/, 'render kit': /^renderkit_/, 'GPU (S2)': /^s2_/, 'coredcc N-API': /napi/, 'UberTopo dcc': /^test_dcc_/}
const problems = []
/* Tests that read data kept only on the owner's machine skip (exit 77) when its variable is unset. */
const LOCAL_DATA = {test_blend_mesh: 'UBERTOPO_BLEND_DIR'}
for (const [name, status] of tests) {
  const variable = LOCAL_DATA[name]
  if (status === 'notrun' && variable && !process.env[variable]) {
    note(`${name}: skipped, as it should be without ${variable}`)
    tests.delete(name)
  } else if (status !== 'run') problems.push(`${name}: ${status === 'notrun' ? 'skipped, or could not run' : status}`)
}
/* coredcc registers these only with COREDCC_WERROR. */
if (/^COREDCC_WERROR:BOOL=ON$/m.test(readFileSync(path.join(buildDir, 'CMakeCache.txt'), 'utf8'))) REQUIRED.push('compile_fail_warning_probe', 'compile_ok_warning_probe', 'compile_fail_status_nodiscard', 'compile_ok_status_nodiscard')
else note('COREDCC_WERROR is off: warning_probe and status_nodiscard are not registered')
const known = every ? new Set(every.map((t) => t.name)) : tests
for (const name of config === 'Debug' ? DEBUG_TESTS : REQUIRED) if (!known.has(name) && !long.has(name)) problems.push(`${name}: there is no such test`)
for (const t of mine ?? []) if (!tests.has(t.name) && !(t.name in LOCAL_DATA)) problems.push(`${t.name}: ctest didn't start it`)
note(`tests: ${[...tests.values()].filter((s) => s === 'run').length} of ${tests.size} passed`)
for (const [g, re] of Object.entries(groups)) {
  const names = [...tests.keys()].filter((n) => re.test(n))
  note(`  ${g}: ${names.filter((n) => tests.get(n) === 'run').length} of ${names.length}`)
}
for (const p of problems) note(`  FAILED ${p}`)

/* test_dcc_guard's death cases compile only with the write guard (litestl AUTO: Debug). The machine that built says this
 * and the floating-point report. */
let fp = {failures: []}
if (!borrowed) {
  const guardTu = JSON.parse(readFileSync(path.join(buildDir, 'compile_commands.json'), 'utf8')).find(
    (e) => /test_dcc_guard\.cc$/.test(e.file) && e.output.includes(`/${config}/`))
  const guard = /LITESTL_WRITE_GUARD=(\d)/.exec(guardTu?.command ?? '')?.[1]
  note(`write guard in ${config}: ${guard === '1' ? 'on (test_dcc_guard ran its death cases)' : guard === '0' ? 'off (test_dcc_guard has no death cases here)' : 'unknown'}`)

  fp = fpReport(buildDir, config)
  for (const line of fp.lines) note(line)
}

const dirty = run('git', ['-C', coredcc, 'status', '--porcelain', '--ignore-submodules=none']).text.trim()
note(dirty ? `coredcc submodule: NOT clean after the run:\n${dirty}` : 'coredcc submodule: clean after the run')

const failed = problems.length > 0 || fp.failures.length > 0 || dirty !== ''
note(`took ${((Date.now() - t0) / 60000).toFixed(1)} min; S3 ${label}: ${failed ? 'FAILED' : 'passed'}`)
writeFileSync(path.join(out, `${label}.txt`), report.join('\n') + '\n')
process.exit(failed ? 1 : 0)
