// The viewer's page: the camera, the object list, and one render at a time.
import {directions, Orbit} from './camera.mjs'

const element = (id) => window.document.getElementById(id)
const picture = element('picture')
const pane = picture.parentElement
const camera = new Orbit()
/** The largest picture that `render` draws, and the one while dragging. */
const largest = 2048
const dragging = 512

/** The open file, as main.mjs's open gives it; null when none is. */
let file = null
const hidden = new Set()
let drag = null
let wheeling = 0
let wanted = false
let busy = false

function say(text, error = false) {
  element('status').textContent = text
  element('status').classList.toggle('error', error)
}

const side = () => Math.max(16, Math.floor(Math.min(pane.clientWidth, pane.clientHeight)))

/** Asks for a picture of the state as it is when the request before it is answered. */
async function redraw() {
  wanted = true
  if (busy || !file) return
  busy = true
  while (wanted) {
    wanted = false
    const moving = drag !== null || wheeling !== 0
    const pixels = Math.round(side() * window.devicePixelRatio)
    const preset = element('preset').value
    const drawn = file
    const started = performance.now()
    const {result, error} = await window.forge.render({
      /* Never `views`: those are without perspective, so the first drag would jump. */
      eye: camera.eye(),
      target: camera.target,
      size: Math.min(pixels, moving ? dragging : largest),
      preset,
      /* Bounced light takes a second or more. */
      bouncedLight: preset === 'studio' ? !moving : undefined,
      hide: [...hidden].map((ref) => ({ref})),
    })
    if (file.id !== drawn.id) {
      wanted = true
    } else if (error) {
      say(error, true)
    } else {
      picture.src = `data:image/png;base64,${result.png}`
      picture.style.width = picture.style.height = `${side()}px`
      const time = `${Math.round(performance.now() - started)} ms`
      say([`${file.path ?? 'a document without a file'}  ·  ${result.width} px  ·  ${time}`, ...loadProblems(), ...result.warnings].join('\n'))
    }
  }
  busy = false
}

/** What of the file isn't drawn. */
function loadProblems() {
  const {missingTypes, missingBlocks, issues, warnings = []} = file
  const count = (list) => list?.total ?? list?.length ?? list ?? 0
  const out = warnings.map(String)
  for (const [name, list] of Object.entries({'missing types': missingTypes, 'missing blocks': missingBlocks, issues})) {
    if (count(list)) out.push(`${name}: ${JSON.stringify(list)}`)
  }
  return out
}

function listObjects() {
  const labels = file.objects.map(({ref, name, hidden: inDocument}) => {
    const box = Object.assign(window.document.createElement('input'), {type: 'checkbox'})
    /* What the document itself hides is never drawn. */
    box.checked = !inDocument && !hidden.has(ref)
    box.disabled = inDocument
    box.addEventListener('change', () => {
      if (box.checked) hidden.delete(ref)
      else hidden.add(ref)
      redraw()
    })
    const label = window.document.createElement('label')
    label.append(box, ` ${name}`)
    return label
  })
  element('objects').replaceChildren(...labels)
}

/** Whether an MCP server runs, which a model changes the document through. */
let serving = false

/** Takes on a document as main.mjs gives it. @p keep holds the camera and the hidden objects. */
function show(result, keep) {
  file = result
  if (keep) {
    /* `render` refuses an object that is no longer there. */
    const there = new Set(file.objects.map((o) => o.ref))
    for (const ref of hidden) if (!there.has(ref)) hidden.delete(ref)
  } else {
    hidden.clear()
    camera.lookAs('iso')
    frameShown()
  }
  window.document.title = `${file.path ?? 'unsaved'} — forgedcc viewer`
  listObjects()
  redraw()
}

async function load(request, keep = false) {
  say('Opening…')
  const {result, error} = await request
  if (error) return say(error, true)
  if (result) return show(result, keep)
  say(file ? (file.path ?? '') : 'Open a .forge file, or drop one here.')
}

let reading = false
let changed = false
/** Reads the document again after a model's calls. The camera stays, unless there was nothing to look at. */
async function refresh() {
  changed = true
  if (reading) return
  reading = true
  while (changed) {
    changed = false
    const {result, error} = await window.forge.current()
    if (error) say(error, true)
    else if (result) show(result, file?.id === result.id && file.objects.some((o) => o.bounds))
  }
  reading = false
}

/* With a server, the document in memory is the newest: reading the file again would lose a model's work. */
const reload = () => {
  if (serving) refresh()
  else if (file) load(window.forge.open(file.path), true)
}

function showServer(server) {
  if (!server) return
  serving = true
  element('server').textContent = server.text
  element('server').classList.toggle('error', !!server.error)
}
window.forge.onServer(showServer)
window.forge.server().then(showServer)
window.forge.onChanged(refresh)

const frameShown = () => camera.frame(file.objects.filter((o) => !o.hidden && !hidden.has(o.ref)))

function frame() {
  if (!file) return
  frameShown()
  redraw()
}

element('open').addEventListener('click', () => load(window.forge.choose()))
element('reload').addEventListener('click', reload)
element('frame').addEventListener('click', frame)
element('preset').addEventListener('change', redraw)
for (const name of Object.keys(directions)) {
  const button = Object.assign(window.document.createElement('button'), {textContent: name})
  button.addEventListener('click', () => {
    camera.lookAs(name)
    frame()
  })
  element('views').append(button, ' ')
}

window.addEventListener('keydown', (e) => {
  if (e.key === 'o' && e.ctrlKey) load(window.forge.choose())
  else if (e.key === 'F5') reload()
  else if (e.key === 'f' && !e.ctrlKey) frame()
  else return
  e.preventDefault()
})

pane.addEventListener('pointerdown', (e) => {
  drag = {button: e.button, x: e.clientX, y: e.clientY, moved: false}
  pane.setPointerCapture(e.pointerId)
})
pane.addEventListener('pointermove', (e) => {
  if (!drag) return
  const [dx, dy] = [e.clientX - drag.x, e.clientY - drag.y]
  if (dx === 0 && dy === 0) return
  Object.assign(drag, {x: e.clientX, y: e.clientY, moved: true})
  if (drag.button === 0) camera.turn(dx, dy)
  else camera.pan(dx, dy, side())
  redraw()
})
function release() {
  const moved = drag?.moved
  drag = null
  /* Draw again, sharp. */
  if (moved) redraw()
}
pane.addEventListener('pointerup', release)
pane.addEventListener('pointercancel', release)
pane.addEventListener('contextmenu', (e) => e.preventDefault())
pane.addEventListener(
  'wheel',
  (e) => {
    e.preventDefault()
    camera.zoom(e.deltaY)
    clearTimeout(wheeling)
    wheeling = setTimeout(() => {
      wheeling = 0
      redraw()
    }, 200)
    redraw()
  },
  {passive: false}
)

window.addEventListener('dragover', (e) => e.preventDefault())
window.addEventListener('drop', (e) => {
  e.preventDefault()
  const dropped = e.dataTransfer.files[0]
  if (dropped) load(window.forge.open(window.forge.pathOf(dropped)))
})
new ResizeObserver(() => redraw()).observe(pane)

load(window.forge.initial())
