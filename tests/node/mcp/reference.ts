/** The tools that explain forgedcc: the guide's topics, whose scripts are run here, and the search for functions. */
import assert from 'node:assert/strict'
import {readdirSync, readFileSync} from 'node:fs'
import {join} from 'node:path'
import {after, before, describe, test} from 'node:test'

import {guide, topicNames, topicText} from '../../../source/forgedcc/ts/headless/mcp/guide.ts'
import {ScriptApiSearch, type ScriptApi} from '../../../source/forgedcc/ts/headless/mcp/script_api.ts'
import {out, type Any} from '../headless/client.ts'
import {dottedNames, textOf, Tools} from './client.ts'

/** The index, which the launcher made with the bundle in the first test of protocol.ts. */
function indexFile(): string {
  const folder = join(out, 'bundles')
  return join(folder, readdirSync(folder)[0], 'script-api.json')
}
const readIndex = () => JSON.parse(readFileSync(indexFile(), 'utf8')) as ScriptApi
const scriptsOf = (text: string) => [...text.matchAll(/^```ts\n(.*?)^```$/gms)].map((m) => m[1])

test('each topic is short, and has no link, no name of the headless mode and nothing left of the marks', () => {
  assert.deepEqual(topicNames, [
    'scripts', 'geometry', 'bending', 'crossing', 'procedural', 'graph_bending', 'graph_barriers', 'graph_houses', 'graph_water', 'graph_bridges', 'values', 'documents', 'pictures',
    'light', 'errors', 'plugins', 'cpp_errors', 'operators', 'cpp_nodes', 'cpp_node_values', 'cpp_node_changes', 'limits',
  ])
  for (const topic of topicNames) {
    const text = topicText(topic)
    assert.ok(text.length > 1000 && text.length < 10_000, `${topic}: ${text.length} characters`)
    assert.deepEqual(dottedNames(text), [], topic)
    /* In code, `](` can be a lambda of C++. */
    assert.doesNotMatch(text.replace(/^```.*?^```$/gms, ''), /\]\(|\.md\b|<!--|JSON-RPC|shutdown/, topic)
    assert.ok(guide().includes(`\n- ${topic}: `))
  }
  /* What is code, and only looks like a method, stays. */
  assert.match(topicText('scripts'), /`cdcc\.run`.*`script_api`|`script_api`.*`cdcc\.run`/s)
  assert.match(topicText('documents'), /`document_summary`/)
  assert.match(topicText('graph_bending'), /`proc\.shape\.twist`.*`proc\.shape\.bend`/s)
  assert.match(topicText('bending'), /`shadeSmooth\(ctx, object, degrees\)`/)
})

describe('script_api', () => {
  let api: ScriptApiSearch
  let index: ScriptApi
  before(() => {
    index = readIndex()
    api = new ScriptApiSearch(index)
  })
  const first = (match: string) => api.answer(match).split('\n')[2]

  test('a function is found by its name, with what its parameters are', () => {
    const box = api.answer('box')
    assert.equal(first('box'), 'forgedcc.box(ctx: Context, size: Vec3, opts?: MakeOptions): MadeComplex')
    assert.match(box, /lengths along\s+x, y and z, not two corners/)
    assert.match(box, /type Vec3 = \[number, number, number\]/)
    assert.match(box, /interface MakeOptions \{.*location\?: Vec3/s)
    for (const name of ['forgedcc.extrude', 'extrude', 'Extrude']) assert.match(first(name), /^forgedcc\.extrude\(ctx: Context/)
    assert.match(first('cdcc.run'), /^cdcc\.run/)
    assert.match(api.answer('MakeOptions'), /interface MakeOptions/)
    const two = api.answer('box extrude')
    assert.ok(two.includes('\nforgedcc.box(') && two.includes('\nforgedcc.extrude('))
  })

  test('words find functions by their names and comments, and all of them must fit', () => {
    assert.match(first('cut hole'), /^forgedcc\.cutHole/)
    assert.match(first('close hole'), /^forgedcc\.addFace/)
    assert.match(first('move vertices'), /^forgedcc\.setPositions/)
    assert.match(first('cylinder'), /^forgedcc\.prism/)
    for (const words of ['bands', 'cut bands', 'bend', 'twist', 'bend plate', 'twist box']) {
      assert.match(first(words), /^forgedcc\.(cutBands|setPositions)\(/, words)
      assert.match(api.answer(words), /^forgedcc\.cutBands\(/m, words)
    }
    for (const words of ['smooth', 'averaged normals']) assert.match(first(words), /^forgedcc\.shadeSmooth\(/, words)
    assert.match(api.answer('smooth'), /^forgedcc\.cutBands\(/m)
    for (const words of ['crossing', 'leaves', 'allow sheets cross']) assert.match(first(words), /^forgedcc\.allowCrossing\(/, words)
    assert.match(first('triangulate'), /^forgedcc\.triangulate/)
    assert.match(api.answer('cutBands'), /interface BandOptions \{.*from\?: Place.*type Place = number \| Vec3/s)
  })

  test('many matches are counted, and the answer stays short', () => {
    const many = api.answer('name')
    const [, found] = /^(\d+) entries match/.exec(many)!
    const [, hidden] = /^(\d+) more are not shown/m.exec(many)!
    assert.equal(Number(found), 3 + 15 + Number(hidden))
    for (const {name} of index.values) assert.ok(api.answer(name).length < 20_000, name)
  })

  test('nothing found is an answer with a suggestion, and no words give every name', () => {
    assert.match(api.answer('zzz'), /^Nothing matches "zzz"\. Try another word.*catalog/s)
    assert.match(api.answer('extrude zzz'), /^Nothing matches.*some of the words:\n- forgedcc\.extrude/s)
    const all = api.answer()
    for (const {name} of index.values) assert.match(all, new RegExp(`\\b${name.split('.')[1]}\\b`))
  })

  test("each of forgedcc's own functions has a comment", () => {
    const own = index.values.filter(({name, kind}) => name.startsWith('forgedcc.') && kind === 'function')
    assert.deepEqual(own.filter(({comment}) => !comment).map(({name}) => name), [])
    // TypeScript ends a comment's text at a tag such as @p, which cuts it in the middle of a sentence
    assert.deepEqual(own.filter(({comment}) => !/[.!?:)`]$/.test(comment.trim())).map(({name}) => name), [])
    const materials = own.find(({name}) => name === 'forgedcc.objectMaterials')!
    assert.match(materials.comment, /^The materials of each of `objects`, in their order/)
  })
})

describe('guide and script_api from the server', () => {
  let t: Tools
  before(async () => {
    t = await Tools.start()
  })
  after(() => t.close())
  const ask = async (name: string, args: Any = {}) => {
    const r = await t.raw(name, args)
    assert.ok(!r.isError, textOf(r))
    return textOf(r)
  }

  test("they answer without a document and start no process of forgedcc", async () => {
    assert.equal(await ask('guide'), guide())
    for (const topic of topicNames) assert.equal(await ask('guide', {topic}), topicText(topic))
    assert.match(await ask('script_api', {match: 'box'}), /forgedcc\.box\(/)
    assert.match(await ask('script_api', {match: 'zzz'}), /^Nothing matches/)
    for (const [name, args, message] of [
      ['guide', {topic: 'none'}, /^guide: 'topic' must be one of scripts, geometry/],
      ['script_api', {word: 'box'}, /^script_api.*'word'/],
    ] as const) {
      const r = await t.raw(name, args)
      assert.equal(r.isError, true)
      assert.match(textOf(r), message)
    }
    assert.deepEqual(t.workerPids(), [])
  })

  test('they answer while a script runs', async () => {
    await t.open()
    let ran = false
    const script = t.script('const until = performance.now() + 1500; while (performance.now() < until);').then(() => (ran = true))
    await new Promise((done) => setTimeout(done, 100))
    await ask('guide', {topic: 'scripts'})
    await ask('script_api', {match: 'extrude'})
    assert.equal(ran, false)
    await script
  })

  test('the index has what a script is given, and nothing else', async () => {
    const given: string[] = await t.script(
      'return [...Object.keys(cdcc).map((n) => "cdcc." + n), ...Object.keys(forgedcc).map((n) => "forgedcc." + n)]'
    )
    const {values} = readIndex()
    assert.deepEqual(values.flatMap(({name, also}) => [name, ...(also ? [also] : [])]).sort(), given.sort())
  })

  test("the scripts in the guide's topics run, and give what the text says", async () => {
    await t.open({discard: true})
    const results: Any[] = []
    /* That of cpp_nodes needs a plugin: headless/plugin_nodes.ts compiles it and runs the script. */
    for (const topic of topicNames.filter((name) => name !== 'cpp_nodes')) for (const script of scriptsOf(topicText(topic))) results.push(await t.script(script))
    assert.equal(results.length, 13)
    const [house, open, top, twisted, bent, volume, grass, tower, barrier, outlined, water, bridges] = results
    assert.deepEqual([twisted.valid, bent.valid], [true, true])
    /* the topic's own script measures the post, and so the plate too */
    const measure = scriptsOf(topicText('bending')).at(-1)!
    const plate = await t.script(measure.replace("'Post'", "'Plate'"))
    assert.ok(Math.abs(volume - 4) < 0.004 && Math.abs(plate - 6) < 0.006, `${volume} ${plate}`)
    /* 60 blades with two sides of two faces each */
    assert.deepEqual([grass.valid, grass.crossingFaces], [true, 240])
    assert.deepEqual([tower.state, tower.error], ['Ready', ''])
    assert.deepEqual([barrier.state, barrier.error], ['Ready', ''])
    assert.deepEqual([outlined.state, outlined.error], ['Ready', ''])
    assert.deepEqual(water.states.sort(), [['Ground', 'Ready', ''], ['Water', 'Ready', '']])
    assert.deepEqual([bridges.state, bridges.error], ['Ready', ''])
    assert.equal(await t.script(`return cdcc.get(ctx, ${JSON.stringify(bridges.brook)} + '[0].x')`), 45)
    assert.equal(await t.script(`return cdcc.get(ctx, ${JSON.stringify(water.level)})`), 18)
    assert.equal(await t.script(`return cdcc.get(ctx, ${JSON.stringify(outlined.setback)})`), 1)
    assert.equal(await t.script(`return cdcc.get(ctx, ${JSON.stringify(barrier.radius)})`), 40)
    assert.equal(await t.script(`return cdcc.get(ctx, ${JSON.stringify(tower.angle)})`), 60)
    assert.deepEqual(Object.keys(house), ['walls', 'roof'])
    assert.deepEqual(Object.keys(open), ['Walls'])
    assert.deepEqual(open.Walls.map((loop: string[]) => loop.length), [4])
    const close = "forgedcc.addFace(ctx, 'Walls', open.Walls[0])"
    assert.ok(topicText('scripts').includes(close))
    assert.match((await t.script(`const open = ${JSON.stringify(open)}; return ${close}`)).faceKey, /^[0-9a-f]{32}$/)
    assert.deepEqual([top.sides, top.faces], [4, 10])
    assert.ok(Math.abs(top.height - 0.15) < 1e-6, String(top.height))
    /* The camera of 'light' is at a height of 3 m, and the ground of the last two examples at 20 m. */
    const [lakeParts, crossings] = [['Ground', 'Water'], ['Crossings']].map((names) => names.map((name) => ({path: `scene.objects["${name}"]`})))
    const picture = JSON.parse(textOf(await t.about('render', {views: ['camera'], preset: 'studio', samples: 4, size: 64, hide: [...lakeParts, ...crossings]})))
    assert.match(picture.id, /^render-/)
    assert.deepEqual(picture.warnings, [])
    /* Each of the two by itself: its materials are there. */
    for (const isolate of [lakeParts, crossings]) {
      const alone = JSON.parse(textOf(await t.about('render', {views: ['iso'], size: 64, isolate})))
      assert.deepEqual(alone.warnings, [])
    }
  })
})
