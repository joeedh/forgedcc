/** Nodes of procedural graphs from C++ plugins, through the pipes: docs/plans/2026-12-31-plugin-graph-nodes.md, Part 3. */
import assert from 'node:assert/strict'
import {readFileSync, rmSync} from 'node:fs'
import {join} from 'node:path'

import {failsLate, fin, highFin, levels, MAKE_FIN, otherFin} from '../plugins/nodes.ts'
import {pluginTest} from '../plugins/support.ts'
import {DocumentClient, gone, out, type Any} from './client.ts'
import {MAKE_LAMPS} from './lamps.ts'

const FIN = 'proc.plugin.mytools.fin'
const RISE = 'proc.plugin.levels.rise'

async function opened(): Promise<DocumentClient> {
  const c = new DocumentClient()
  await c.open()
  return c
}
/** The size of the object "Fin", or null if nothing is shown. */
async function size(c: DocumentClient): Promise<number[] | null> {
  const {objects} = await c.about('document.summary', {list: 'objects'})
  const {bounds} = objects.items.find((o: Any) => o.name === 'Fin')
  return bounds && [0, 1, 2].map((k) => Number((bounds.max[k] - bounds.min[k]).toFixed(3)))
}
const block = async (c: DocumentClient) => (await c.about('document.summary', {list: 'generated'})).generated.items.find((g: Any) => g.name === 'Fin')
/** Opening a document without `discard` is refused if this one has unsaved changes. */
const nothingUnsaved = (c: DocumentClient, path: string) => c.open('document.open', {path})

pluginTest('the example of plugin_nodes.h: its node is described, and a graph with it shows the shape', async () => {
  const c = await opened()
  const {id, commands, nodes} = await c.call('plugin.load', {code: fin})
  assert.deepEqual([id, commands, nodes.length], ['mytools', [], 1])
  const [node] = nodes
  assert.equal(node.type, FIN)
  assert.deepEqual(node.inputs.map((i: Any) => [i.name, i.type, i.default]), [['span', 'float', 4], ['height', 'float', 2.5], ['width', 'float', 0.3]])
  assert.deepEqual(node.outputs.map((o: Any) => [o.name, o.type]), [['shape', 'proc.shape']])
  assert.deepEqual(node.params.map((p: Any) => [p.name, p.kind, p.default]), [['material', 'String', 'concrete']])

  /* A second plugin with nodes: both reach the same table of the host. */
  const other = (await c.call('plugin.load', {code: levels})).nodes[0]
  assert.deepEqual(
    other.inputs.map((i: Any) => [i.name, i.type, i.default, i.optional]),
    [['x', 'float', 1.25, undefined], ['kind', 'proc.roof_kind', 'hip', undefined], ['outline', 'proc.shape', undefined, true]]
  )
  assert.deepEqual(other.inputs[1].items.map((i: Any) => i.key), ['gable', 'hip', 'shed'])
  assert.deepEqual(other.params.map((p: Any) => [p.name, p.kind, p.default]), [['rows', 'List', []], ['name', 'String', 'level']])
  assert.deepEqual(other.params[0].item.fields.map((f: Any) => f.name), ['text', 'number'])
  assert.deepEqual((await c.call('plugin.list')).map((p: Any) => [p.id, p.commands, p.nodes]), [['mytools', [], [FIN]], ['levels', [], [RISE]]])

  const node1: string = await c.script(MAKE_FIN)
  assert.deepEqual(await size(c), [4, 0.3, 2.5])
  const shown = await block(c)
  assert.deepEqual([shown.state, shown.error, 'warnings' in shown, shown.materials], ['Ready', '', false, ['concrete']])
  assert.equal(await c.get('generated["Fin"].faces.length'), 5)
  /* One plugin's node feeds the other's. */
  await c.script(`const rise = cdcc.addGraphNode(ctx, 'graphs["Fin"]', '${RISE}')
    cdcc.set(ctx, 'graphs["Fin"].nodes[#' + rise + '].inputs.x', 3)
    cdcc.addGraphLink(ctx, 'graphs["Fin"]', rise, 'value', Number(/#(\\d+)/.exec(${JSON.stringify(node1)})[1]), 'height')`)
  assert.deepEqual(await size(c), [4, 0.3, 6])
  await c.set(`${node1}.inputs.span`, 0)
  assert.match((await block(c)).error, /the sizes of a fin have to be from 0\.01 to 1000 m/)
  await c.close()
})

pluginTest("the guide's plugins compile without a warning, and its script shows the fin", async () => {
  const guide = readFileSync(join(process.env.FORGEDCC_ROOT as string, 'docs/plugins/graph-nodes.md'), 'utf8').replaceAll('\r', '')
  const blocks = (language: string) => [...guide.matchAll(new RegExp(`^\`\`\`${language}\\n(.*?)^\`\`\`$`, 'gms'))].map(([, text]) => text)
  const [[example, yard, ...others], [script, ...otherScripts]] = [blocks('cpp'), blocks('ts')]
  assert.deepEqual([others, otherScripts], [[], []], 'this test knows every example')
  assert.equal(example, fin, "the guide has the plugin of plugin_nodes.h's first comment, word for word")

  const c = await opened()
  for (const code of [example, yard]) assert.equal((await c.call('plugin.load', {code})).warnings, undefined)
  const {node, state, error} = await c.script(script)
  assert.deepEqual([state, error, await size(c), (await block(c)).materials], ['Ready', '', [5, 0.3, 2.5], ['brick']])
  /* The script says that the fin is solid. The triangle is 5 by 2.5 m. */
  const {cutAreas} = await c.about('render', {views: ['front'], size: 64, cut: {side: 'front', at: 0.15}})
  assert.deepEqual(cutAreas.map((a: Any) => [a.name, a.filled, Number(a.area.toFixed(2))]), [['Fin', true, 6.25]])
  const finish = await c.script(`return forgedcc.nodeTypeInfo(ctx, 'proc.body.finish')`)
  const inside = finish.inputs.find((i: Any) => i.name === 'inside')
  assert.deepEqual([inside.type, inside.default, inside.items.map((i: Any) => i.key)], ['proc.occupancy', 'empty', ['empty', 'solid', 'unknown']])

  /* The fence round a square whose corners are 1 m from its middle is as long as the fin is wide. */
  const {polygon, fence}: Any = await c.script(`const graph = 'graphs["Fin"]'
    const [polygon, fence] = ['polygon', 'fence'].map((name) => cdcc.addGraphNode(ctx, graph, 'proc.plugin.yard.' + name))
    cdcc.set(ctx, graph + '.nodes[#' + polygon + '].inputs.count', 4)
    cdcc.set(ctx, graph + '.nodes[#' + polygon + '].inputs.radius', 1)
    cdcc.addGraphLink(ctx, graph, polygon, 'outline', fence, 'outline')
    cdcc.addGraphLink(ctx, graph, fence, 'metres', Number(/#(\\d+)/.exec(${JSON.stringify(node)})[1]), 'span')
    return {polygon, fence}`)
  assert.equal((await size(c))![0], 5.657)
  /* With the posts as gates: they have no column "width", and the values of x add up to 0. */
  await c.script(`cdcc.addGraphLink(ctx, 'graphs["Fin"]', ${polygon}, 'posts', ${fence}, 'gates')`)
  assert.match((await block(c)).error, /width/)
  await c.set(`graphs["Fin"].nodes[#${fence}].params.column`, 'x')
  assert.equal((await size(c))![0], 5.657)
  await c.close()
})

pluginTest('other versions of a node: a graph shows the new one, values that fit stay, and undo works across them', async () => {
  const c = await opened()
  const path = join(out, 'fin.forge')
  await c.call('plugin.load', {code: fin})
  const node: string = await c.script(MAKE_FIN)
  assert.deepEqual(await size(c), [4, 0.3, 2.5])
  await c.set(`${node}.inputs.span`, 5)
  await c.set(`${node}.inputs.height`, 3)
  await c.set(`${node}.inputs.width`, 0.4)
  await c.about('document.save', {path})

  /* The same sockets: only the function is another one. */
  assert.deepEqual([(await c.call('plugin.load', {code: highFin})).loads, await size(c)], [2, [5, 0.4, 6]])
  await nothingUnsaved(c, path)
  assert.deepEqual(await size(c), [5, 0.4, 6])
  /* Loading a plugin with different sockets changes the document's bytes, although nobody edited the document. */
  await c.call('plugin.load', {code: otherFin})
  await nothingUnsaved(c, path)
  await c.call('plugin.load', {code: highFin})
  await c.set(`${node}.inputs.height`, 2)

  /* Other sockets: `width` is a parameter now, and `height` is gone. */
  const third = await c.call('plugin.load', {code: otherFin})
  assert.deepEqual([third.nodes[0].inputs, third.nodes[0].params].map((list) => list.map((x: Any) => x.name)), [['span', 'rise'], ['material', 'width']])
  /* A script that fails right after it leaves the document and its undo history as they were. */
  const {data} = await c.scriptFails(`cdcc.set(ctx, ${JSON.stringify(`${node}.inputs.span`)}, 7); throw new Error('no')`, /no/)
  assert.ok(!data?.undoHistoryLost, JSON.stringify(data))
  assert.deepEqual(await size(c), [5, 0.5, 1])
  const {state, warnings} = await block(c)
  assert.equal(state, 'Ready')
  assert.ok(warnings.some((w: string) => /height/.test(w)) && warnings.some((w: string) => /width/.test(w)), JSON.stringify(warnings))
  assert.deepEqual(await c.get('generated["Fin"].warnings'), warnings)

  /* The undone value waits in the node, and is there again with the version that has a place for it. */
  await c.about('undo')
  await c.call('plugin.load', {code: fin})
  assert.deepEqual([await size(c), 'warnings' in (await block(c))], [[5, 0.4, 3], false])
  await c.about('redo')
  assert.deepEqual(await size(c), [5, 0.4, 2])
  await c.close()
  rmSync(path)
})

pluginTest('without the plugin a graph has an error and keeps everything, also in a file', async () => {
  const c = await opened()
  const path = join(out, 'fin-alone.forge')
  await c.call('plugin.load', {code: fin})
  const node: string = await c.script(MAKE_FIN)
  await c.set(`${node}.inputs.span`, 6)
  await c.about('document.save', {path})
  assert.deepEqual(await c.call('plugin.remove', {id: 'mytools'}), {id: 'mytools', commands: [], nodes: [FIN]})
  const failed = await block(c)
  assert.equal(failed.state, 'Failed')
  assert.match(failed.error, /the node type proc\.plugin\.mytools\.fin isn't registered.*load the plugin/)
  assert.equal(await size(c), null)
  await c.about('document.save')
  await c.close()

  const d = new DocumentClient()
  const {missingNodeTypes, missingTypes} = await d.open('document.open', {path})
  assert.deepEqual([missingNodeTypes, missingTypes], [[{type: FIN, nodes: 1, graphs: ['Fin']}], []])
  await d.call('plugin.load', {code: fin})
  assert.deepEqual(await size(d), [6, 0.3, 2.5])
  assert.deepEqual((await nothingUnsaved(d, path)).missingNodeTypes, [])
  assert.deepEqual(await size(d), [6, 0.3, 2.5])
  await d.close()
  rmSync(path)
})

pluginTest('a node that crashes: the answer says what to do, and a corrected plugin ends it without another crash', async () => {
  const c = await opened()
  await c.call('plugin.load', {code: highFin})
  const node: string = await c.script(MAKE_FIN)
  await c.set(`${node}.inputs.span`, 950)
  const crash = async () => {
    const {error} = await c.request('document.summary', {document: c.document})
    assert.deepEqual([error?.code, error?.data?.status], [-32002, 'Ended'], JSON.stringify(error))
    assert.match(error!.message, /the plugin mytools\. A node for graphs is from a plugin: proc\.plugin\.mytools\.fin\. If it ended the process, .*load a corrected plugin with plugin\.load, or remove it with plugin\.remove/)
  }
  await crash()
  assert.equal(await c.get(`${node}.inputs.span`), 950)
  await c.call('plugin.load', {code: fin})
  assert.deepEqual(await size(c), [950, 0.3, 2.5])
  assert.equal(c.workerPids().length, 2)

  await c.call('plugin.load', {code: highFin})
  await crash()
  await c.call('plugin.remove', {id: 'mytools'})
  assert.equal(await size(c), null)
  assert.equal(c.workerPids().length, 3)
  await c.close()
})

pluginTest('a new version that fails after its checks takes the loaded one with it, and the answer says so', async () => {
  const c = await opened()
  await c.call('plugin.load', {code: fin})
  await c.script(MAKE_FIN)
  const {message} = await c.refused('plugin.load', {code: failsLate('mytools')}, /this part never works/)
  assert.match(message, /no plugin mytools is loaded now\. It had a node for graphs: proc\.plugin\.mytools\.fin\./)
  assert.deepEqual(await c.call('plugin.list'), [])
  assert.match((await block(c)).error, /load the plugin/)
  /* The front process doesn't list it either: it isn't loaded again after a restart. */
  await c.get('scene.name')
  const pid = c.workerPid()
  process.kill(pid)
  await gone(pid)
  await c.refuses('path.get', {path: 'scene.name'}, /ended after an earlier answer/)
  assert.deepEqual([await c.call('plugin.list'), c.workerPids().length], [[], 2])
  await c.call('plugin.load', {code: fin})
  assert.deepEqual(await size(c), [4, 0.3, 2.5])
  await c.close()
})

pluginTest('rowsOf finds rows in the lists of a node that came after it was first called', async () => {
  const c = await opened()
  const {turns} = await c.script(MAKE_LAMPS)
  /* The lists of the graph that have the key of the lamp in the west. */
  const types = () =>
    c.script(`forgedcc.updateGenerated(ctx)
      const count = Number(cdcc.get(ctx, 'generated["Lamps"].faces.length'))
      for (let i = 0; i < count; i++) {
        const path = 'generated["Lamps"].faces[' + i + ']'
        if (cdcc.get(ctx, path + '.copyRowKey') === 'west') return forgedcc.rowsOf(ctx, path).map((row) => row.type)
      }
      throw new Error('no face of the lamp in the west')`)
  const before: string[] = await types()
  assert.ok(before.includes('proc.column.by_text') && !before.includes(RISE), JSON.stringify([turns, before]))
  await c.call('plugin.load', {code: levels})
  await c.script(`const rise = cdcc.addGraphNode(ctx, 'graphs["Lamps"]', '${RISE}')
    cdcc.set(ctx, 'graphs["Lamps"].nodes[#' + rise + '].params.rows', [{text: 'west', number: 1}])`)
  assert.deepEqual((await types()).sort(), [...before, RISE].sort())
  await c.close()
})
