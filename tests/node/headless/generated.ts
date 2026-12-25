/**
 * Generated buildings in the headless mode: the summary, pictures and lists of objects of a document that UberTopo
 * keeps, also when the graph of one of them fails (docs/plans/2026-12-25-generated-output.md).
 */
import assert from 'node:assert/strict'
import {join} from 'node:path'
import {after, before, describe, test} from 'node:test'

import {DocumentClient, type Any} from './client.ts'

/** The blocks House, with 3 storeys, and Tower. Both of its objects are called House. */
const kept = join(process.env.FORGEDCC_ROOT as string, 'extern/UberTopo/source/ubertopo/tests/data/proc/kept/documents/building-1.document')

describe('generated objects', () => {
  let c: DocumentClient
  before(() => {
    c = new DocumentClient()
  })
  after(() => c.close())
  const summary = (params: Any = {}) => c.about('document.summary', params)
  const block = async (name: string) => (await summary({list: 'generated'})).generated.items.find((g: Any) => g.name === name)
  /** Sets how many storeys the building House has: the input 2 of its graph's group node. */
  const setStoreys = async (storeys: number) => {
    const graph = await c.script("return cdcc.get(ctx, 'generated[\"House\"].graph.name')")
    await c.set(`graphs["${graph}"].nodes[#101].sockets[#2].value`, storeys)
  }

  test('the summary runs the graphs, and says what they made', async () => {
    await c.open('document.open', {path: kept})
    /* A render warns of each name without a material. */
    await c.script("for (const name of ['bitumen', 'brick', 'concrete', 'glass', 'stone', 'wood']) cdcc.run(ctx, 'render.material.new', {name})")
    const s = await summary()
    const parts = s.objects.items.filter((o: Any) => o.type === 'ubertopo.Generated').flatMap((o: Any) => o.materials)
    assert.ok(parts.length >= 10 && parts.every((p: Any) => p.from === 'name'), JSON.stringify(parts))
    assert.ok(!('warnings' in s))
    assert.deepEqual(s.generated.items.map((g: Any) => [g.name, g.state, g.error, g.wires]).sort(), [
      ['House', 'Ready', '', 0],
      ['Tower', 'Ready', '', 0],
    ])
    const house = s.generated.items.find((g: Any) => g.name === 'House')
    assert.deepEqual(house.materials, ['bitumen', 'brick', 'concrete', 'glass', 'wood'])
    assert.ok(s.graphs.count >= 2 && s.graphs.items.every((g: Any) => g.nodes > 0))
    assert.ok(s.graphs.items.some((g: Any) => g.ref === house.graph.ref))
    const shown = s.objects.items.filter((o: Any) => o.type === 'ubertopo.Generated')
    assert.equal(shown.length, 2)
    for (const o of shown) assert.ok(o.bounds.max[2] - o.bounds.min[2] > 9, 'it is as high as 3 storeys or more')
  })

  test('a render draws them, and more storeys at once', async () => {
    const three = await c.about('render', {views: ['front'], size: 200})
    assert.deepEqual(three.warnings, [])
    await setStoreys(6)
    const six = await c.about('render', {compareWith: three.id})
    assert.ok(six.changes.changedPixels > 1000, `the comparison sees the new storeys: ${JSON.stringify(six.changes).slice(0, 300)}`)
    assert.equal((await block('House')).state, 'Ready')
    await c.about('undo')
  })

  test('one with an error is not drawn, and every answer says why', async () => {
    await setStoreys(-2)
    const why = /^Object 'House' isn't drawn: graph building\/\d+: /
    for (let i = 0; i < 2; i++) {
      const {warnings} = await c.about('render', {views: ['iso'], size: 64})
      assert.equal(warnings.length, 1)
      assert.match(warnings[0], why)
    }
    const s = await summary()
    assert.equal(s.warnings.length, 1)
    assert.match(s.warnings[0], why)
    const failed = await block('House')
    assert.equal(failed.state, 'Failed')
    assert.match(failed.error, /^building\/\d+: /)
    assert.ok(!('warnings' in (await summary({list: 'materials'}))), 'a list that has nothing to do with it')

    await c.about('undo')
    assert.deepEqual((await c.about('render', {views: ['iso'], size: 64})).warnings, [])
    assert.ok(!('warnings' in (await summary())))
  })
})
