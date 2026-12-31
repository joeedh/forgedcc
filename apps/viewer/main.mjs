// The viewer's main process: the window, the file dialog, and the requests to forgedcc's headless mode. The page may
// only open a file and ask for pictures: nothing here changes or saves a document.
import {app, BrowserWindow, dialog, ipcMain, Menu} from 'electron'
import {randomBytes} from 'node:crypto'
import {mkdirSync, readFileSync, writeFileSync} from 'node:fs'
import {join, resolve} from 'node:path'
import {fileURLToPath} from 'node:url'

import {Headless} from './headless.mjs'
import {Shown} from './shown.mjs'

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
  shown.notice(method, params)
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
  /* The page then asks for the document, and is told why it doesn't get it. */
  else if (method === 'crashed') shown.waits && window.webContents.send('changed')
  else if (method === 'shot') window.webContents.send('shot', params.aspect)
  else if (method !== 'plugins') window.webContents.send('server', server)
}

const headless = new Headless(mcp, notice)
/* A model's unsaved work is not the viewer's to drop. */
const shown = new Shown(headless, {discard: !mcp})
let window = null

ipcMain.handle('open', (event, path) => shown.open(resolve(path)))
ipcMain.handle('choose', async () => {
  const {filePaths} = await dialog.showOpenDialog(window, {
    properties: ['openFile'],
    filters: [{name: 'forgedcc documents', extensions: ['forge']}],
  })
  return filePaths[0] ? shown.open(filePaths[0]) : {result: null}
})
ipcMain.handle('render', (event, {views, eye, target, fov, width, height, preset, bouncedLight, hide}) =>
  shown.render({views, eye, target, fov, width, height, preset, bouncedLight, hide})
)
ipcMain.handle('initial', () => {
  const path = given.find((a) => a.toLowerCase().endsWith('.forge'))
  /* pnpm runs the script at the root; INIT_CWD is where it was called from. */
  return path ? shown.open(resolve(process.env.INIT_CWD ?? '.', path)) : {result: null}
})
ipcMain.handle('current', (event, byPerson) => shown.current(byPerson === true))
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
