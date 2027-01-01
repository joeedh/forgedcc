/**
 * Sheets that cross each other on purpose (docs/scripting-geometry.md, "Sheets that cross"; UberTopo's plan
 * 2026-12-28-crossing-sheets): the option `crossing` of makeComplex and addFace, `allowCrossing` and `forbidCrossing`, what
 * they refuse, undo and saving. Then pictures: crossing cards in one mesh against the same cards as separate objects, plain,
 * with bounced light, with averaged normals and cut open.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import {Session, type Context, type Ref} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'
import {addFace, allowCrossing, box, cutBands, extrude, forbidCrossing, idsOf, makeComplex, setPositions, shadeSmooth, topology, undoGroup, type MakeComplexOptions} from 'forgedcc-script'

import {gpu, hostOf, ok, open, rendered, renderer, settings, values, type RenderResult, type RenderSettings} from './support.ts'

/** Four corners, 3 numbers each. */
type Card = number[]
/* Two upright cards that cross in the z axis, and one that leans through both. */
const ALONG_X: Card = [-1, 0, 0, 1, 0, 0, 1, 0, 2, -1, 0, 2]
const ALONG_Y: Card = [0, -1, 0, 0, 1, 0, 0, 1, 2, 0, -1, 2]
const LEANING: Card = [-0.9, -0.9, 0.4, 0.9, -0.9, 0.7, 0.9, 0.9, 1.6, -0.9, 0.9, 1.3]
const CARDS = [ALONG_X, ALONG_Y, LEANING]

/** One complex with a face for each card. No two share a corner. */
const make = (ctx: Context, cards: Card[], opts: MakeComplexOptions) =>
  makeComplex(ctx, {positions: cards.flat(), loops: cards.flatMap((_, i) => [0, 1, 2, 3].map((c) => 4 * i + c)), loopSizes: cards.map(() => 4)}, opts)

const block = (ctx: Context, name: string) => cdcc.get(ctx, `complexes[${JSON.stringify(name)}]`) as Ref
const hash = (ctx: Context, name: string) => cdcc.run(ctx, 'ubertopo.complex.contentHash', {block: block(ctx, name)}).hash
const steps = (ctx: Context) => cdcc.historyState(ctx).undoId
type Pair = {key: string; face: string}
/** What `ubertopo.complex.validate` says about crossings. */
function check(ctx: Context, name: string) {
  const out = cdcc.run(ctx, 'ubertopo.complex.validate', {block: block(ctx, name)}) as Record<string, unknown>
  const pairs = (out.crossings as Pair[]).map(({key, face}) => [key, face].sort().join())
  return {valid: out.valid, marked: Number(out.crossingFaces), pairs: pairs.sort(), issues: out.issues as (Pair & {code: string})[]}
}
/** Moves the first corner of the first card along the card, which keeps it flat and still through the others. */
const nudge = (ctx: Context, name: string, key: string, by = 0.1) => setPositions(ctx, name, [key], [-1 - by, 0, 0])
/** `body` throws, and neither the mesh nor the undo steps change. */
function refused(ctx: Context, name: string, body: () => unknown, message: RegExp) {
  const before = [hash(ctx, name), steps(ctx)]
  assert.throws(body, message)
  assert.deepEqual([hash(ctx, name), steps(ctx)], before)
}

test('makeComplex with crossing makes sheets that may cross, and without it warns, and the next edit there is refused', () => {
  using session = open()
  const {ctx} = session
  const leaves = make(ctx, CARDS, {name: 'Leaves', crossing: true})
  assert.deepEqual(leaves.warnings, [])
  const [x, y, leaning] = leaves.faceKeys()
  const pairs = [[x, y], [x, leaning], [y, leaning]].map((p) => p.sort().join()).sort()
  assert.deepEqual(check(ctx, 'Leaves'), {valid: true, marked: 3, pairs, issues: []})
  const {vertKeys, faceKeys, warnings} = make(ctx, CARDS, {name: 'Plain'})
  assert.equal(warnings.length, 1, warnings.join('\n'))
  assert.match(warnings[0], /^FaceIntersection at faces .*If these sheets are meant to cross, such as leaves or cloth, allow it/s)
  for (const key of faceKeys()) assert.ok(warnings[0].includes(key), key)
  const plain = check(ctx, 'Plain')
  assert.deepEqual([plain.valid, plain.marked, plain.pairs, plain.issues[0].code], [false, 0, [], 'FaceIntersection'])
  refused(ctx, 'Plain', () => nudge(ctx, 'Plain', vertKeys()[0]), /FaceIntersection.*If these sheets are meant to cross, such as leaves or cloth, allow it for both with ubertopo\.complex\.setCrossing/s)
  /* the same edit where it is allowed */
  nudge(ctx, 'Leaves', topologyKey(ctx, 'Leaves', [-1, 0, 0]))
  assert.equal(check(ctx, 'Leaves').valid, true)
  /* passing `crossing: false` behaves like leaving `crossing` out */
  make(ctx, CARDS, {name: 'Off', crossing: false})
  assert.equal(check(ctx, 'Off').marked, 0)
})

/** The key of the vertex at `at`. */
function topologyKey(ctx: Context, name: string, at: number[]): string {
  const found = [...topology(ctx, name).verts()].filter((v) => v.position().every((p, i) => p === at[i]))
  assert.equal(found.length, 1)
  return found[0].key()
}

test('allowCrossing: all sheets, some by keys or ids, one undo step, and a fresh view', () => {
  using session = open()
  const {ctx} = session
  const made = make(ctx, CARDS, {name: 'Leaves'})
  const [keys, corner] = [made.faceKeys(), made.vertKeys()[0]]
  const [before, start] = [hash(ctx, 'Leaves'), steps(ctx)]
  const view = topology(ctx, 'Leaves')

  const all = allowCrossing(ctx, 'Leaves')
  assert.equal(all.changed, 3)
  assert.notEqual(topology(ctx, 'Leaves'), view)
  assert.equal(topology(ctx, 'Leaves').version, all.version)
  const allowed = hash(ctx, 'Leaves')
  nudge(ctx, 'Leaves', corner)
  cdcc.undo(ctx)
  cdcc.undo(ctx)
  assert.deepEqual([hash(ctx, 'Leaves'), steps(ctx)], [before, start], 'one step')
  cdcc.redo(ctx)
  assert.equal(hash(ctx, 'Leaves'), allowed)

  /* again: nothing changes, and the move can still be redone */
  const once = steps(ctx)
  assert.deepEqual(allowCrossing(ctx, 'Leaves'), {version: topology(ctx, 'Leaves').version, changed: 0})
  assert.equal(steps(ctx), once)
  cdcc.redo(ctx)
  cdcc.undo(ctx)
  cdcc.undo(ctx)

  /* allow crossing for only one card: the error message names one of the two other cards */
  assert.equal(allowCrossing(ctx, 'Leaves', [keys[0]]).changed, 1)
  refused(ctx, 'Leaves', () => nudge(ctx, 'Leaves', corner), new RegExp(`allow it for face (${keys[1]}|${keys[2]}) too with ubertopo\\.complex\\.setCrossing`))
  assert.equal(allowCrossing(ctx, 'Leaves', idsOf(keys)).changed, 2)
  assert.deepEqual([check(ctx, 'Leaves').valid, hash(ctx, 'Leaves')], [true, allowed])
})

test('forbidCrossing: refused while sheets cross, and then all or some', () => {
  using session = open()
  const {ctx} = session
  const made = make(ctx, [ALONG_X, ALONG_Y], {name: 'Cloth', crossing: true})
  const [x, y] = made.faceKeys()
  const both = new RegExp(`FaceIntersection\\) at faces (${x} and ${y}|${y} and ${x}).*permission to cross can't be taken away\\. Move them apart first`)
  refused(ctx, 'Cloth', () => forbidCrossing(ctx, 'Cloth'), both)
  refused(ctx, 'Cloth', () => forbidCrossing(ctx, 'Cloth', [y]), both)

  /* the second card to the side of the first */
  setPositions(ctx, 'Cloth', made.vertKeys().slice(4), ALONG_Y.map((p, i) => (i % 3 === 0 ? 3 : p)))
  const apart = hash(ctx, 'Cloth')
  assert.equal(forbidCrossing(ctx, 'Cloth', idsOf([y])).changed, 1)
  assert.equal(check(ctx, 'Cloth').marked, 1)
  assert.equal(forbidCrossing(ctx, 'Cloth').changed, 1)
  assert.equal(check(ctx, 'Cloth').marked, 0)
  const last = steps(ctx)
  assert.equal(forbidCrossing(ctx, 'Cloth').changed, 0)
  assert.equal(steps(ctx), last)
  cdcc.undo(ctx)
  cdcc.undo(ctx)
  assert.equal(hash(ctx, 'Cloth'), apart)
})

test('wrong calls and solids are refused, and say what to do', () => {
  using session = open()
  const {ctx} = session
  const made = make(ctx, CARDS, {name: 'Leaves'})
  for (const [who, call, all] of [['allowCrossing', allowCrossing, 'every face that bounds no solid'], ['forbidCrossing', forbidCrossing, 'every face that has the permission']] as const) {
    refused(ctx, 'Leaves', () => call(ctx, 'Leaves', []), new RegExp(`${who}: the list of faces is empty\\. Leave it out for ${all}`))
    refused(ctx, 'Leaves', () => call(ctx, 'Nobody'), new RegExp(`${who}: there is no complex named "Nobody"`))
    refused(ctx, 'Leaves', () => call(ctx, 'Leaves', ['0'.repeat(32)]), /0{32}/)
    const {version} = topology(ctx, 'Leaves')
    refused(ctx, 'Leaves', () => call(ctx, 'Leaves', made.faceKeys(), {expectVersion: version + 1}), /version/)
  }

  const [bottom, top] = box(ctx, [1, 1, 1], {name: 'Trunk'}).faceKeys()
  const wayOut = "A sheet can cross a solid if it is an object of its own"
  refused(ctx, 'Trunk', () => allowCrossing(ctx, 'Trunk'), new RegExp(`every face bounds a solid, so crossing can't be allowed for any\\. ${wayOut}`))
  refused(ctx, 'Trunk', () => allowCrossing(ctx, 'Trunk', [bottom, top]), new RegExp(`face ${bottom} \\(and 1 more\\) bounds a solid.*${wayOut}`))

  /* a box, and a card through it */
  const mesh = (scale: number) => {
    const corners = Array.from({length: 8}, (_, i) => [i & 1, (i >> 1) & 1, (i >> 2) & 1]).flat()
    const quads = [0, 2, 3, 1, 4, 5, 7, 6, 0, 1, 5, 4, 2, 6, 7, 3, 0, 4, 6, 2, 1, 3, 7, 5, 8, 9, 10, 11]
    return {positions: [...corners, ...[-1, 0, 0.5, 2, 0, 0.5, 2, 1, 0.5, -1, 1, 0.5].map((p, i) => (i % 3 === 1 ? 0.2 + p * 0.5 : p * scale))], loops: quads, loopSizes: Array(7).fill(4)}
  }
  const last = steps(ctx)
  assert.throws(() => makeComplex(ctx, mesh(1), {name: 'Stuck', crossing: true}), new RegExp(`Invalid \\(FaceIntersection\\) at faces . and ., counted from 0.*Crossing can't be allowed for a face that bounds a solid\\. ${wayOut}`))
  const alone = {...mesh(1), loops: mesh(1).loops.slice(0, 24), loopSizes: Array(6).fill(4)}
  assert.throws(() => makeComplex(ctx, alone, {name: 'Solid', crossing: true}), /every face bounds a solid.*crossing/)
  assert.equal(steps(ctx), last, 'nothing was made')
  /* above the box, the card alone gets the permission */
  makeComplex(ctx, mesh(4), {name: 'Over', crossing: true})
  assert.equal(check(ctx, 'Over').marked, 1)
})

test('addFace with crossing puts a face through others', () => {
  using session = open()
  const {ctx} = session
  /* two cards on either side of a third. The new face joins an edge of each and goes through the third. */
  const side = (y: number): Card => [-0.5, y, 0.5, 0.5, y, 0.5, 0.5, y, 1.5, -0.5, y, 1.5]
  const made = make(ctx, [ALONG_X, side(-1), side(1)], {name: 'Fold'})
  const v = made.vertKeys()
  const corners = [v[4], v[5], v[9], v[8]]
  refused(ctx, 'Fold', () => addFace(ctx, 'Fold', corners), /allow it for both with ubertopo\.complex\.setCrossing \(for a new face: the option crossing\)/)
  refused(ctx, 'Fold', () => addFace(ctx, 'Fold', corners, {crossing: true}), new RegExp(`allow it for face ${made.faceKeys()[0]} too`))
  allowCrossing(ctx, 'Fold', [made.faceKeys()[0]])
  refused(ctx, 'Fold', () => addFace(ctx, 'Fold', corners), /allow it for the new face too, with the option crossing of ubertopo\.complex\.addFace/)
  const before = hash(ctx, 'Fold')
  const {faceKey} = addFace(ctx, 'Fold', corners, {crossing: true})
  assert.deepEqual(check(ctx, 'Fold'), {valid: true, marked: 2, pairs: [[made.faceKeys()[0], faceKey].sort().join()], issues: []})
  const after = hash(ctx, 'Fold')
  cdcc.undo(ctx)
  assert.equal(hash(ctx, 'Fold'), before)
  cdcc.redo(ctx)
  assert.equal(hash(ctx, 'Fold'), after)
})

test('the permission goes to pieces and sides, and is saved', () => {
  using session = open()
  const {ctx} = session
  undoGroup(ctx, 'leaves', () => {
    make(ctx, CARDS, {name: 'Leaves'})
    allowCrossing(ctx, 'Leaves')
  })
  cutBands(ctx, 'Leaves', {along: [0, 0, 1], count: 4, from: 0, to: 2})
  assert.equal(check(ctx, 'Leaves').marked, topology(ctx, 'Leaves').count('face'))
  const flap = make(ctx, [ALONG_X, ALONG_Y], {name: 'Flap', crossing: true})
  assert.equal(extrude(ctx, 'Flap', [flap.faceKeys()[0]], [0, 0.5, 0]).sideKeys().length, 4)
  assert.equal(check(ctx, 'Flap').marked, 6)

  const {bytes} = cdcc.saveLibrary(ctx)
  const host = fd.newEmptyDocument() as Host
  using loaded = new Session(host, fd.context(host) as Context)
  cdcc.loadLibrary(loaded.ctx, bytes)
  ok(fd.useFirstScene(host))
  assert.equal(hash(loaded.ctx, 'Leaves'), hash(ctx, 'Leaves'))
  assert.deepEqual(check(loaded.ctx, 'Leaves'), check(ctx, 'Leaves'))
  /* and an edit at the crossing still works */
  nudge(loaded.ctx, 'Leaves', topologyKey(loaded.ctx, 'Leaves', [-1, 0, 0]))
  assert.equal(check(loaded.ctx, 'Leaves').valid, true)

  for (let i = 0; i < 4; i++) cdcc.undo(ctx)
  assert.throws(() => block(ctx, 'Leaves'))
})

/* ---- pictures ---- */

type Change = (s: RenderSettings & {sunIntensity: number}) => void
/** Even light from all around. A sun's shadow map is fitted to each object's box, so its shadows' edges differ a little. */
const sky: Change = (s) => ((s.sunIntensity = 0), (s.environmentIntensity = 1))

function draw(ctx: Context, change: Change, warnings = false): RenderResult {
  using s = settings(160, 160)
  s.normals = s.depth = true
  s.lookFrom(3, -4, 3, 0, 0, 1)
  change(s as Parameters<Change>[0])
  const r = renderer()(hostOf(ctx), s)
  if (!warnings) return rendered(r)
  assert.ok(r.status.ok(), r.status.message())
  return r
}
const warningsOf = (r: RenderResult) => Array.from({length: r.warningCount()}, (_, i) => r.warning(i))
/** The area of each object's cut. */
const areas = (r: RenderResult) => Array.from(r.cutAreas(), (line) => Number(line.split(' ')[0]))

/** Two pictures: pixels with something in them, and those that differ in depth, normal or cut, and by more than `most` in color. */
function compare(a: RenderResult, b: RenderResult, most = 0) {
  const n = {seen: 0, cut: 0, shape: 0, normals: 0, colors: 0}
  for (let y = 0; y < a.height; y++) {
    for (let x = 0; x < a.width; x++) {
      const [p, q] = [a.colorAt(x, y), b.colorAt(x, y)]
      n.colors += +[0, 8, 16].some((s) => Math.abs(((p >>> s) & 255) - ((q >>> s) & 255)) > most)
      n.shape += +(a.depthAt(x, y) !== b.depthAt(x, y) || a.isCut(x, y) !== b.isCut(x, y))
      n.cut += +a.isCut(x, y)
      if (!a.hit(x, y)) continue
      n.seen++
      const [u, v] = [values(a.normalAt(x, y)), values(b.normalAt(x, y))]
      n.normals += +u.some((c, i) => Math.abs(c - v[i]) > 1e-6)
    }
  }
  return n
}

/** Draws the cards in one complex, and then each as an object of its own, both changed by `edit`. */
function bothWays(cards: Card[], change: Change, use: (one: RenderResult, many: RenderResult) => void, edit?: (ctx: Context, name: string) => void) {
  using a = open()
  using b = open()
  make(a.ctx, cards, {name: 'All', crossing: true})
  edit?.(a.ctx, 'All')
  cards.forEach((card, i) => {
    make(b.ctx, [card], {name: `Card ${i}`})
    edit?.(b.ctx, `Card ${i}`)
  })
  using one = draw(a.ctx, change, true)
  using many = draw(b.ctx, change, true)
  use(one, many)
}
const same = {cut: 0, shape: 0, normals: 0, colors: 0}

test('render: crossing cards in one mesh look as separate objects do', {skip: gpu}, () => {
  bothWays(CARDS, sky, (one, many) => {
    assert.deepEqual([warningsOf(one), warningsOf(many)], [[], []])
    const {seen, ...rest} = compare(one, many)
    assert.deepEqual(rest, same)
    assert.ok(seen > 3000, String(seen))
    /* each card is seen on both sides of the others */
    const faces = new Set<string>()
    for (let y = 0; y < one.height; y++) for (let x = 0; x < one.width; x++) if (one.hit(x, y)) faces.add(values(one.normalAt(x, y)).map((c) => c.toFixed(2)).join())
    assert.equal(faces.size, 3)
  })
  /* A sun's shadow map is fitted to each object's box, so the edges of its shadows can differ. */
  bothWays(CARDS, (s) => (s.environmentIntensity = 0.3), (one, many) => {
    const {seen, colors, ...rest} = compare(one, many, 2)
    assert.deepEqual(rest, {cut: 0, shape: 0, normals: 0})
    assert.ok(colors < 60, `${colors} of ${seen}`)
  })
})

test('render: bounced light on crossing cards is that of separate objects', {skip: gpu}, () => {
  const bounced: Change = (s) => (sky(s), (s.bouncedLight.on = true))
  bothWays(CARDS, bounced, (one, many) => {
    assert.ok(one.gatherRays > 0)
    assert.equal(one.gatherRays, many.gatherRays)
    const {seen, ...rest} = compare(one, many, 1)
    assert.deepEqual(rest, same)
    bothWays(CARDS, sky, (without) => assert.ok(compare(one, without, 1).colors > seen / 4, 'the light is in the picture'))
  })
})

/** Cuts a card into bands and bends it. */
const bend = (ctx: Context, name: string) => {
  cutBands(ctx, name, {along: [0, 0, 1], count: 8, from: 0, to: 2})
  const corners = [...topology(ctx, name).verts()]
  const to = corners.flatMap((v) => {
    const [x, y, z] = v.position()
    return [x + 0.3 * Math.sin(1.5 * z), y + 0.2 * Math.cos(1.5 * z), z]
  })
  setPositions(ctx, name, corners.map((v) => v.key()), to, {split: true})
}
const bendSmooth = (ctx: Context, name: string) => (bend(ctx, name), shadeSmooth(ctx, name))

test('render: averaged normals stay within each crossing card', {skip: gpu}, () => {
  const cards = [ALONG_X, ALONG_Y]
  bothWays(cards, sky, (one, many) => {
    const {seen, ...rest} = compare(one, many)
    assert.deepEqual(rest, same)
    bothWays(cards, sky, (flat) => assert.ok(compare(one, flat).normals > seen / 2, 'they are averaged'), bend)
  }, bendSmooth)
})

/** A card from the z axis, 1 long, in the direction `degrees` from the x axis. */
const fromAxis = (degrees: number, gap = 0): Card => {
  const [c, s] = [Math.cos((degrees * Math.PI) / 180), Math.sin((degrees * Math.PI) / 180)]
  return [gap, 0, 0, gap + c, s, 0, gap + c, s, 2, gap, 0, 2]
}
const smooth = (ctx: Context, name: string) => shadeSmooth(ctx, name)

/* A known limit, in the guide: normals are joined where edges lie at the same place, also between cards that share no corner. */
test('render: averaged normals join cards of one mesh whose edges lie at the same place, and a gap keeps them apart', {skip: gpu}, () => {
  const end: Card = [-1, 0, 0, 0, 0, 0, 0, 0, 2, -1, 0, 2]
  bothWays([end, fromAxis(20)], sky, (one, many) => {
    const {seen, shape, normals} = compare(one, many)
    assert.ok(shape === 0 && normals > seen / 2, `${normals} of ${seen}`)
  }, smooth)
  bothWays([end, fromAxis(20, 0.001)], sky, (one, many) => assert.equal(compare(one, many).normals, 0), smooth)
})

test('render: a leaf with a second face turned over is seen from both sides', {skip: gpu}, () => {
  const over: Card = [0, 3, 2, 1].flatMap((i) => ALONG_X.slice(3 * i, 3 * i + 3))
  const behind: Change = (s) => (sky(s), s.lookFrom(0.5, 4, 1.5, 0, 0, 1))
  const seen = (r: RenderResult) => compare(r, r).seen
  using single = open()
  using double = open()
  make(single.ctx, [ALONG_X], {name: 'Leaf'})
  make(double.ctx, [ALONG_X, over], {name: 'Leaf', crossing: true})
  using front = draw(single.ctx, sky)
  using both = draw(double.ctx, sky)
  assert.deepEqual({...compare(front, both), seen: 0}, {...same, seen: 0})
  /* Normals aren't averaged where the edges of both faces' pieces meet, four at each place. A gap between the two helps. */
  const back2 = (gap: number) => over.map((p, i) => (i % 3 === 1 ? p + gap : p))
  for (const [gap, averaged] of [[0, false], [0.001, true]] as const) {
    const cards = [ALONG_X, back2(gap)]
    using flat = open()
    using round = open()
    make(flat.ctx, cards, {name: 'Leaf', crossing: true})
    make(round.ctx, cards, {name: 'Leaf', crossing: true})
    bend(flat.ctx, 'Leaf')
    bendSmooth(round.ctx, 'Leaf')
    using a = draw(flat.ctx, sky)
    using b = draw(round.ctx, sky)
    const {seen, normals} = compare(a, b)
    assert.ok(averaged ? normals > seen / 2 : normals === 0, `gap ${gap}: ${normals} of ${seen}`)
  }
  using back = draw(single.ctx, behind)
  using bothBack = draw(double.ctx, behind)
  assert.equal(seen(back), 0)
  assert.ok(seen(bothBack) > 3000)
})

/** The six sides of a unit cube as cards, turned out, in the order bottom, top, then the walls. */
const CUBE: Card[] = [
  [0, 0, 0, 0, 1, 0, 1, 1, 0, 1, 0, 0],
  [0, 0, 1, 1, 0, 1, 1, 1, 1, 0, 1, 1],
  [0, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1],
  [0, 1, 0, 0, 1, 1, 1, 1, 1, 1, 1, 0],
  [0, 0, 0, 0, 0, 1, 0, 1, 1, 0, 1, 0],
  [1, 0, 0, 1, 1, 0, 1, 1, 1, 1, 0, 1],
]
const cutAt = (side: string, at: number): Change => (s) => (sky(s), ok(s.cutAt(side, at)))

test('render: the cut view through crossing cards fills nothing', {skip: gpu}, () => {
  for (const [side, at] of [['top', 1.1], ['front', -0.3]] as const) {
    bothWays(CARDS, cutAt(side, at), (one, many) => {
      const {seen, ...rest} = compare(one, many)
      assert.deepEqual(rest, same, side)
      assert.ok(seen > 1000, String(seen))
      assert.deepEqual([new Set(areas(one)), new Set(areas(many))], [new Set([0]), new Set([0])])
      assert.match(warningsOf(one).join(), /^'All' isn't a closed solid, so its cut face isn't filled/)
    })
  }
})

/* A known limit, in the guide and in docs/rendering/views.md: the cut view joins edges at the same place. When it no longer
 * fills this box, change the first case and both documents. */
test('render: the cut view fills six cards of one mesh placed as a box, though they enclose nothing', {skip: gpu}, () => {
  const change = cutAt('top', 0.5)
  const card: Card = [-0.5, 0.3, 0.2, 1.5, 0.5, 0.2, 1.5, 0.5, 0.8, -0.5, 0.3, 0.8]
  for (const cards of [CUBE, [...CUBE, card]]) {
    bothWays(cards, change, (one, many) => {
      assert.deepEqual(areas(one), [1])
      assert.deepEqual(warningsOf(one), [], 'nothing says so')
      assert.ok(compare(one, many).cut > 400, String(compare(one, many).cut))
      assert.deepEqual([compare(many, one).cut, new Set(areas(many))], [0, new Set([0])], 'separate objects are not joined')
    })
  }
  /* the cut view does not fill the box if the lid is missing or if there is a gap below the lid */
  const raised = CUBE.map((c, i) => (i === 1 ? c.map((p, j) => (j % 3 === 2 ? p + 0.001 : p)) : c))
  for (const cards of [CUBE.filter((_, i) => i !== 1), raised]) {
    bothWays(cards, change, (one, many) => {
      assert.deepEqual([areas(one), {...compare(one, many), seen: 0}], [[0], {...same, seen: 0}])
      assert.match(warningsOf(one).join(), /^'All' isn't a closed solid/)
    })
  }
})
