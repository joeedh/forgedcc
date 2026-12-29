/**
 * `render`: views, cutting, hiding, comparing and files. The tests share one session, since the first render of a
 * process takes seconds on the software adapter. The last one ends its worker.
 */
import assert from 'node:assert/strict'
import {existsSync, mkdirSync, readdirSync, readFileSync, rmSync, writeFileSync} from 'node:fs'
import {join} from 'node:path'
import {after, before, describe, test} from 'node:test'

import {png, pngPixels} from '../png.ts'
import {DocumentClient, gone, out, type Any} from './client.ts'

const folder = join(out, 'renders')
rmSync(folder, {recursive: true, force: true})
mkdirSync(folder, {recursive: true})

const decoded = (picture: string) => pngPixels(Buffer.from(picture, 'base64'))
/** Red, green and blue at a pixel. */
const colorAt = (picture: string, x: number, y: number) => {
  const c = decoded(picture).at(x, y)
  return [c & 255, (c >> 8) & 255, (c >> 16) & 255]
}
const at = (path: string) => ({path})
const object = (name: string) => at(`scene.objects["${name}"]`)

describe('render', () => {
  let c: DocumentClient
  before(() => {
    c = new DocumentClient()
  })
  after(() => c.close())
  const render = (params: Any = {}) => c.about('render', params)
  const again = (r: {id: string}, more: Any = {}) => render({compareWith: r.id, ...more})
  const box = async (name: string, size: number[], location = [0, 0, 0]) =>
    (await c.run('ubertopo.complex.box', {name, size, location})).object as {ref: string}
  /** Two boxes that share x 3 to 4, y 1 to 3 and z 1 to 3. */
  const overlapping = async () => {
    await c.open('document.new', {discard: true})
    return {a: await box('A', [4, 3, 3]), b: await box('B', [2, 2, 2], [3, 1, 1])}
  }

  test('the picture is a PNG of the scene, in the size asked for', async () => {
    await c.open()
    await box('Box', [1, 1, 1])
    const {material} = await c.run('render.material.new', {name: 'Red', baseColor: [1, 0, 0]})
    await c.run('render.material.assign', {target: object('Box'), material})
    const iso = await render()
    assert.match(iso.id, /^render-[0-9a-f]{8}$/)
    assert.deepEqual([iso.width, iso.height, iso.warnings], [768, 768, []])
    assert.deepEqual([decoded(iso.png).width, decoded(iso.png).height], [768, 768])

    const front = await render({views: ['front'], size: 64, preset: 'studio'})
    const [r, g, b] = colorAt(front.png, 32, 32)
    assert.ok(r > 60 && g < r / 3 && b < r / 3, `the box is red: ${[r, g, b]}`)
    const [br, bg, bb] = colorAt(front.png, 0, 0)
    assert.ok(Math.max(br, bg, bb) - Math.min(br, bg, bb) < 20, `the background isn't: ${[br, bg, bb]}`)
    for (const key of ['cutAreas', 'overlaps', 'changes', 'path', 'tiles']) assert.ok(!(key in front), key)
  })

  test('eye and target are a perspective camera of the client, at any scale', async () => {
    await c.open('document.new', {discard: true})
    await box('Box', [1, 1, 1])
    const seen = await render({eye: [3, -3, 2], target: [0.5, 0.5, 0.5], size: 64})
    assert.notEqual(seen.png, (await render({size: 64})).png, 'it has perspective')
    assert.equal((await again(seen)).changes.same, true)

    /* A box of 2 km, far past the default clip planes. */
    await c.open('document.new', {discard: true})
    await box('Big', [2000, 2000, 2000])
    const far = await render({eye: [1000, -5000, 1000], target: [1000, 1000, 1000], size: 64})
    assert.notDeepEqual(colorAt(far.png, 32, 32), colorAt(far.png, 0, 0), 'the box is drawn')

    await c.refuses('render', {eye: [1, 1, 1]}, /'eye' and 'target' are given together/)
    await c.refuses('render', {eye: [1, 1, 1], target: [1, 1, 1]}, /are the same point/)
    await c.refuses('render', {views: ['top'], eye: [1, 1, 1], target: [0, 0, 0]}, /'views' can't be given with/)
  })

  test("a picture's size, field of view, exposure and point shadows can be given", async () => {
    await c.open('document.new', {discard: true})
    await box('Box', [1, 1, 1])
    const wide = await render({width: 128, height: 72})
    assert.deepEqual([wide.width, wide.height, decoded(wide.png).width, decoded(wide.png).height], [128, 72, 128, 72])
    assert.ok(wide.camera.orthoHeight > 0 && !('fov' in wide.camera), 'iso has no perspective')
    assert.equal((await again(wide)).changes.same, true)
    const sheet = await render({views: ['front', 'top'], width: 128, height: 72})
    assert.deepEqual([sheet.width, sheet.height, sheet.tiles[1].x], [256, 72, 128])

    const mine = {eye: [3, -3, 2], target: [0.5, 0.5, 0.5], size: 64}
    const narrow = await render({...mine, fov: 0.3})
    assert.ok(Math.abs(narrow.camera.fov - 0.3) < 1e-6)
    assert.notEqual(narrow.png, (await render(mine)).png)

    /* A scene with a lamp's light and a camera whose exposure fits it: 6, not 15. */
    await c.run('render.light.newObject', {name: 'Lamp', kind: 'point', location: [2, -2, 2]})
    const studio = {views: ['front'], preset: 'studio', bouncedLight: false, size: 64}
    const light = async (more: Any = {}) => colorAt((await render({...studio, ...more})).png, 32, 32)[0]
    const day = await light()
    const {object: camera} = await c.run('render.camera.newObject', {name: 'Cam', location: [0.5, -10, 0.5]})
    await c.run('render.lookAt', {object: camera, target: [0.5, 0.5, 0.5]})
    await c.script(`cdcc.set(ctx, 'scene.objects["Cam"].data.exposure', 6)`)
    assert.ok((await light()) > day + 40, "a view takes the camera's exposure in studio")
    assert.ok(Math.abs((await light({ev100: 15})) - day) <= 2, 'which ev100 overrides')
    assert.ok(Math.abs((await light({views: ['camera'], ev100: 15})) - day) <= 2, 'also through the camera')

    await render({...studio, pointShadowSize: 1024})
    await c.refuses('render', {pointShadowSize: 4096}, /'pointShadowSize' must be at most 2048/)
    await c.refuses('render', {width: 64}, /'width' and 'height' are given together/)
    await c.refuses('render', {width: 64, height: 64, size: 64}, /'size' can't be given with/)
    await c.refuses('render', {fov: 1}, /'fov' is given with 'eye' and 'target'/)
  })

  test('several views make one picture, which has no id', async () => {
    await overlapping()
    const four = await render({views: ['front', 'top', 'left', 'iso'], size: 100})
    assert.deepEqual([four.width, four.height, decoded(four.png).width], [200, 200, 200])
    assert.deepEqual(four.tiles, [
      {view: 'front', x: 0, y: 0}, {view: 'top', x: 100, y: 0}, {view: 'left', x: 0, y: 100}, {view: 'iso', x: 100, y: 100},
    ])
    assert.ok(!('id' in four), 'so it can not be compared with')
    await c.refuses('render', {views: ['iso', 'top', 'front'], size: 2048}, /6144 pixels wide, over the limit of 4096: each can be at most 1365 wide/)
    const tall = {views: ['front', 'back', 'left', 'right', 'top', 'bottom', 'iso'], width: 16, height: 2048}
    await c.refuses('render', tall, /6144 pixels high, over the limit of 4096: each can be at most 1365 high/)
  })

  test("the scene's camera is a view too", async () => {
    await overlapping()
    await c.refuses('render', {views: ['camera'], size: 64}, /camera/i)
    const {object: camera} = await c.run('render.camera.newObject', {location: [2, -20, 1.5]})
    await c.run('render.lookAt', {object: camera, target: [2, 0, 1.5]})
    const seen = await render({views: ['camera'], size: 64})
    assert.notEqual(decoded(seen.png).at(32, 32), decoded(seen.png).at(0, 0))
    await c.refuses('render', {views: ['camera', 'top']}, /can't be combined with others/)
  })

  test('without bounced light, the sky stays out of a room only with samples', async () => {
    await c.open('document.new', {discard: true})
    /* A room of 4 × 4 × 3 m, with no front wall. */
    await box('Floor', [4, 4, 0.2], [0, 0, -0.2])
    await box('Ceiling', [4, 4, 0.2], [0, 0, 3])
    await box('Left', [0.2, 4, 3], [-0.2, 0, 0])
    await box('Right', [0.2, 4, 3], [4, 0, 0])
    await box('Back', [4, 0.2, 3], [0, 4, 0])
    await c.run('render.light.newObject', {name: 'Sky', kind: 'environment'})
    const back = async (more: Any) => {
      const r = await render({views: ['front'], preset: 'studio', bouncedLight: false, size: 64, ...more})
      return {id: r.id, light: colorAt(r.png, 32, 32)[1]}
    }
    const one = await back({})
    const many = await back({samples: 32})
    assert.ok(many.light < one.light * 0.8, `the back wall: ${one.light} with one, ${many.light} with 32`)
    const same = await again(many)
    assert.deepEqual([same.changes.same, same.changes.shadedPixels], [true, 0], 'the same samples again')
    const sheet = await render({views: ['front', 'top'], preset: 'studio', bouncedLight: false, size: 64, samples: 32})
    assert.ok(Math.abs(colorAt(sheet.png, 32, 32)[1] - many.light) <= 2, 'in a picture of two views too')
    await c.refuses('render', {samples: 257}, /'samples' must be at most 256/)
  })

  test('light bounces with studio, unless it is turned off, and a comparison keeps what was given', async () => {
    await c.open('document.new', {discard: true})
    /* A lamp above a table top. The camera looks under it, at a part of the back wall that is in its shadow. */
    await box('Floor', [4, 4, 0.2], [0, 0, -0.2])
    await box('Left', [0.2, 4, 3], [-0.2, 0, 0])
    await box('Right', [0.2, 4, 3], [4, 0, 0])
    await box('Back', [4, 0.2, 3], [0, 4, 0])
    await box('Table', [3, 3, 0.05], [0.5, 0.5, 1])
    await c.run('render.light.newObject', {name: 'Lamp', kind: 'point', location: [2, 2, 2.5]})
    const {object: camera} = await c.run('render.camera.newObject', {name: 'Eye', location: [2, -3, 0.25]})
    await c.run('render.lookAt', {object: camera, target: [2, 4, 0.25]})
    await c.set('scene.objects["Eye"].data.exposure', 6)
    const picture = (more: Any) => render({views: ['camera'], size: 64, ...more})
    const under = (r: Any) => colorAt(r.png, 32, 32)[1]

    /* Each is compared with itself at once, as only the last few renders are kept. */
    const drawnAgain = async (more: Any) => {
      const r = await picture(more)
      const {changes} = await again(r)
      assert.deepEqual([changes.same, changes.changedPixels, changes.shadedPixels], [true, 0, 0], JSON.stringify(more))
      return r
    }
    const studio = await drawnAgain({preset: 'studio'})
    const on = await picture({preset: 'studio', bouncedLight: true})
    const off = await drawnAgain({preset: 'studio', bouncedLight: false})
    assert.equal(studio.png, on.png, 'on by default')
    assert.ok(under(off) < 5 && under(on) > 20, `under the table: ${under(off)} without, ${under(on)} with`)
    assert.deepEqual(studio.warnings, [])

    /* 32 rays by default. More are another picture, and a comparison draws it with as many. */
    assert.equal(studio.png, (await picture({preset: 'studio', rays: 32})).png, '32 rays by default')
    const more = await drawnAgain({preset: 'studio', rays: 128})
    assert.notEqual(more.png, studio.png, '128 rays')
    assert.equal(off.png, (await picture({preset: 'studio', bouncedLight: false, rays: 128})).png, 'no rays without bounced light')
    await c.refuses('render', {rays: 3}, /'rays' must be at least 4/)
    await c.refuses('render', {rays: 257}, /'rays' must be at most 256/)
    await c.refuses('render', {compareWith: more.id, rays: 32}, /'rays' can't be given with 'compareWith'/)

    /* Like `samples`, it can be given with inspect. There it is off by default. */
    const inspect = await drawnAgain({})
    assert.equal(inspect.png, (await picture({bouncedLight: false})).png)
    const both = await drawnAgain({bouncedLight: true})
    assert.notEqual(inspect.png, both.png)
    await c.refuses('render', {bouncedLight: 'yes'}, /'bouncedLight' must be/)
    await c.refuses('render', {compareWith: both.id, bouncedLight: false}, /'bouncedLight' can't be given with 'compareWith'/)
  })

  test('the shadows of the sun on wide ground are fine, unless the split is turned off', async () => {
    await c.open('document.new', {discard: true})
    await box('Ground', [600, 600, 1], [-300, -300, -1])
    await box('Post', [0.3, 0.3, 2], [0, 0, 0])
    const {object: sun} = await c.run('render.light.newObject', {name: 'Sun', kind: 'sun', location: [-5, -2, 4]})
    await c.run('render.lookAt', {object: sun, target: [0, 0, 0]})
    const {object: camera} = await c.run('render.camera.newObject', {name: 'Eye', location: [2, -6, 5]})
    await c.run('render.lookAt', {object: camera, target: [1.5, 0.5, 0]})
    const picture = (more: Any) => render({views: ['camera'], preset: 'studio', bouncedLight: false, size: 128, ...more})
    const automatic = await picture({})
    assert.equal(automatic.png, (await picture({sunShadowSplit: 'always'})).png, 'split by itself')
    const never = await picture({sunShadowSplit: 'never'})
    assert.notEqual(automatic.png, never.png, 'one map')
    await c.refuses('render', {sunShadowSplit: 'sometimes'}, /'sunShadowSplit' must be one of auto, always, never/)
    /* A comparison keeps the kind of shadow. */
    for (const before of [automatic, never]) {
      const {changes} = await again(before)
      assert.deepEqual([changes.same, changes.shadedPixels], [true, 0])
    }
  })

  test('a cut gives the exact areas of what it cuts, and of what overlaps', async () => {
    const {a, b} = await overlapping()
    const front = await render({views: ['front'], size: 128, cut: {side: 'front', at: 1.5}})
    assert.deepEqual(front.cutAreas, [
      {object: a, name: 'A', area: 12, filled: true}, {object: b, name: 'B', area: 4, filled: true},
    ])
    assert.deepEqual([front.cutAreaCount, front.overlapCount], [2, 1])
    assert.deepEqual(front.overlaps, [{objects: [a, b], names: ['A', 'B'], area: 2}])

    /* x = 3.5, from the other side. */
    const right = await render({size: 128, cut: {point: [3.5, 0, 0], normal: [1, 0, 0]}})
    assert.deepEqual(right.cutAreas.map((x: Any) => x.area), [9, 4])
    assert.deepEqual(right.overlaps.map((x: Any) => x.area), [4])
    /* x + y = 3 meets A in a line of 3√2, and B not at all. */
    const slanted = await render({size: 128, cut: {point: [3, 0, 0], normal: [2, 2, 0]}})
    assert.deepEqual([slanted.cutAreas.length, slanted.cutAreas[0].name, slanted.overlaps], [1, 'A', []])
    assert.ok(Math.abs(slanted.cutAreas[0].area - 9 * Math.SQRT2) < 1e-4)

    const alone = await render({size: 128, hide: [b], cut: {side: 'front', at: 1.5}})
    assert.deepEqual([alone.cutAreas.map((x: Any) => x.name), alone.overlaps], [['A'], []])
    const sheet = await render({views: ['front', 'iso'], size: 128, cut: {side: 'front', at: 1.5}})
    assert.deepEqual([sheet.cutAreas, sheet.overlaps], [front.cutAreas, front.overlaps])
    assert.equal((await c.call('info')).document.unsaved, true)
    assert.deepEqual(await c.get('complexes[0].faces.length'), 6, 'the document is not cut')
  })

  test('two linked duplicates can be cut together', async () => {
    await c.open('document.new', {discard: true})
    const first = await box('Leg', [1, 1, 2])
    const {objects} = await c.run('core.object.duplicate', {objects: [first], linkData: true})
    await c.set('scene.objects[1].transform.location', [3, 0, 0])
    assert.deepEqual(await c.get('scene.objects[0].data'), await c.get('scene.objects[1].data'), 'one complex')
    /* Twice at one place: the second takes what the first one kept. */
    for (const views of [['front'], ['iso']]) {
      const cut = await render({views, size: 128, cut: {side: 'front', at: 0.5}})
      assert.equal(objects.length, 1)
      assert.deepEqual(cut.cutAreas.map((x: Any) => [x.area, x.filled]), [[2, true], [2, true]])
      assert.deepEqual(cut.overlaps, [])
    }
    await c.set('scene.objects[1].transform.location', [0.75, 0, 0])
    const close = await render({size: 128, cut: {side: 'front', at: 0.5}})
    assert.deepEqual(close.overlaps.map((x: Any) => x.area), [0.5])
  })

  test('hidden objects are missing, and isolated ones alone', async () => {
    const {a, b} = await overlapping()
    const small = {views: ['front'], size: 96}
    const both = await render(small)
    const noB = await render({...small, hide: [b]})
    const onlyA = await render({...small, isolate: [object('A')]})
    assert.equal(noB.png, onlyA.png)
    assert.notEqual(noB.png, both.png)

    /* Nothing is drawn for a light or a group, so hiding them does nothing. A group's children stay. */
    const {object: light} = await c.run('render.light.newObject', {location: [0, 0, 9]})
    const {object: group} = await c.run('core.object.new', {name: 'Group'})
    await c.run('core.object.setParent', {parent: group, objects: [a, b]})
    assert.equal((await render({...small, hide: [light, group]})).png, both.png)
    assert.equal((await render({...small, isolate: [a, light]})).png, onlyA.png)
    assert.equal((await render({...small, isolate: [a, b], hide: [b]})).png, onlyA.png)

    await c.refuses('render', {isolate: []}, /'isolate' is empty/)
    await c.refuses('render', {isolate: [group]}, /nothing is drawn for the objects in 'isolate'/, 'FailedPrecondition')
    await c.refuses('render', {hide: [at('complexes[0]')]}, /'hide\[0\]' isn't an object in the active scene/, 'NotFound')
    await c.refuses('render', {hide: [object('C')]}, /no such item in 'objects'/, 'NotFound')
    await c.refuses('render', {hide: ['A']}, /'hide\[0\]' must be \{"ref": "..."\} or \{"path": "..."\}/)
  })

  test('comparing says whether an edit is seen, and which objects and faces changed', async () => {
    const {b} = await overlapping()
    const first = await render({views: ['front'], size: 128, cut: {side: 'front', at: 0.5}})
    const same = await again(first)
    assert.deepEqual(same.changes, {documentChanged: false, same: true, changedPixels: 0, shadedPixels: 0, objects: [], faces: {count: 0, first: []}})
    assert.ok(!('png' in same) && same.id !== first.id)
    assert.deepEqual(same.cutAreas, first.cutAreas)

    /* In front of the cut, so it is left out. */
    await box('Cut away', [1, 0.25, 1])
    const unseen = await again(first)
    assert.deepEqual([unseen.changes.same, unseen.changes.shadedPixels, unseen.changes.documentChanged], [true, 0, true])

    await c.set('scene.objects["B"].transform.location', [3, 1, 1.5])
    const moved = await again(first)
    const {changes} = moved
    assert.deepEqual([changes.same, changes.documentChanged], [false, true])
    assert.ok(changes.changedPixels > 100, String(changes.changedPixels))
    assert.ok(changes.objects.some((o: Any) => o.name === 'B' && o.object.ref === b.ref))
    assert.ok(changes.faces.count > 0 && changes.faces.first[0].ref.includes('.faces['))
    assert.equal(decoded(moved.png).width, 128)
    /* Orange where the shape changed: the strip that B left, right of A. */
    const p = decoded(changes.png)
    let orange = 0
    for (let y = 0; y < 128; y++) {
      for (let x = 0; x < 128; x++) {
        const [r, g, bl] = [p.at(x, y) & 255, (p.at(x, y) >> 8) & 255, (p.at(x, y) >> 16) & 255]
        if (r > g + 40 && g > bl + 20) orange++
      }
    }
    assert.ok(Math.abs(orange - changes.changedPixels) < changes.changedPixels / 4, `${orange} orange, ${changes.changedPixels} changed`)

    /* Each comparison can be compared with, and undo brings the first picture back. */
    await c.about('undo')
    const back = await again(moved)
    assert.equal(back.changes.same, false)
    await c.about('undo')
    assert.equal((await again(back)).changes.same, true)
  })

  test('a new material only shades pixels', async () => {
    await overlapping()
    const first = await render({size: 96})
    const {material} = await c.run('render.material.new', {name: 'Red', baseColor: [1, 0, 0]})
    await c.run('render.material.assign', {target: object('B'), material})
    const {changes, png: picture} = await again(first)
    assert.deepEqual([changes.same, changes.changedPixels, changes.documentChanged], [true, 0, true])
    assert.ok(changes.shadedPixels > 100 && picture && changes.png)
  })

  test('comparing keeps the view when the scene grows, and lists at most 100 faces', async () => {
    await c.open('document.new', {discard: true})
    await box('Plate', [4, 4, 0.1])
    const first = await render({views: ['top'], size: 400})
    await c.script(`for (let i = 0; i < 144; i++) forgedcc.box(ctx, [0.2, 0.2, 0.2], {name: 'Pin', origin: [0.05 + (i % 12) / 3, 0.05 + Math.floor(i / 12) / 3, 0.1]})
      forgedcc.box(ctx, [50, 1, 1], {name: 'Far', origin: [10, 0, 0]})`)
    const {changes} = await again(first)
    assert.equal(changes.objects.length, 145, 'the pins and the plate')
    assert.equal(changes.faces.count, 145)
    assert.equal(changes.faces.first.length, 100)
  })

  test('comparing with a hidden or an isolated object that was deleted since, and brought back', async () => {
    const {a, b} = await overlapping()
    await box('C', [1, 1, 1], [0, 0, 4])
    const hidden = await render({size: 96, hide: [b]})
    const isolated = await render({size: 96, isolate: [b]})
    await c.run('core.object.delete', {objects: [b]})
    assert.equal((await again(hidden)).changes.same, true)
    const {changes, png: empty} = await again(isolated)
    assert.deepEqual(changes.objects.map((o: Any) => [o.object, o.name]), [[b, null]], 'and A does not appear')
    assert.equal(decoded(empty).at(48, 48), decoded(empty).at(0, 0))
    await c.about('undo')
    /* It is hidden again, or alone again. */
    assert.equal((await again(hidden)).changes.same, true)
    assert.equal((await again(isolated)).changes.same, true)
    /* An object that is new since is left out, too. */
    await box('D', [9, 9, 9])
    assert.equal((await again(isolated)).changes.same, true)
    assert.ok(a.ref)
  })

  test('comparing is refused when another scene is active', async () => {
    await overlapping()
    const first = await render({size: 64})
    await c.script('cdcc.setScene(ctx, cdcc.newScene(ctx, "Two"))')
    await c.refuses('render', {compareWith: first.id}, /shows another scene than the one that is active now/, 'FailedPrecondition')
    const {items} = (await c.about('document.summary', {list: 'scenes'})).scenes
    const main = items.find((s: Any) => s.name === 'Scene')
    await c.script(`cdcc.setScene(ctx, new cdcc.Ref(${JSON.stringify(main.ref)}))`)
    assert.equal((await again(first)).changes.same, true)
  })

  test('the 4 renders used last are kept, until the document is replaced', async () => {
    const small = {size: 32}
    await overlapping()
    const ids: string[] = []
    for (let i = 0; i < 4; i++) ids.push((await render(small)).id)
    /* This one is used again, so the second is the oldest now. */
    const newest = await again({id: ids[0]})
    const old = /only the 4 used last are kept/
    await c.refuses('render', {compareWith: ids[1]}, old, 'NotFound')
    await again({id: ids[0]})
    assert.equal(new Set([...ids, newest.id]).size, 5)
    await c.refuses('render', {compareWith: ids[0], size: 32}, /'size' can't be given with 'compareWith'/)

    /* A script that fails may put the document's copy in its place. */
    await c.scriptFails('cdcc.setScene(ctx, undefined); throw new Error("x")', /x/)
    await c.refuses('render', {compareWith: ids[0]}, old, 'NotFound')
    const last = await render(small)
    await overlapping()
    await c.refuses('render', {compareWith: last.id}, old, 'NotFound')
  })

  test('with a path, the pictures are written to files', async () => {
    await overlapping()
    const first = await render({size: 64, path: 'renders/first.png'})
    assert.equal(first.path, join(folder, 'first.png'))
    assert.ok(!('png' in first))
    assert.equal(pngPixels(readFileSync(first.path)).width, 64)
    const second = join(folder, 'second.png')
    const same = await again(first, {path: second})
    assert.ok(!('path' in same) && !existsSync(second), 'nothing to see')
    await box('C', [1, 1, 1], [0, 0, 3])
    const changed = await again(first, {path: second})
    assert.deepEqual([changed.path, changed.changes.path], [second, join(folder, 'second-changes.png')])
    assert.deepEqual(readdirSync(folder), ['first.png', 'second-changes.png', 'second.png'])
    await c.refuses('render', {path: 'renders/table.forge'}, /'path' must end in \.png/)
    await c.refuses('render', {size: 32, path: 'none/x.png'}, /can't write .*x\.png: there is no such file or folder/, 'NotFound')
  })

  test("a material's image is found beside the document's file", async () => {
    await c.open('document.new', {discard: true})
    await box('Box', [1, 1, 1])
    writeFileSync(join(folder, 'green.png'), png(4, 4, new Uint8Array(48).map((_, i) => (i % 3 === 1 ? 255 : 0))))
    const {material} = await c.run('render.material.new', {name: 'M'})
    await c.run('render.material.assign', {target: object('Box'), material})
    await c.run('render.material.newNetwork', {material})
    const {image} = await c.run('render.image.open', {path: 'green.png', name: 'Green'})
    await c.script(`const net = 'materials[0].network'
      const count = cdcc.get(ctx, net + '.nodes.length')
      const ids = Array.from({length: count}, (_, i) => i).filter((i) => cdcc.get(ctx, net + '.nodes[' + i + '].type') === 'render.shader.principled')
      const texture = cdcc.addGraphNode(ctx, net, 'render.shader.imageTexture', 0, 0)
      const place = cdcc.addGraphNode(ctx, net, 'render.shader.geometry', 0, 0)
      cdcc.addGraphLink(ctx, net, place, 'position', texture, 'vector')
      cdcc.addGraphLink(ctx, net, place, 'normal', texture, 'normal')
      cdcc.addGraphLink(ctx, net, texture, 'color', Number(cdcc.get(ctx, net + '.nodes[' + ids[0] + '].id')), 'baseColor')
      cdcc.set(ctx, net + '.nodes[#' + texture + '].params.image', new cdcc.Ref(${JSON.stringify(image.ref)}))`)
    const lost = await render({views: ['front'], size: 32})
    assert.match(lost.warnings.join(), /green\.png/)
    await c.about('document.save', {path: join(folder, 'box.forge')})
    const found = await render({views: ['front'], size: 32})
    assert.deepEqual(found.warnings, [])
    const [r, g, b] = colorAt(found.png, 16, 16)
    assert.ok(g > 100 && r < g / 2 && b < g / 2, String([r, g, b]))
  })

  test('wrong parameters are refused before anything is drawn', async () => {
    const wrong: [Any, RegExp][] = [
      [{views: []}, /'views' must have at least 1 item/],
      [{views: ['frnt']}, /'views\[0\]' must be one of iso, front, .*, not "frnt"/],
      [{size: 2049}, /'size' must be at most 2048/],
      [{size: 15}, /'size' must be at least 16/],
      [{size: 64.5}, /'size' must be a whole number/],
      [{preset: 'bright'}, /'preset' must be one of inspect, studio/],
      [{cut: {side: 'front'}}, /'cut' takes either "side" and "at", or "point" and "normal"/],
      [{cut: {side: 'front', at: '1'}}, /'cut\.at' must be of type number, not string/],
      [{cut: {point: [0, 0], normal: [0, 0, 1]}}, /'cut\.point' must have at least 3 items/],
      [{cut: {plane: 1}}, /'cut' must have only side, at, point, normal, not 'plane'/],
      [{hide: {}}, /'hide' must be of type array, not object/],
    ]
    for (const [params, message] of wrong) assert.equal((await c.refuses('render', params, message)).code, -32602)
    await c.refuses('render', {cut: {point: [0, 0, 0], normal: [0, 0, 0]}}, /cut\.normal is \(0, 0, 0\)/, 'InvalidArgument')
    await c.script('cdcc.setScene(ctx, undefined)')
    await c.refuses('render', {}, /no scene is active/, 'FailedPrecondition')
  })

  test('no render from before a restart is known after it', async () => {
    await overlapping()
    const first = await render({size: 32})
    const pid = c.workerPid()
    process.kill(pid)
    await gone(pid)
    assert.equal((await c.request('render', {document: c.document, compareWith: first.id})).error?.data?.status, 'NotRun')
    await c.refuses('render', {compareWith: first.id}, /no render/, 'NotFound')
  })
})

test('a render that takes too long says what to do about it', async () => {
  const c = new DocumentClient({args: ['--time-limit', '1']})
  await c.open()
  await c.run('ubertopo.complex.box')
  const r = await c.request('render', {document: c.document, views: ['iso', 'front', 'top', 'left'], size: 2048})
  assert.deepEqual([r.error?.code, r.error?.data?.status], [-32002, 'Ended'])
  assert.match(r.error!.message, /time limit of 1 s\)\. Ask for a smaller size or fewer views, or start the session with a longer --time-limit\. The document/)
  assert.equal(await c.get('complexes.length'), 1)
  await c.close()
})
