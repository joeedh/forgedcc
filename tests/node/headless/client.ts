/** A client of the headless mode, as an agent's program would be: it starts tools/headless.mjs and uses its pipes. */
import assert from 'node:assert/strict'
import {spawn, type ChildProcess} from 'node:child_process'
import {mkdirSync, readFileSync, writeFileSync} from 'node:fs'
import {join} from 'node:path'

const root = process.env.FORGEDCC_ROOT as string
export const out = join(process.env.FORGEDCC_OUT as string, 'headless')
export const addon = process.env.FORGEDCC_ADDON as string
export const launcher = join(root, 'tools/headless.mjs')
mkdirSync(out, {recursive: true})
/** Where the MCP servers of the tests keep unsaved documents, in place of the user's own folder. */
export const recoveredFiles = join(out, 'recovered')
process.env.FORGEDCC_RECOVERED = recoveredFiles

export type Any = any // eslint-disable-line @typescript-eslint/no-explicit-any
export interface Response {
  jsonrpc: string
  id: string | number | null
  result?: Any
  error?: {code: number; message: string; data?: {status: string; [more: string]: unknown}}
}

export interface ClientOptions {
  args?: string[]
  env?: Record<string, string>
  /** Leave stderr unread, as a careless client does. */
  ignoreStderr?: boolean
}

const toolNames = /\b(document_(new|open|save|summary)|command_run|path_(get|describe|set)|script_run|plugin_(load|list|remove|info)|render_to_file)\b/

let sessions = 0
/** The sessions that have not ended. */
export const running = new Set<Client>()

export class Client {
  readonly child: ChildProcess
  readonly log = join(out, `session-${process.pid}-${++sessions}.log`)
  /** Every line of stdout, in order. */
  readonly responses: Response[] = []
  /** Lines of stdout that were no message. */
  readonly junk: string[] = []
  stderr = ''
  /** The exit code, once the session is over and all its output is read. */
  readonly ended: Promise<number | null>
  private readonly mcp: boolean
  private rest = ''
  private count = 0
  private readonly waiting = new Map<string | number | null, (r: Response) => void>()
  private failed: ((e: Error) => void)[] = []

  constructor({args = [], env = {}, ignoreStderr = false}: ClientOptions = {}) {
    this.mcp = args.includes('--mcp')
    const all = [launcher, '--addon', addon, '--bundles', join(out, 'bundles'), '--log', this.log, ...args]
    this.child = spawn(process.execPath, all, {stdio: 'pipe', cwd: out, env: {...process.env, ...env}})
    running.add(this)
    this.child.stdout!.setEncoding('utf8').on('data', (s: string) => this.read(s))
    if (!ignoreStderr) this.child.stderr!.setEncoding('utf8').on('data', (s: string) => (this.stderr += s))
    this.child.stdin!.on('error', () => {})
    this.ended = new Promise((done) => {
      this.child.on(ignoreStderr ? 'exit' : 'close', (code: number | null) => {
        for (const f of this.failed) f(new Error(`the session ended with ${code}: ${this.stderr}`))
        running.delete(this)
        done(code)
      })
    })
  }

  private read(s: string) {
    const lines = (this.rest + s).split('\n')
    this.rest = lines.pop() as string
    for (const line of lines) {
      let r: Response
      try {
        r = JSON.parse(line)
        assert.equal(r.jsonrpc, '2.0')
        assert.ok(('result' in r) !== ('error' in r) && 'id' in r)
      } catch {
        this.junk.push(line.slice(0, 200))
        continue
      }
      this.responses.push(r)
      const done = this.waiting.get(r.id)
      this.waiting.delete(r.id)
      done?.(r)
    }
  }

  write(data: string | Uint8Array) {
    this.child.stdin!.write(data)
  }

  /** The next answer with this id. */
  answer(id: string | number | null): Promise<Response> {
    return new Promise((done, failed) => {
      this.waiting.set(id, done)
      this.failed.push(failed)
    })
  }

  request(method: string, params?: Any, id: string | number = ++this.count): Promise<Response> {
    const answer = this.answer(id)
    this.write(JSON.stringify({jsonrpc: '2.0', id, method, params}) + '\n')
    return answer
  }

  /** The result; an error fails the test. */
  async call(method: string, params?: Any): Promise<Any> {
    const r = await this.request(method, params)
    assert.ok(!r.error, `${method}: ${JSON.stringify(r.error)}`)
    return r.result
  }

  /** The error of a request that must be refused. */
  async refused(method: string, params: Any, message: RegExp, status?: string): Promise<NonNullable<Response['error']>> {
    const r = await this.request(method, params)
    assert.ok(r.error, `${method} was not refused: ${JSON.stringify(r.result)}`)
    assert.match(r.error.message, message)
    if (status) assert.deepEqual([r.error.code, r.error.data?.status], [-32000, status])
    return r.error
  }

  /** The process ids of its workers so far, from the log. */
  workerPids(): number[] {
    return [...readFileSync(this.log, 'utf8').matchAll(/worker (\d+) started/g)].map((m) => Number(m[1]))
  }
  /** The current worker's. */
  workerPid(): number {
    return this.workerPids().at(-1) as number
  }

  /** Closes stdin, and checks that the session ended well and stdout held only messages. */
  async close(code = 0) {
    this.child.stdin!.end()
    assert.equal(await this.ended, code, this.stderr)
    this.checkClean()
  }
  checkClean() {
    assert.deepEqual(this.junk, [])
    assert.equal(this.rest, '')
    /* Those are the MCP server's names. */
    if (!this.mcp) for (const {error} of this.responses) assert.doesNotMatch(error?.message ?? '', toolNames)
  }
}

/** A session with a new document: `run` and the like name it. */
export class DocumentClient extends Client {
  document = ''
  async open(method = 'document.new', params: Any = {}) {
    const result = await this.call(method, params)
    this.document = result.document
    return result
  }
  about(method: string, params: Any = {}): Promise<Any> {
    return this.call(method, {document: this.document, ...params})
  }
  run(id: string, inputs: Any = {}): Promise<Any> {
    return this.about('command.run', {id, inputs})
  }
  get(path: string): Promise<Any> {
    return this.about('path.get', {path})
  }
  set(path: string, value: Any): Promise<Any> {
    return this.about('path.set', {path, value})
  }
  /** What a script returns; an error fails the test. */
  async script(code: string): Promise<Any> {
    return (await this.about('script.run', {code})).result
  }
  /** The error of a script that must fail. */
  scriptFails(code: string, message: RegExp, status?: string) {
    return this.refuses('script.run', {code}, message, status)
  }
  refuses(method: string, params: Any, message: RegExp, status?: string) {
    return this.refused(method, {document: this.document, ...params}, message, status)
  }
}

export const alive = (pid: number) => {
  assert.ok(pid > 0)
  try {
    process.kill(pid, 0)
    return true
  } catch {
    return false
  }
}

/** Waits until process @p pid is gone, for at most 5 s. */
export async function gone(pid: number) {
  for (let i = 0; i < 100 && alive(pid); i++) await new Promise((done) => setTimeout(done, 50))
  assert.ok(!alive(pid), `process ${pid} is still running`)
}

/**
 * A module that every Node process of a session loads first (NODE_OPTIONS). In the worker, `body` then runs at the
 * start of each request, with the request's line in `text`, and `arrived` for each message `m` before the worker has
 * it. They stand for what native code can do there.
 */
export function inWorker(name: string, body: string, arrived = ''): Record<string, string> {
  const file = join(out, `${name}.cjs`)
  writeFileSync(
    file,
    `const {writeSync} = require('node:fs')
if (process.send) {
  let added = false
  let text = ''
  process.on('newListener', (event) => {
    if (event !== 'message' || added) return
    added = true
    process.on('message', (m) => { text = m.text ?? ''; ${arrived} })
  })
  const send = process.send
  process.send = function (m, ...rest) {
    const sent = send.call(this, m, ...rest)
    if (m.type === 'started') { ${body} }
    return sent
  }
}`
  )
  return {NODE_OPTIONS: `--require "${file.replaceAll('\\', '/')}"`}
}
