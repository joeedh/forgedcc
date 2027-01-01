#!/usr/bin/env node
// forgedcc without a window, driven by the program that starts it: JSON-RPC 2.0 over stdin and stdout
// (docs/headless.md), or with --mcp as a server of tools for language models (docs/mcp.md).
//
//   node tools/headless.mjs [--mcp] [--prepare] [--addon <forgedcc.node>] [--log <file>] [--time-limit <seconds>]
//                           [--bundles <folder>]
//
// --mcp         speak the Model Context Protocol
// --http        with --mcp: serve it over HTTP on this port of 127.0.0.1, 0 for any, to clients that send
//               the token in FORGEDCC_MCP_TOKEN. stdin and stdout are then the parent's (docs/viewer.md)
// --prepare     only bundle the TypeScript, so that the next start is quick, and end
// --addon       the native image; by default this checkout's RelWithDebInfo build
// --log         where to write what forgedcc prints; by default a new file in the system's temporary folder
// --time-limit  how long a request may take before forgedcc's process is ended and started again; 120 by default
// --bundles     where the bundled TypeScript is kept; by default build/headless. A session that adds a bundle removes
//               those that no session has used for a day
//
// It bundles the TypeScript for the addon when no bundle of the same sources and addon is there yet. This process
// then becomes the front process, and starts the worker. stdout carries only answers: all else goes to stderr.
import {execFile, spawn} from 'node:child_process'
import {createHash, randomBytes} from 'node:crypto'
import {existsSync, mkdirSync, readdirSync, readFileSync, renameSync, rmSync, statSync, writeFileSync} from 'node:fs'
import * as nodeModule from 'node:module'
import {tmpdir} from 'node:os'
import {join, relative, resolve} from 'node:path'
import {pathToFileURL} from 'node:url'
import {parseArgs, promisify} from 'node:util'

import {bundle, generateBindings, installed, root, scriptApi, sources, testsNode} from './bundle-ts.mjs'

const usage =
  'usage: node tools/headless.mjs [--mcp] [--prepare] [--addon <forgedcc.node>] [--log <file>] [--time-limit <seconds>] [--bundles <folder>] [--http <port>]'
const fail = (message, code = 1) => {
  console.error(`forgedcc headless: ${message}`)
  process.exit(code)
}

function options() {
  try {
    const text = {type: 'string'}
    const flag = {type: 'boolean'}
    const all = {mcp: flag, prepare: flag, addon: text, log: text, 'time-limit': {...text, default: '120'}, bundles: text, http: text, help: flag}
    return parseArgs({options: all}).values
  } catch (e) {
    return fail(`${e.message}\n${usage}`, 2)
  }
}

function seconds(text) {
  const n = Number(text)
  /* Node's timers hold no more milliseconds than 2^31. */
  if (n > 0 && n <= 2_000_000) return n
  return fail(`--time-limit takes a number of seconds above 0 and up to 2000000, not '${text}'\n${usage}`, 2)
}

function findAddon(given) {
  if (given) return existsSync(given) ? resolve(given) : fail(`there is no ${resolve(given)}`)
  const built = ['native-clang', 'native-msvc'].map((preset) =>
    join(root, 'build', preset, 'source/forgedcc/RelWithDebInfo/forgedcc.node')
  )
  return (
    built.find((f) => existsSync(f)) ??
    fail(
      `this checkout has no RelWithDebInfo build. Build it (docs/building.md):\n` +
        `  tools\\devshell.cmd cmake --preset native-clang\n` +
        `  tools\\devshell.cmd cmake --build build/native-clang --config RelWithDebInfo --target forgedcc_napi -j 4\n` +
        `or name another with --addon.`
    )
  )
}

/** Names the bundle of these sources and this addon: the same sources give the same name in any order of checkouts. */
function bundleName(addon) {
  const hash = createHash('sha256')
  const files = (at) => (statSync(at).isDirectory() ? readdirSync(at).sort().flatMap((f) => files(join(at, f))) : [at])
  for (const f of sources.flatMap(files)) hash.update(`${relative(root, f)}\0`).update(readFileSync(f)).update('\0')
  const {size, mtimeMs} = statSync(addon)
  return hash.update(`${addon}\0${size}\0${mtimeMs}`).digest('hex').slice(0, 16)
}

/**
 * The folder with front.mjs, mcp.mjs, worker.mjs and script-api.json. A new folder is built under a temporary name and
 * then renamed, so a folder with the final name is always complete. When two sessions start at once, the one that
 * finishes second finds the folder already there and deletes its own copy.
 */
async function bundles(addon, folder) {
  const done = join(folder, bundleName(addon))
  if (existsSync(done)) return done
  removeUnused(folder)
  if (!installed()) fail(`the tools that bundle TypeScript are not installed: run "npm ci" in ${testsNode}`)
  console.error('forgedcc headless: bundling the TypeScript, once for this build')
  const work = `${done}.${process.pid}-${randomBytes(3).toString('hex')}.tmp`
  const scratch = join(work, 'scratch')
  const gen = join(scratch, 'gen')
  mkdirSync(gen, {recursive: true})
  /* stdin is the client's, and stdout is for answers. */
  const stdio = ['ignore', 2, 2]
  const headless = join(root, 'source/forgedcc/ts/headless')
  let failed = generateBindings(addon, gen, scratch, stdio) !== 0
  if (!failed) {
    /* It takes longer than the bundling, which goes on beside it. */
    const index = spawn(process.execPath, [scriptApi, gen, join(work, 'script-api.json')], {stdio, timeout: 60_000})
    const indexed = new Promise((done) => index.on('error', () => done(false)).on('exit', (code) => done(code === 0)))
    failed = Object.entries({front: 'front.ts', mcp: 'mcp/serve.ts', worker: 'worker.ts'}).some(
      ([name, entry]) => bundle(join(headless, entry), join(work, `${name}.mjs`), gen, stdio) !== 0
    )
    failed = !(await indexed) || failed
  }
  rmSync(scratch, {recursive: true, force: true})
  if (failed) {
    rmSync(work, {recursive: true, force: true})
    fail('the TypeScript could not be bundled')
  }
  return moveInto(work, done)
}

function moveInto(work, done) {
  for (let i = 1; ; i++) {
    try {
      renameSync(work, done)
      return done
    } catch (e) {
      if (existsSync(done)) {
        rmSync(work, {recursive: true, force: true})
        return done
      }
      /* On Windows a scanner may hold a new file for a moment. */
      if (i >= 20) fail(`could not rename ${work}: ${e.message}`)
      Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 100)
    }
  }
}

/* In a bundle's folder: which session uses it, by the id of its front process. A new worker is loaded from there. */
const markOf = (pid) => `used-by-${pid}`

function markUsed(folder) {
  const mark = join(folder, markOf(process.pid))
  writeFileSync(mark, '')
  process.on('exit', () => rmSync(mark, {force: true}))
}

/** Whether a process runs. Another may have taken an old one's id: a bundle then only stays longer. */
function runs(pid) {
  try {
    process.kill(pid, 0)
    return true
  } catch (e) {
    return e.code !== 'ESRCH'
  }
}

/**
 * Removes the bundles that no running session has marked. One that was marked, or made, in the last day stays: its
 * session may just be starting, and it may well be used again.
 */
function removeUnused(folder) {
  if (!existsSync(folder)) return
  const day = 24 * 60 * 60 * 1000
  for (const name of readdirSync(folder)) {
    /* Only what bundles() makes: the folder may be one that the user chose. */
    if (!/^[0-9a-f]{16}(\.[0-9a-f-]+\.tmp)?$/.test(name)) continue
    const at = join(folder, name)
    try {
      if (Date.now() - statSync(at).mtimeMs < day) continue
      const users = readdirSync(at).map((f) => /^used-by-(\d+)$/.exec(f)?.[1]).filter(Boolean)
      if (!users.some((pid) => runs(Number(pid)))) rmSync(at, {recursive: true, force: true})
    } catch (e) {
      console.error(`forgedcc headless: could not remove the old bundle ${at}: ${e.message}`)
    }
  }
}

/** The commits of this checkout and of the submodules it pins; null where git can't say. */
async function versions() {
  const git = async (...args) => {
    try {
      return (await promisify(execFile)('git', ['-C', root, ...args], {windowsHide: true})).stdout
    } catch {
      return ''
    }
  }
  const [head, tree] = await Promise.all([git('rev-parse', 'HEAD'), git('ls-tree', 'HEAD', 'extern/UberTopo', 'extern/coredcc')])
  const pin = (name) => new RegExp(`commit ([0-9a-f]+)\\textern/${name}$`, 'm').exec(tree)?.[1] ?? null
  return {forgedcc: head.trim() || null, ubertopo: pin('UberTopo'), coredcc: pin('coredcc')}
}

const opts = options()
if (opts.help) {
  console.error(usage)
  process.exit(0)
}
const timeLimit = seconds(opts['time-limit'])

/** Undefined without --http. The token leaves the environment, so that no script inherits it. */
function httpOptions() {
  if (opts.http === undefined) return undefined
  const port = Number(opts.http)
  const token = process.env.FORGEDCC_MCP_TOKEN
  delete process.env.FORGEDCC_MCP_TOKEN
  if (!opts.mcp || !/^\d+$/.test(opts.http) || port > 65535) fail(`--http takes a port, with --mcp\n${usage}`, 2)
  if (!token || token.length < 32) fail('--http needs a token of 32 characters or more in FORGEDCC_MCP_TOKEN', 2)
  return {port, token}
}
const http = httpOptions()
if (!nodeModule.stripTypeScriptTypes) fail(`it needs Node 22.13 or newer, not ${process.version}`)
const addon = findAddon(opts.addon)
const folder = await bundles(addon, resolve(opts.bundles ?? join(root, 'build/headless')))
if (opts.prepare) {
  console.error(`forgedcc headless: ready to start: ${folder}`)
  process.exit(0)
}
markUsed(folder)
const started = new Date().toISOString().replace(/[:.]/g, '-')
const log = resolve(opts.log ?? join(tmpdir(), 'forgedcc-headless', `${started}-${process.pid}.log`))
const [{serve}, commits] = await Promise.all([
  import(pathToFileURL(join(folder, opts.mcp ? 'mcp.mjs' : 'front.mjs')).href),
  versions(),
])
const about = {addon, log, timeLimit, worker: join(folder, 'worker.mjs'), versions: commits}
process.exit(await serve(opts.mcp ? {...about, scriptApi: join(folder, 'script-api.json'), http} : about))
