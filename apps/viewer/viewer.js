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
/** Whether the picture is the scene camera's, until the person moves. A scene without one is drawn from `camera`. */
let following = true
/** Set by a failed render through the scene camera, until the document changes. */
let noCamera = false
/** The camera of the last picture, to move on from. */
let shown = null
/** Width over height of the model's last picture through the scene camera; null for the pane's. */
let shot = null
const hidden = new Set()
let drag = null
let wheeling = 0
let wanted = false
let busy = false

function say(text, error = false) {
  element('status').textContent = text
  element('status').classList.toggle('error', error)
}

/** The picture's size on the screen: the pane's, or as much of it as the model's picture had the shape of. */
function frameSize() {
  const [wide, high] = [pane.clientWidth, pane.clientHeight]
  const aspect = (following && !noCamera && shot) || wide / Math.max(high, 1)
  const height = Math.max(16, Math.floor(Math.min(high, wide / aspect)))
  return [Math.max(16, Math.floor(height * aspect)), height]
}

/** From here on the person's camera, which starts where the picture was taken. */
function takeOver() {
  if (!following) return
  following = false
  if (shown && !noCamera) camera.adopt(shown, shownObjects())
}

/** Asks for a picture of the state as it is when the request before it is answered. */
async function redraw() {
  wanted = true
  if (busy || !file) return
  busy = true
  while (wanted) {
    wanted = false
    const moving = drag !== null || wheeling !== 0
    const [wide, high] = frameSize()
    const scale = Math.min(window.devicePixelRatio, (moving ? dragging : largest) / Math.max(wide, high))
    const preset = element('preset').value
    const drawn = file
    const throughScene = following && !noCamera
    const started = performance.now()
    const {result, error, waits} = await window.forge.render({
      /* Never a named view: those are without perspective, so the first drag would jump. */
      ...(throughScene ? {views: ['camera']} : {eye: camera.eye(), target: camera.target, fov: camera.fov}),
      width: Math.max(16, Math.round(wide * scale)),
      height: Math.max(16, Math.round(high * scale)),
      preset,
      /* Bounced light takes a second or more. */
      bouncedLight: preset === 'studio' ? !moving : undefined,
      hide: [...hidden].map((ref) => ({ref})),
    })
    if (waits) {
      /* The picture stays as it was. Another request would get the same answer. */
      say(waits, true)
    } else if (file.id !== drawn.id) {
      wanted = true
    } else if (error && throughScene) {
      /* A scene without a usable camera. The next render says what else is wrong. */
      noCamera = true
      wanted = true
    } else if (error) {
      say(error, true)
    } else {
      /* Not a picture that the person has since moved away from. */
      if (throughScene === (following && !noCamera)) shown = result.camera
      picture.src = `data:image/png;base64,${result.png}`
      picture.style.width = `${wide}px`
      picture.style.height = `${high}px`
      const time = `${Math.round(performance.now() - started)} ms`
      const from = throughScene ? "  ·  the scene's camera" : ''
      say([`${file.path ?? 'a document without a file'}  ·  ${result.width} × ${result.height}${from}  ·  ${time}`, ...loadProblems(), ...result.warnings].join('\n'))
    }
  }
  busy = false
}

/** What of the file isn't drawn. */
function loadProblems() {
  const {missingTypes, missingBlocks, missingNodeTypes, issues, warnings = []} = file
  const count = (list) => list?.total ?? list?.length ?? list ?? 0
  const out = warnings.map(String)
  const lists = {'missing types': missingTypes, 'missing blocks': missingBlocks, 'missing types of nodes': missingNodeTypes, issues}
  for (const [name, list] of Object.entries(lists)) {
    if (count(list)) out.push(`${name}: ${JSON.stringify(list)}`)
  }
  return out
}

function listObjects() {
  const labels = file.objects.map(({ref, name, hidden: inDocument}) => {
    const box = Object.assign(window.document.createElement('input'), {type: 'checkbox'})
    /* An object hidden in the document is never drawn, so its box stays off and disabled. */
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
  noCamera = false
  if (keep) {
    /* `render` refuses an object that is no longer there. */
    const there = new Set(file.objects.map((o) => o.ref))
    for (const ref of hidden) if (!there.has(ref)) hidden.delete(ref)
  } else {
    hidden.clear()
    following = true
    shown = shot = null
    camera.lookAs('iso')
    frameShown()
  }
  window.document.title = `${file.path ?? 'unsaved'} — forgedcc viewer`
  listObjects()
  redraw()
}

async function load(request, keep = false) {
  say('Opening…')
  const {result, error, waits} = await request
  if (error || waits) return say(waits ?? error, true)
  if (result) return show(result, keep)
  say(file ? (file.path ?? '') : 'Open a .forge file, or drop one here.')
}

let reading = false
let changed = false
let reloaded = false
/**
 * Reads the document again after a model's calls, or because a person asked with Reload. The camera stays, unless there was
 * nothing to look at.
 */
async function refresh(byPerson) {
  changed = true
  reloaded ||= byPerson
  if (reading) return
  reading = true
  while (changed) {
    changed = false
    const asked = reloaded
    reloaded = false
    const {result, error, waits} = await window.forge.current(asked)
    if (error || waits) say(waits ?? error, true)
    else if (result) show(result, file?.id === result.id && file.objects.some((o) => o.bounds))
  }
  reading = false
}

/* With a server, the document in memory is the newest: reading the file again would lose a model's work. */
const reload = () => {
  if (serving) refresh(true)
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
window.forge.onChanged(() => refresh(false))

const shownObjects = () => file.objects.filter((o) => !o.hidden && !hidden.has(o.ref))
const frameShown = () => camera.frame(shownObjects())

function frame() {
  if (!file) return
  takeOver()
  frameShown()
  redraw()
}

element('open').addEventListener('click', () => load(window.forge.choose()))
element('reload').addEventListener('click', reload)
element('frame').addEventListener('click', frame)
element('preset').addEventListener('change', redraw)
const sceneButton = Object.assign(window.document.createElement('button'), {textContent: 'camera', title: "The scene's camera"})
sceneButton.addEventListener('click', () => {
  following = true
  noCamera = false
  redraw()
})
element('views').append(sceneButton, ' ')
window.forge.onShot((aspect) => {
  shot = aspect
  redraw()
})
for (const name of Object.keys(directions)) {
  const button = Object.assign(window.document.createElement('button'), {textContent: name})
  button.addEventListener('click', () => {
    following = false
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
  takeOver()
  if (drag.button === 0) camera.turn(dx, dy)
  else camera.pan(dx, dy, frameSize()[1])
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
    takeOver()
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
