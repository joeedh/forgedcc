/**
 * A fenced site with a gate, camera masts, lamps, buildings and a wood: the graph `small_site` of UberTopo's plan 9, made
 * from UberTopo's own text (site_maker.ts). It checks what only forgedcc can: a change of a joint moves its parts in the
 * picture and nothing else, clicks and pictures give the same parts, a cut fills what is solid, and scripts can edit the lists.
 *
 * The cases share one document, because making it takes most of the time. Each leaves it as it was.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import type {Context, Writable} from 'coredcc-script'
import {elementPath, pickKey, undoGroup, updateGenerated} from 'forgedcc-script'

import {makeSite, paintSite, PARTS, VALUES, type Part, type Site} from './site_maker.ts'
import {viewFromAbove} from './stand_plants.ts'
import {differing, faceOf, gpu, hostOf, ok, open, rendered, renderer, settings, values, type RenderResult, type RenderSettings} from './support.ts'

let made: Site | undefined
function site(): Site {
  if (made) return made
  made = makeSite(open().ctx)
  paintSite(made.ctx)
  return made
}
type Row = Record<string, string | number>
const listAt = (value: keyof typeof VALUES) => cdcc.get(site().ctx, site().graph.at(VALUES[value])) as unknown as Row[]
/** Sets a number of the graph and updates the blocks. Gives the nodes that ran, and the blocks that show something else. */
function change(value: keyof typeof VALUES, member: string, to: Writable) {
  cdcc.set(site().ctx, site().graph.at(VALUES[value]) + member, to)
  const runs = updateGenerated(site().ctx)
  for (const r of runs) assert.equal(r.state, 'Ready', r.error)
  return {nodes: runs.reduce((sum, r) => sum + r.opRuns, 0), changed: runs.filter((r) => r.changed).map((r) => r.name)}
}

type Camera = RenderSettings & {orthographic: boolean; orthoHeight: number; farClip: number}
/** A square of so many metres from above, without perspective. */
const above = (x: number, y: number, size: number) => (s: Camera) => {
  s.lookFrom(x, y, 400, x, y, 0)
  s.orthographic = true
  s.orthoHeight = size
}
function draw(ctx: Context, width: number, height: number, look: (s: Camera) => void): RenderResult {
  using s = settings(width, height) as Camera
  s.cameraFrom = 'settings'
  s.farClip = 1000
  s.faces = s.depth = s.normals = true
  look(s)
  return rendered(renderer()(hostOf(ctx), s))
}
/** The material that the graph gives the face at a pixel, by the face, which is asked once. '' beside everything. */
const materials = new Map([['', '']])
function materialAt(ctx: Context, r: RenderResult, x: number, y: number): string {
  const ref = r.faceAt(x, y)
  if (!materials.has(ref)) materials.set(ref, cdcc.get(ctx, `${elementPath(ctx, ref)}.material`) as string)
  return materials.get(ref) as string
}
const radians = (degrees: number) => (degrees * Math.PI) / 180
/** Where a point beside a turned part is: `ahead` along its direction and `left` of it. */
const beside = (x: number, y: number, degrees: number, ahead: number, left = 0): [number, number] => {
  const [c, s] = [Math.cos(radians(degrees)), Math.sin(radians(degrees))]
  return [x + ahead * c - left * s, y + ahead * s + left * c]
}

/** The gate's leaves: their hinges, and the direction of each when both are open by `degrees`. */
const leaves = (degrees: number) => [
  {x: 8.14, y: -10, direction: degrees},
  {x: 15.86, y: -10, direction: 180 - degrees},
]
/** How long the camera's part in front of its axis is on average, and how far it is to the left of the mast. */
const CAMERA = [0.2, 0.23]

test('site: all its parts are there, and only the trees are copies', () => {
  const {ctx} = site()
  const runs = updateGenerated(ctx)
  assert.deepEqual(runs.map((r) => [r.name, r.state, r.error]).sort(), Object.keys(PARTS).map((name) => [name, 'Ready', '']).sort())
  assert.deepEqual(runs.filter((r) => r.bodyCopies > 0).map((r) => [r.name, r.bodyCopies]), [['Trees', 419]])

  /* The parts by the material of their faces, and which of them have doors. */
  const parts = (block: Part) => {
    const found = new Map<string, Set<unknown>>()
    const count = Number(cdcc.get(ctx, `generated["${block}"].faces.length`))
    for (let i = 0; i < count; i++) {
      const [material, placement] = ['material', 'placement'].map((m) => cdcc.get(ctx, `generated["${block}"].faces[${i}].${m}`))
      found.set(material as string, (found.get(material as string) ?? new Set()).add(placement))
    }
    return Object.fromEntries([...found].map(([material, placements]) => [material, placements.size]))
  }
  const buildings = {brick: 3, bitumen: 3, concrete: 3, glass: 3, wood: 3}
  assert.deepEqual(parts('Site'), {...buildings, fence: 1, steel: 97, gate: 2, asphalt: 1}, '95 posts of the fence and 2 of the gate')
  assert.deepEqual(parts('Lamps'), {steel: 6, lamp: 6})
  assert.deepEqual(parts('Masts'), {steel: 8, camera: 4}, 'poles, pan units and cameras')
  const plants = ['Trees', 'Shrubs'].map((block) => Number(cdcc.get(ctx, `generated["${block}"].faces.length`)) / 61)
  assert.deepEqual(plants, [419, 19], 'a plant has its foot and five rings of 12 faces')
})

test('render: the gate closes, and only its leaves move', {skip: gpu}, (t) => {
  const {ctx} = site()
  const look = (s: Camera) => s.lookFrom(9, -27, 117, 12, -8, 109.5)
  using open = draw(ctx, 256, 192, look)
  const {nodes, changed} = change('gate', '', 15)
  assert.deepEqual(changed, ['Site'])
  assert.ok(nodes <= 8, `${nodes} nodes ran`)
  using nearlyClosed = draw(ctx, 256, 192, look)

  let seen = 0, other = 0
  const placements = new Set<string>()
  for (let y = 0; y < open.height; y++) {
    for (let x = 0; x < open.width; x++) {
      const [before, after] = [open, nearlyClosed].map((r) => materialAt(ctx, r, x, y) === 'gate')
      if (!before && !after) other += +(open.faceAt(x, y) !== nearlyClosed.faceAt(x, y) || open.depthAt(x, y) !== nearlyClosed.depthAt(x, y))
      for (const [r, degrees, is] of [[open, 60, before], [nearlyClosed, 15, after]] as const) {
        if (!is) continue
        /* A leaf is 6 cm thick and 3.84 m long, from its hinge on. */
        const at = values(r.positionAt(x, y))
        const [left, right] = leaves(degrees)
        const hinge = at[0] < 12 ? left : right
        const [c, s] = [Math.cos(radians(hinge.direction)), Math.sin(radians(hinge.direction))]
        const [dx, dy] = [at[0] - hinge.x, at[1] - hinge.y]
        assert.ok(Math.abs(dy * c - dx * s) < 0.035 && dx * c + dy * s > -0.01 && dx * c + dy * s < 3.85, `a leaf at ${at} for ${degrees} degrees`)
        placements.add(faceOf(ctx, 'Site', r.faceAt(x, y)).placement)
        seen++
      }
    }
  }
  t.diagnostic(`${seen} pixels of leaves, ${other} others changed; ${nodes} nodes ran`)
  assert.ok(seen > 2000 && placements.size === 2, `${seen} pixels of ${placements.size} leaves`)
  assert.equal(other, 0)

  cdcc.undo(ctx)
  using back = draw(ctx, 256, 192, look)
  assert.ok(differing(open, nearlyClosed) > 1000)
  assert.equal(differing(open, back), 0, 'undone, it is the first picture')
})

test('render: one of the four cameras turns', {skip: gpu}, () => {
  const {ctx} = site()
  const masts = listAt('masts')
  const pictures = () => masts.map(({x, y}) => draw(ctx, 96, 96, above(x as number, y as number, 2.4)))
  /* The middle of the camera's pixels, against where its direction puts it. */
  const check = (r: RenderResult, mast: Row, pan: number, tilt: number) => {
    const points: number[][] = []
    for (let y = 0; y < r.height; y++) {
      for (let x = 0; x < r.width; x++) {
        if (materialAt(ctx, r, x, y) === 'camera') points.push(values(r.positionAt(x, y)))
      }
    }
    assert.ok(points.length > 100, `${points.length} pixels of the camera ${mast.key}`)
    const middle = [0, 1].map((k) => points.reduce((sum, p) => sum + p[k], 0) / points.length)
    const wanted = beside(mast.x as number, mast.y as number, pan, CAMERA[0] * Math.cos(radians(tilt)), CAMERA[1])
    assert.ok(Math.hypot(middle[0] - wanted[0], middle[1] - wanted[1]) < 0.06, `${mast.key}: ${middle} and not ${wanted}`)
  }
  const [pans, tilts] = [listAt('pans'), listAt('tilts')].map((list) => list.map((row) => row.number as number))
  const before = pictures()
  before.forEach((r, i) => check(r, masts[i], pans[i], tilts[i]))
  assert.deepEqual(change('pans', '[2].number', 60).changed, ['Masts'])
  const after = pictures()
  assert.deepEqual(after.map((r, i) => differing(r, before[i]) > 0), [false, false, true, false])
  check(after[2], masts[2], 60, tilts[2])
  cdcc.undo(ctx)
  const back = pictures()
  assert.deepEqual(back.map((r, i) => differing(r, before[i])), [0, 0, 0, 0])
  for (const r of [...before, ...after, ...back]) r[Symbol.dispose]()
})

test('render: a click on a leaf, a lamp and a camera gives that part, as the picture does', {skip: gpu}, () => {
  const {ctx} = site()
  const found = new Set<string>()
  const click = (block: Part, material: string, [x, y]: [number, number]) => {
    const hit = pickKey(ctx, viewFromAbove(x, y, 1, 33), 16.5, 16.5)
    assert.ok(hit, `nothing at ${x} ${y}`)
    using r = draw(ctx, 33, 33, above(x, y, 1))
    const face = faceOf(ctx, block, r.faceAt(16, 16))
    assert.deepEqual([hit.generated, hit.path, face.material], [block, face.path, material])
    found.add(face.placement)
    return hit
  }
  const clickLeaves = (degrees: number) => leaves(degrees).map(({x, y, direction}) => click('Site', 'gate', beside(x, y, direction, 1.9)))
  const first = clickLeaves(60)
  const [lamps, masts] = [listAt('lamps'), listAt('masts')]
  const nearest = (rows: Row[], [x, y]: number[]) => {
    const far = ({x: a, y: b}: Row) => Math.hypot((a as number) - x, (b as number) - y)
    return rows.reduce((a, b) => (far(b) < far(a) ? b : a)).key
  }
  for (const {key, x, y, direction} of lamps) {
    const {pick} = click('Lamps', 'lamp', beside(x as number, y as number, direction as number, 0.6))
    assert.equal(nearest(lamps, pick.point as number[]), key)
  }
  masts.forEach(({key, x, y}, i) => {
    const {pick} = click('Masts', 'camera', beside(x as number, y as number, listAt('pans')[i].number as number, CAMERA[0], CAMERA[1]))
    assert.equal(nearest(masts, pick.point as number[]), key)
  })
  assert.equal(found.size, 2 + 6 + 4, 'each is a part of its own')

  change('gate', '', -35)
  assert.deepEqual(clickLeaves(-35).map((hit) => hit.key), first.map((hit) => hit.key), 'a leaf keeps its key when it moves')
  cdcc.undo(ctx)
})

test('render: a cut fills the ground and the poles, and leaves the rooms open', {skip: gpu}, (t) => {
  const {ctx, objects} = site()
  const areas = (r: RenderResult) => {
    const all = new Map(Array.from(r.cutAreas(), (line) => [line.slice(line.indexOf(' ') + 1), Number(line.split(' ')[0])]))
    return (part: Part) => all.get(objects[part].text) ?? 0
  }
  /* An upright plane through the office, which has its middle at (-10, 25) and is 10 m deep. */
  using all = draw(ctx, 880, 160, (s) => {
    s.lookFrom(-300, 0, 100, -10, 0, 100)
    s.orthographic = true
    s.orthoHeight = 40
    ok(s.cutAt('left', -10))
  })
  let pixels = 0
  for (let y = 0; y < all.height; y++) for (let x = 0; x < all.width; x++) pixels += +(all.isCut(x, y) && all.objectOf(all.idAt(x, y)) === objects.Ground.text)
  const ground = areas(all)('Ground')
  t.diagnostic(`the ground's cut face has ${ground} m², and ${pixels / 16} m² of pixels`)
  assert.ok(Math.abs(pixels / 16 - ground) < 0.005 * ground, `${pixels / 16} m² of pixels, and not ${ground}`)

  using office = draw(ctx, 140, 140, (s) => {
    s.lookFrom(-300, 25, 113, -10, 25, 113)
    s.orthographic = true
    s.orthoHeight = 14
    ok(s.cutAt('left', -10))
  })
  /* From the south, which is on the right, to the north. The floor is where the ground's cut face ends. */
  const tops = Array.from({length: 88}, (_, i) => {
    const column = 26 + i
    const isGround = (y: number) => office.isCut(column, y) && office.objectOf(office.idAt(column, y)) === objects.Ground.text
    const rows = Array.from({length: office.height}, (_, y) => y)
    const top = rows.findIndex(isGround)
    assert.ok(top > 0 && rows.slice(top).every(isGround), `the ground has a hole in the column ${column}`)
    assert.ok(rows.slice(0, top).every((y) => !office.isCut(column, y)), `a room is filled in the column ${column}`)
    return top
  })
  assert.equal(new Set(tops).size, 1, `level ground under the office: ${tops}`)

  /* A level plane through the poles, which have 12 sides, and the trees. */
  using level = draw(ctx, 64, 64, (s) => (above(0, 0, 200)(s), ok(s.cutAt('top', 112))))
  const pole = (radius: number) => 6 * Math.sin(Math.PI / 6) * radius ** 2
  const [masts, lamps] = [areas(level)('Masts'), areas(level)('Lamps')]
  assert.ok(Math.abs(masts - 4 * pole(0.12)) < 1e-3 && Math.abs(lamps - 6 * pole(0.07)) < 1e-3, `masts ${masts} m², lamps ${lamps} m²`)
})

test('site: a script edits the lists of places and poses, as one undo step', () => {
  const {ctx, graph} = site()
  const [lamps, poses] = [graph.at(VALUES.lamps), graph.at(VALUES.poses)]
  const clickAt = (x: number, y: number) => pickKey(ctx, viewFromAbove(x, y, 1, 100), 50, 50)
  const pickedAt = (x: number, y: number) => {
    const hit = clickAt(x, y)
    return hit && [hit.generated, cdcc.get(ctx, `${hit.path}.material`)]
  }
  assert.deepEqual(pickedAt(30, 5.6), ['Ground', 'grass'])
  const l1 = clickAt(4, -7.4)?.key
  assert.ok(l1)
  const faces = cdcc.get(ctx, 'generated["Lamps"].faces.length')
  undoGroup(ctx, 'One more lamp, and all cameras tilted by 30 degrees', () => {
    /* In front of the others, which keep their keys. */
    const {index} = cdcc.run(ctx, 'core.list.insert', {path: lamps, index: 0}) as {index: number}
    cdcc.set(ctx, `${lamps}[${index}]`, {key: 'l7', x: 30, y: 5, direction: 90})
    cdcc.set(ctx, `${poses}[1]`, {joint: 'tilt', column: '', times: 0, plus: 30})
  })
  assert.deepEqual(listAt('lamps').map((row) => row.key), ['l7', 'l1', 'l2', 'l3', 'l4', 'l5', 'l6'])
  assert.deepEqual(updateGenerated(ctx).filter((r) => r.changed).map((r) => r.name).sort(), ['Lamps', 'Masts'])
  assert.deepEqual(pickedAt(30, 5.6), ['Lamps', 'lamp'])
  assert.equal(clickAt(4, -7.4)?.key, l1)
  listAt('masts').forEach(({x, y}, i) => {
    const pan = listAt('pans')[i].number as number
    const hit = clickAt(...beside(x as number, y as number, pan, 0.2, CAMERA[1]))
    /* The camera's upper side looks up, and with a tilt of 30 degrees 30 degrees away from that. */
    assert.ok(hit && Math.abs((hit.pick.normal as number[])[2] - Math.cos(radians(30))) < 1e-3, `${hit?.pick.normal}`)
  })
  cdcc.undo(ctx)
  assert.equal(listAt('lamps').length, 6)
  assert.deepEqual(pickedAt(30, 5.6), ['Ground', 'grass'])
  assert.equal(cdcc.get(ctx, 'generated["Lamps"].faces.length'), faces)
})

/** What the frame says about objects that aren't drawn, and about errors in outputs that no object shows. */
function troubles(ctx: Context): {drawn: number; warnings: string[]} {
  using s = settings(32, 32)
  using r = renderer()(hostOf(ctx), s)
  const warnings = Array.from({length: r.warningCount()}, (_, i) => r.warning(i))
  return {drawn: r.objectsDrawn, warnings: warnings.filter((w) => /n't drawn: |No object shows/.test(w))}
}

test('render: an error is explained with the row of its table, and only what depends on it is gone until it is undone', {skip: gpu}, () => {
  const {ctx, graph} = site()
  const names = Object.keys(PARTS) as Part[]
  const versions = () => names.map((name) => cdcc.get(ctx, `generated["${name}"].version`))
  const look = (s: Camera) => s.lookFrom(70, -80, 160, 10, 15, 105)
  using before = draw(ctx, 160, 120, look)
  const errors: [keyof typeof VALUES, string, Writable, Part[], RegExp][] = [
    ['gate', '', 120, ['Site'], /its joint "left" has the value 120, but -100 to 100 degrees are allowed/],
    ['pans', '[2].number', 200, ['Masts'], /in the copy "north_east" the joint "pan" has the value 200, but -180 to 180 degrees are allowed/],
    ['spacings', '[1].number', 0, ['Site'], /^building\/\d+ \(for row 1 \(key "store"\)\): .*spacing is 0, but has to be above 0/],
    ['poses', '[1].joint', 'tild', ['Masts'], /the assembly has no joint "tild"; it has "pan", "tilt"/],
    /* The bend's corner goes 49 m to the north, and the road into the level ground of the entrance. */
    ['road', '[1].y', 5, ['Ground', 'Trees', 'Shrubs'],
      /the road with its slopes covers a part of the level place "entrance".* it has to move [\d.]+ m to the right there/],
  ]
  for (const [value, member, to, gone, message] of errors) {
    const old = versions()
    cdcc.set(ctx, graph.at(VALUES[value]) + member, to)
    const runs = updateGenerated(ctx)
    const failed = runs.filter((r) => r.state === 'Failed')
    assert.deepEqual(failed.map((r) => r.name).sort(), [...gone].sort(), value)
    for (const r of failed) assert.match(r.error, message)
    /* The new road moves the ground, which carries the parts that stay. */
    if (value !== 'road') {
      const now = versions()
      names.forEach((name, i) => assert.equal(now[i] === old[i], !gone.includes(name), `${value}: ${name}`))
    }
    const {drawn, warnings} = troubles(ctx)
    assert.equal(drawn, names.length - gone.length, value)
    assert.ok(warnings.length === 1 && warnings[0].endsWith(`: graph ${failed[0].error}.`), warnings.join('\n'))
    for (const name of names) assert.equal(warnings[0].includes(`'${name}'`), gone.includes(name), warnings[0])
    cdcc.undo(ctx)
    /* Or the next error would find blocks that still show this one, and their versions would change. */
    updateGenerated(ctx)
  }
  using after = draw(ctx, 160, 120, look)
  assert.equal(differing(before, after), 0)
})

test('render: an error in an output that no object shows is told, and nothing is missing', {skip: gpu}, () => {
  const {ctx, graph} = site()
  cdcc.set(ctx, 'generated["Masts"].output', PARTS.Lamps)
  assert.deepEqual(troubles(ctx), {drawn: 6, warnings: []})
  cdcc.set(ctx, `${graph.at(VALUES.pans)}[2].number`, 200)
  const told = troubles(ctx)
  assert.equal(told.drawn, 6)
  assert.equal(told.warnings.length, 1, told.warnings.join('\n'))
  assert.match(told.warnings[0], /^Graph .*the joint "pan" has the value 200.* No object shows the output 'masts', which has no value because of this\.$/)
  assert.deepEqual(troubles(ctx), told, 'each time, and not only once')
  /* Once an object shows it, that object is named instead. */
  cdcc.set(ctx, 'generated["Masts"].output', PARTS.Masts)
  const shown = troubles(ctx)
  assert.ok(shown.drawn === 5 && shown.warnings.length === 1, shown.warnings.join('\n'))
  assert.match(shown.warnings[0], /^Object 'Masts' isn't drawn: graph /)
  for (let i = 0; i < 3; i++) cdcc.undo(ctx)
  assert.deepEqual(troubles(ctx), {drawn: 6, warnings: []})
})
