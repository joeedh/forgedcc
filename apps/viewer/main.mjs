// The viewer's main process: the window, the file dialog, and the requests to forgedcc's headless mode. The page may
// only open a file and ask for pictures: nothing here changes or saves a document.
import {app, BrowserWindow, dialog, ipcMain, Menu} from 'electron'
import {randomBytes} from 'node:crypto'
import {mkdirSync, readFileSync, writeFileSync} from 'node:fs'
import {join, resolve} from 'node:path'
import {fileURLToPath} from 'node:url'

import {Headless} from './headless.mjs'

const here = (file) => fileURLToPath(new URL(file, import.meta.url))

/* A file named on the command line. In development the arguments start with electron and the app's folder. */
const given = process.argv.slice(app.isPackaged ? 1 : 2)
const serves = given.includes('--mcp')
const port = given.includes('--port') ? Number(given[given.indexOf('--port') + 1]) : 7345

/** Made once and kept, so that a client's setting stays valid. */
function token() {
  const file = join(app.getPath('userData'), 'mcp-token')
  try {
    const kept = readFileSync(file, 'utf8').trim()
    if (kept.length >= 32) return kept
  } catch (e) {
    if (e.code !== 'ENOENT') throw e
  }
  const made = randomBytes(32).toString('hex')
  mkdirSync(app.getPath('userData'), {recursive: true})
  writeFileSync(file, made, {mode: 0o600})
  return made
}

const mcp = serves ? {port, token: token()} : null
/** What the page shows of the MCP server: how to add it, or why it isn't there. */
let server = null

function notice(method, params) {
  if (method === 'listening') {
    const header = `"Authorization: Bearer ${mcp.token}"`
    server = {text: `claude mcp add --transport http forgedcc-viewer ${params.url} --header ${header}`}
    console.log(server.text)
  } else if (method === 'failed') {
    server = {text: params.message, error: true}
    console.error(server.text)
  }
  if (!window || window.isDestroyed()) return
  if (method === 'changed') window.webContents.send('changed')
  else if (method === 'shot') window.webContents.send('shot', params.aspect)
  else window.webContents.send('server', server)
}

const headless = new Headless(mcp, notice)
/** The open document's id. */
let document = null
let window = null

/** Every object of the active scene, a page at a time. */
async function objects() {
  const all = []
  for (;;) {
    const params = {document, list: 'objects', from: all.length, limit: 200}
    const {objects: page, warnings = []} = await headless.call('document.summary', params)
    all.push(...page.items)
    if (all.length >= page.count || page.items.length === 0) return {objects: all, warnings}
  }
}

async function open(path) {
  /* A model's unsaved work is not the viewer's to drop. */
  const opened = await headless.call('document.open', {path: resolve(path), discard: !mcp})
  document = opened.document
  const {path: file, issues, missingTypes, missingBlocks} = opened
  return {id: document, path: file, issues, missingTypes, missingBlocks, ...(await objects())}
}

/** What is open now, after a model's calls; null for nothing. */
async function current() {
  const {document: open} = await headless.call('info')
  if (!open) return null
  document = open.document
  return {id: document, path: open.path, ...(await objects())}
}

/** An error's message, without what Electron would put around it. */
const answer = (run) => async (event, ...args) => {
  try {
    return {result: await run(...args)}
  } catch (e) {
    return {error: e.message}
  }
}

ipcMain.handle('open', answer(open))
ipcMain.handle(
  'choose',
  answer(async () => {
    const {filePaths} = await dialog.showOpenDialog(window, {
      properties: ['openFile'],
      filters: [{name: 'forgedcc documents', extensions: ['forge']}],
    })
    return filePaths[0] ? open(filePaths[0]) : null
  })
)
ipcMain.handle(
  'render',
  answer(({views, eye, target, fov, width, height, preset, bouncedLight, hide}) =>
    headless.call('render', {document, views, eye, target, fov, width, height, preset, bouncedLight, hide})
  )
)
ipcMain.handle(
  'initial',
  answer(async () => {
    const path = given.find((a) => a.toLowerCase().endsWith('.forge'))
    /* pnpm runs the script at the root; INIT_CWD is where it was called from. */
    return path ? open(resolve(process.env.INIT_CWD ?? '.', path)) : null
  })
)
ipcMain.handle('current', answer(current))
ipcMain.handle('server', () => server)

async function start() {
  Menu.setApplicationMenu(null)
  window = new BrowserWindow({
    width: 1200,
    height: 860,
    title: 'forgedcc viewer',
    backgroundColor: '#1e1e1e',
    webPreferences: {preload: here('preload.cjs')},
  })
  /* A dropped link or file must not replace the page. */
  window.webContents.on('will-navigate', (e) => e.preventDefault())
  window.webContents.setWindowOpenHandler(() => ({action: 'deny'}))
  if (mcp) headless.start()
  await window.loadFile(here('index.html'))
}

/* Not a top-level await: `ready` waits for this module to have run. */
app.whenReady().then(start)
app.on('window-all-closed', () => app.quit())
let ended = false
app.on('before-quit', (e) => {
  if (ended) return
  e.preventDefault()
  headless.close().then(() => {
    ended = true
    app.quit()
  })
})
