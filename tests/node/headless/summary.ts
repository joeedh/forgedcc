/** `document.summary`: what is in a document, and in lists that are too long to give at once. */
import assert from 'node:assert/strict'
import {after, before, describe, test} from 'node:test'

import {DocumentClient, type Any} from './client.ts'

describe('document.summary', () => {
  let c: DocumentClient
  before(() => {
    c = new DocumentClient()
  })
  after(() => c.close())
  const summary = (params: Any = {}) => c.about('document.summary', params)

  test('a new document has one scene, and nothing else', async () => {
    await c.open()
    const {scenes, ...others} = await summary()
    assert.deepEqual(scenes, {count: 1, from: 0, items: [{path: 'scenes[0]', ref: (await c.get('scene')).ref, name: 'Scene', active: true}]})
    const empty = {count: 0, from: 0, items: []}
    assert.deepEqual(others, {objects: empty, complexes: empty, graphs: empty, generated: empty, materials: empty, lights: empty, cameras: empty})
  })

  test('objects with their places in the world, and what the document holds', async () => {
    const {object: group} = await c.run('core.object.new', {name: 'Group', location: [10, 0, 0]})
    const {object: box} = await c.run('ubertopo.complex.box', {name: 'Box', size: [1, 2, 3], location: [1, 0, 0]})
    await c.run('core.object.setParent', {parent: group, objects: [box], keepWorld: false})
    await c.run('render.light.newObject', {name: 'Sun', kind: 'sun'})
    await c.run('render.camera.newObject', {name: 'Cam'})
    await c.run('render.material.new', {name: 'Red', baseColor: [1, 0, 0]})
    await c.set('scene.objects["Cam"].flags', ['HIDDEN'])
    const s = await summary()

    const byName = Object.fromEntries(s.objects.items.map((o: Any) => [o.name, o]))
    assert.equal(s.objects.count, 4)
    const b = byName.Box
    assert.deepEqual(
      [b.ref, b.type, b.parent.ref.split(' : ')[0], b.position, b.hidden],
      [box.ref, 'ubertopo.Complex', group.ref.split(' : ')[0], [11, 0, 0], false]
    )
    for (const [i, x] of [11, 0, 0].entries()) assert.ok(Math.abs(b.bounds.min[i] - x) < 1e-6)
    for (const [i, x] of [12, 2, 3].entries()) assert.ok(Math.abs(b.bounds.max[i] - x) < 1e-6)
    assert.deepEqual([byName.Group.type, byName.Group.data, byName.Group.bounds, byName.Group.parent], [null, null, null, null])
    assert.deepEqual([byName.Sun.type, byName.Cam.type, byName.Cam.hidden], ['render.Light', 'render.Camera', true])
    /* The path reads the same object. */
    for (const o of s.objects.items) assert.equal((await c.get(o.path)).ref, o.ref)

    const complex = s.complexes.items[0]
    assert.deepEqual({...complex, ref: b.data.ref}, {
      path: 'complexes[0]', ref: complex.ref, name: 'Box', verts: 8, edges: 12, faces: 6, bounds: {min: [0, 0, 0], max: [1, 2, 3]},
    })
    const {ref: material, ...red} = s.materials.items[0]
    assert.match(material, / : render\.Material$/)
    assert.deepEqual(red, {path: 'materials[0]', name: 'Red', baseColor: [1, 0, 0], metallic: 0, roughness: 0.5, network: null})
    assert.deepEqual([s.lights.items[0].name, s.lights.items[0].kind], ['Sun', 'sun'])
    assert.deepEqual([s.cameras.items[0].name, s.cameras.items[0].projection], ['Cam', 'perspective'])
  })

  test('the materials that the names of an object mean, and why there are none', async () => {
    await c.open('document.new', {discard: true})
    await c.script(`
      const names = [['walls', 'roof', 'trim'], ['p'], []]
      names[1] = () => { throw new Error('no names today') }
      cdcc.defineKit(ctx, {id: 'named'}, () => cdcc.defineObjectType(ctx, {
        id: 'named.shape',
        transformType: 'core.transform.trs',
        read: () => [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1],
        writeChannels: () => {},
        renderGeometry: {
          version: () => 1,
          materialNames: (key) => typeof names[key] === 'function' ? names[key]() : names[key],
          fill: () => { throw new Error('the summary reads no triangles') },
        },
      }))
      for (const [key, name] of ['House', 'Broken', 'Plain'].entries()) {
        cdcc.invoke(ctx, 'core.scene.link(object="' + cdcc.newForeignObject(ctx, 'named.shape', key, name).text + '")')
      }`)
    const {material: walls} = await c.run('render.material.new', {name: 'walls'})
    const {material: red} = await c.run('render.material.new', {name: 'Red'})
    for (let i = 0; i < 2; i++) await c.run('render.material.new', {name: 'trim'})
    await c.run('render.material.assign', {target: {path: 'scene.objects["House"]'}, material: red, name: 'roof'})
    const {items} = (await summary({list: 'objects'})).objects
    const [house, broken, plain] = items
    const block = ({ref}: Any) => ref.split(' : ')[0]
    assert.deepEqual(
      house.materials.map((m: Any) => ({...m, material: m.material && block(m.material)})),
      [
        {name: 'walls', material: block(walls), from: 'name'},
        {name: 'roof', material: block(red), from: 'objectPair'},
        {name: 'trim', material: null, from: 'none', several: true},
      ]
    )
    assert.match(broken.materialsError, /no names today/)
    assert.ok(!('materials' in broken) && !('materials' in plain) && !('materialsError' in plain) && !('materialsError' in house))
  })

  test('the bounds of a complex leave out vertices that are gone', async () => {
    await c.open('document.new', {discard: true})
    const top = await c.script("return forgedcc.box(ctx, [1, 1, 1], {name: 'Box'}).faceKeys()[1]")
    await c.script(`forgedcc.extrude(ctx, 'Box', ['${top}'], [0, 0, 2])`)
    const before = (await summary({list: 'complexes'})).complexes.items[0]
    assert.deepEqual(before.bounds, {min: [0, 0, 0], max: [1, 1, 3]})
    await c.about('undo')
    assert.deepEqual((await summary({list: 'complexes'})).complexes.items[0].bounds, {min: [0, 0, 0], max: [1, 1, 1]})
  })

  test('every scene is listed, with odd names too, and which one is active', async () => {
    await c.open('document.new', {discard: true})
    const names = ['Zweite "Ünï"', '', '場面', ...Array.from({length: 120}, (_, i) => `Scene like the others ${i}`)]
    const refs = await c.script(`return ${JSON.stringify(names)}.map((name) => cdcc.newScene(ctx, name))`)
    await c.script(`cdcc.setScene(ctx, new cdcc.Ref(${JSON.stringify(refs[2].ref)}))`)
    const {scenes} = await summary({list: 'scenes'})
    assert.equal(scenes.count, names.length + 1)
    const block = (ref: string) => ref.split(' : ')[0]
    const named = new Map(scenes.items.map((s: Any) => [block(s.ref), s.name]))
    for (const [i, {ref}] of refs.entries()) assert.equal(named.get(block(ref)), names[i])
    for (const s of [scenes.items[0], scenes.items[3], scenes.items.at(-1)]) assert.equal((await c.get(s.path)).ref, s.ref)
    assert.deepEqual(scenes.items.filter((s: Any) => s.active).map((s: Any) => s.name), ['場面'])

    /* One that is deleted is gone from the list, and undo brings it back. */
    await c.run('core.block.delete', {block: refs[3]})
    const fewer = (await summary({list: 'scenes'})).scenes
    assert.deepEqual([fewer.count, fewer.items.some((s: Any) => s.name === names[3])], [names.length, false])
    await c.about('undo')
    assert.deepEqual((await summary({list: 'scenes'})).scenes, scenes)
    await c.script('cdcc.setScene(ctx, undefined)')
    const none = await summary()
    assert.deepEqual([none.objects.count, none.scenes.items.some((s: Any) => s.active)], [0, false])
  })

  test('a list gives 200 items at a time', async () => {
    await c.open('document.new', {discard: true})
    await c.script('for (let i = 0; i < 450; i++) cdcc.run(ctx, "core.object.new", {name: "Object " + i})')
    const all = await summary()
    assert.deepEqual([all.objects.count, all.objects.items.length], [450, 200])
    const names: string[] = []
    for (let from = 0; from < 450; from += 200) {
      const {objects, ...rest} = await summary({list: 'objects', from})
      assert.deepEqual([rest, objects.count, objects.from], [{}, 450, from])
      names.push(...objects.items.map((o: Any) => o.name))
    }
    assert.deepEqual(names, Array.from({length: 450}, (_, i) => `Object ${i}`))
    assert.deepEqual((await summary({list: 'objects', from: 450})).objects.items, [])
    const few = await summary({limit: 3})
    assert.deepEqual([few.objects.count, few.objects.items.length, few.scenes.items.length], [450, 3, 1])
    assert.deepEqual((await summary({list: 'objects', from: 448, limit: 3})).objects.items.map((o: Any) => o.name), ['Object 448', 'Object 449'])
    for (const limit of [0, 201]) await c.refuses('document.summary', {limit}, /'limit' must be at (least 1|most 200)/)
    await c.refuses('document.summary', {from: 5}, /'from' needs 'list'/)
    await c.refuses('document.summary', {list: 'object'}, /'list' must be one of scenes, objects/)
    await c.refuses('document.summary', {list: 'objects', from: -1}, /'from' must be at least 0/)
  })
})
