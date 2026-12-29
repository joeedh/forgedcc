// The viewer's main process: the window, the file dialog, and the requests to forgedcc's headless mode. The page may
// only open a file and ask for pictures: nothing here changes or saves a document.
import {app, BrowserWindow, dialog, ipcMain, Menu} from 'electron'
import {resolve} from 'node:path'
import {fileURLToPath} from 'node:url'

import {Headless} from './headless.mjs'

const here = (file) => fileURLToPath(new URL(file, import.meta.url))
const headless = new Headless()
/** The open document's id. */
let document = null
let window = null

/** Every object of the active scene, a page at a time. */
async function objects() {
  const all = []
  for (;;) {
    const {objects: page, warnings = []} = await headless.call('document.summary', {document, list: 'objects', from: all.length})
    all.push(...page.items)
    if (all.length >= page.count || page.items.length === 0) return {objects: all, warnings}
  }
}

async function open(path) {
  const opened = await headless.call('document.open', {path: resolve(path), discard: true})
  document = opened.document
  const {path: file, issues, missingTypes, missingBlocks} = opened
  return {path: file, issues, missingTypes, missingBlocks, ...(await objects())}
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
  answer(({eye, target, size, preset, bouncedLight, hide}) =>
    headless.call('render', {document, eye, target, size, preset, bouncedLight, hide})
  )
)
/* A file named on the command line. In development the arguments start with electron and the app's folder. */
ipcMain.handle(
  'initial',
  answer(async () => {
    const path = process.argv.slice(app.isPackaged ? 1 : 2).find((a) => a.toLowerCase().endsWith('.forge'))
    /* pnpm runs the script at the root; INIT_CWD is where it was called from. */
    return path ? open(resolve(process.env.INIT_CWD ?? '.', path)) : null
  })
)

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
  await window.loadFile(here('index.html'))
}

/* Not a top-level await: `ready` waits for this module to have run. */
app.whenReady().then(start)
app.on('window-all-closed', () => app.quit())
app.on('quit', () => headless.close())
