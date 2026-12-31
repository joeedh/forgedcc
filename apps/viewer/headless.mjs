// A client of forgedcc's headless mode (docs/headless.md): one `node tools/headless.mjs` process, and one JSON-RPC
// message a line each way.
import {spawn} from 'node:child_process'
import {createInterface} from 'node:readline'
import {join, resolve} from 'node:path'
import {fileURLToPath} from 'node:url'

const root = resolve(process.env.FORGEDCC_ROOT ?? fileURLToPath(new URL('../..', import.meta.url)))

export class Headless {
  #child = null
  #waiting = new Map()
  #next = 1
  /** The last lines of stderr, which say why a session ended. */
  #said = ''
  /** With an MCP server: {port, token}. Its death then stays, since the document would be gone. */
  #mcp
  #dead = null
  #closing = false
  #notice
  #more

  /** @p notice gets the notifications of a session with an MCP server. @p more has more arguments for tools/headless.mjs. */
  constructor(mcp, notice, more = []) {
    this.#mcp = mcp
    this.#notice = notice
    this.#more = more
  }

  start() {
    const args = [join(root, 'tools/headless.mjs'), ...this.#more]
    if (process.env.FORGEDCC_ADDON) args.push('--addon', resolve(process.env.FORGEDCC_ADDON))
    const env = {...process.env, FORGEDCC_ADAPTER: process.env.FORGEDCC_ADAPTER ?? 'hardware'}
    if (this.#mcp) {
      args.push('--mcp', '--http', String(this.#mcp.port))
      env.FORGEDCC_MCP_TOKEN = this.#mcp.token
      /* A model's relative paths start where the viewer was started. */
      env.CLAUDE_PROJECT_DIR = process.env.INIT_CWD ?? process.cwd()
    }
    /* The system's Node: Electron's own isn't the one forgedcc is tested with. */
    const child = spawn('node', args, {
      cwd: root,
      env,
      windowsHide: true,
    })
    this.#child = child
    this.#said = ''
    child.stderr.on('data', (d) => {
      process.stderr.write(d)
      this.#said = (this.#said + d).slice(-2000)
    })
    /* A write after the process ended is reported by 'close'. */
    child.stdin.on('error', () => {})
    createInterface({input: child.stdout}).on('line', (line) => this.#answer(line))
    const ended = (why) => {
      if (this.#child !== child) return
      this.#child = null
      const error = new Error(`forgedcc's headless mode ended: ${why}\n${this.#said}`.trim())
      for (const {reject} of this.#waiting.values()) reject(error)
      this.#waiting.clear()
      if (this.#mcp && !this.#closing) {
        this.#dead = error
        this.#notice('failed', {message: error.message})
      }
    }
    child.on('error', (e) => ended(e.message))
    child.on('close', (code) => ended(`exit code ${code}`))
  }

  #answer(line) {
    const {id, method, params, result, error} = JSON.parse(line)
    if (method) return this.#notice(method, params)
    const waiting = this.#waiting.get(id)
    if (!waiting) return
    this.#waiting.delete(id)
    if (error) waiting.reject(new Error(error.message))
    else waiting.resolve(result)
  }

  call(method, params = {}) {
    if (this.#dead) return Promise.reject(this.#dead)
    if (!this.#child) this.start()
    const id = this.#next++
    return new Promise((resolve, reject) => {
      this.#waiting.set(id, {resolve, reject})
      this.#child.stdin.write(`${JSON.stringify({jsonrpc: '2.0', id, method, params})}\n`)
    })
  }

  /**
   * Ends the session, and resolves once its process is gone. On Windows it dies with Electron, so it has to be waited
   * for while it writes unsaved work.
   */
  close() {
    this.#closing = true
    const child = this.#child
    if (!child) return Promise.resolve()
    return new Promise((done) => {
      const timer = setTimeout(done, 10_000)
      child.once('close', () => done(clearTimeout(timer)))
      child.stdin.end()
    })
  }
}
