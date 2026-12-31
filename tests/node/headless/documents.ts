/** Documents, their ids and unsaved changes; the catalog, commands, undo and paths. */
import assert from 'node:assert/strict'
import {existsSync, mkdirSync, readdirSync, readFileSync, rmSync, writeFileSync} from 'node:fs'
import {basename, join} from 'node:path'
import {after, before, describe, test} from 'node:test'

import {addon, DocumentClient, out} from './client.ts'

const folder = join(out, 'files')
rmSync(folder, {recursive: true, force: true})
mkdirSync(folder, {recursive: true})
const fileAt = (name: string) => join(folder, name)

describe('documents', () => {
  let c: DocumentClient
  before(() => {
    c = new DocumentClient()
  })
  after(() => c.close())
  /** A new document, whatever was in the last one. */
  const fresh = () => c.open('document.new', {discard: true})

  test('info says what is running and which document is open', async () => {
    const empty = await c.call('info')
    assert.equal(empty.document, null)
    assert.equal(empty.protocol, 1)
    assert.equal(empty.versions.node, process.versions.node)
    for (const name of ['forgedcc', 'ubertopo', 'coredcc']) assert.match(empty.versions[name], /^[0-9a-f]{40}$/, name)
    assert.equal(empty.addon.path.toLowerCase(), addon.toLowerCase())
    assert.equal(empty.adapter, process.env.FORGEDCC_ADAPTER ?? 'warp')
    assert.equal(empty.log, c.log)
    await fresh()
    assert.deepEqual((await c.call('info')).document, {document: c.document, path: null, unsaved: false})
  })

  test('a document is saved, opened again in another session, and the same', async () => {
    await fresh()
    await c.refuses('document.save', {}, /no file yet: give a path/, 'FailedPrecondition')
    const {object} = await c.run('ubertopo.complex.box', {name: 'Table', size: [2, 1, 0.5]})
    await c.set('scene.objects["Table"].transform.location', [0, 0, 1.5])
    /* A relative path starts at the folder the session was started in. */
    const saved = await c.about('document.save', {path: 'files/table.forge'})
    assert.deepEqual([saved.path, saved.issues], [fileAt('table.forge'), {total: 0, first: []}])
    assert.equal(readFileSync(saved.path).length, saved.bytes)
    assert.deepEqual((await c.call('info')).document, {document: c.document, path: saved.path, unsaved: false})

    const other = new DocumentClient()
    const opened = await other.open('document.open', {path: fileAt('table.forge')})
    assert.deepEqual(
      {...opened, document: '', blocks: 0},
      {document: '', path: saved.path, blocks: 0, missingTypes: [], missingNodeTypes: [], missingBlocks: 0, issues: {total: 0, first: []}}
    )
    assert.equal(opened.blocks, 3)
    assert.deepEqual(await other.get('scene.objects["Table"]'), object, 'the same ref')
    assert.deepEqual(await other.get('scene.objects["Table"].transform.location'), [0, 0, 1.5])
    assert.equal((await other.call('info')).document.unsaved, false)
    /* Without a path, to the file it came from. */
    await other.run('core.block.rename', {block: {path: 'scene.objects["Table"]'}, name: 'Desk'})
    assert.equal((await other.about('document.save')).path, saved.path)
    await other.close()
    assert.doesNotMatch(other.stderr, /unsaved/)

    await c.open('document.open', {path: 'files/table.forge'})
    assert.equal(await c.get('scene.objects[0].name'), 'Desk')
    assert.deepEqual(readdirSync(folder), ['table.forge'], 'no temporary file stays')
  })

  test('unsaved changes are kept unless discard is given', async () => {
    await fresh()
    await c.run('ubertopo.complex.box')
    const kept = c.document
    assert.equal((await c.call('info')).document.unsaved, true)
    await c.refused('document.new', {}, /unsaved changes: save it, or give discard: true/, 'FailedPrecondition')
    await c.refused('document.open', {path: fileAt('table.forge'), discard: false}, /unsaved changes/, 'FailedPrecondition')
    assert.equal(await c.get('complexes.length'), 1)

    await c.about('document.save', {path: fileAt('box.forge')})
    assert.equal((await c.call('info')).document.unsaved, false)
    /* A read changes nothing; a deletion does, also in a document whose file differs from a save after a load. */
    await c.about('catalog')
    await c.get('scene.name')
    await c.open()
    assert.notEqual(c.document, kept)
    await c.open('document.open', {path: fileAt('box.forge')})
    await c.run('core.object.delete', {objects: [{path: 'scene.objects[0]'}]})
    assert.equal((await c.call('info')).document.unsaved, true)
    await c.about('document.save')
    await c.open('document.open', {path: fileAt('box.forge')})
    assert.equal((await c.call('info')).document.unsaved, false)
    assert.equal(await c.get('scene.objects.length'), 0)
  })

  test('the id of an earlier document is refused', async () => {
    await fresh()
    const old = c.document
    await fresh()
    assert.notEqual(c.document, old)
    for (const [method, params] of [
      ['catalog', {}], ['command.run', {id: 'ubertopo.complex.box'}], ['path.get', {path: 'scene.name'}], ['undo', {}],
      ['document.save', {path: fileAt('old.forge')}],
    ] as const) {
      await c.refused(method, {document: old, ...params}, /is not open any more, or never was/, 'NotFound')
    }
    assert.ok(!existsSync(fileAt('old.forge')))
    assert.equal(await c.get('complexes.length'), 0)
  })

  test('a file that cannot be opened or written leaves the document as it was', async () => {
    await fresh()
    await c.refused('document.open', {path: fileAt('none.forge')}, /can't open .*none\.forge: there is no such file/, 'NotFound')
    await c.refused('document.open', {path: folder}, /can't open .*files/, 'FailedPrecondition')
    writeFileSync(fileAt('junk.forge'), 'junk')
    await c.refused('document.open', {path: fileAt('junk.forge')}, /too short/, 'InvalidArgument')
    await c.refuses('document.save', {path: join(folder, 'none', 'x.forge')}, /can't save .*: there is no such file or folder/, 'NotFound')
    await c.refuses('document.save', {path: folder}, /can't save/, 'FailedPrecondition')
    assert.equal(await c.get('scene.name'), 'Scene')
    assert.equal((await c.call('info')).document.path, null)
    assert.deepEqual(readdirSync(out).filter((f) => f.endsWith('.tmp')), [], `beside ${basename(folder)}`)
  })

  test('catalog finds commands by words, and gives one in full', async () => {
    await fresh()
    const all = await c.about('catalog')
    assert.ok(all.length > 50)
    for (const e of all) assert.ok(e.id && e.description, JSON.stringify(e))
    const found = await c.about('catalog', {match: 'COMPLEX  hole'})
    assert.ok(found.some((e: {id: string}) => e.id === 'ubertopo.complex.cutHole'))
    assert.ok(found.length < 10)
    for (const e of found) assert.match(JSON.stringify(e), /(?=.*complex)(?=.*hole)/i)
    assert.deepEqual(await c.about('catalog', {match: 'no such words'}), [])
    const box = await c.about('catalog', {command: 'ubertopo.complex.box'})
    assert.equal(box.inputs.find((i: {name: string}) => i.name === 'size').kind, 'Vec3')
    assert.ok(box.outputs.length > 0)
    await c.refuses('catalog', {command: 'ubertopo.complex.boxx'}, /did you mean: ubertopo\.complex\.box/, 'NotFound')
    await c.refuses('catalog', {command: 'a', match: 'b'}, /match or command, not both/)
  })

  test('a refused command says why, and changes nothing', async () => {
    await fresh()
    const e = await c.refuses('command.run', {id: 'ubertopo.complex.boxx'}, /./, 'NotFound')
    assert.equal(
      e.message,
      "no command 'ubertopo.complex.boxx' (did you mean: ubertopo.complex.box, ubertopo.complex.set, ubertopo.complex.make?)"
    )
    await c.refuses('command.run', {id: 'ubertopo.complex.box', inputs: {sise: 1}}, /no input 'sise'.*did you mean: size/, 'NotFound')
    await c.refuses('command.run', {id: 'ubertopo.complex.box', inputs: {size: 'big'}}, /size: expected Vec3, got String/, 'TypeMismatch')
    await c.refuses('command.run', {id: 'ubertopo.complex.make'}, /needs input 'positions'/, 'FailedPrecondition')
    await c.refuses('undo', {}, /nothing to undo/, 'FailedPrecondition')
    assert.equal((await c.call('info')).document.unsaved, false)
  })

  test('a command does not remember the inputs of the last run', async () => {
    await fresh()
    for (const name of ['A', 'B', 'C']) await c.run('ubertopo.complex.box', {name, location: [1, 0, 0]})
    const object = (name: string) => ({path: `scene.objects["${name}"]`})
    await c.run('core.object.setParent', {parent: object('A'), objects: [object('B')], keepWorld: false})
    assert.deepEqual(await c.get('scene.objects["B"].transform.location'), [1, 0, 0])
    /* keepWorld is true by default, so C stays where it is in the world. */
    await c.run('core.object.setParent', {parent: object('A'), objects: [object('C')]})
    assert.deepEqual(await c.get('scene.objects["C"].transform.location'), [0, 0, 0])
  })

  test('undo and redo say what is left', async () => {
    await fresh()
    const {object} = await c.run('ubertopo.complex.box', {name: 'A'})
    await c.run('core.block.rename', {block: object, name: 'B'})
    assert.deepEqual(await c.about('undo'), {canUndo: true, canRedo: true})
    assert.equal(await c.get('scene.objects[0].name'), 'A')
    assert.deepEqual(await c.about('undo'), {canUndo: false, canRedo: true})
    assert.equal(await c.get('complexes.length'), 0)
    assert.deepEqual(await c.about('redo'), {canUndo: true, canRedo: true})
    assert.deepEqual(await c.about('redo'), {canUndo: true, canRedo: false})
    assert.deepEqual(await c.get('scene.objects["B"]'), object)
    await c.refuses('redo', {}, /nothing to redo/, 'FailedPrecondition')
  })

  test('path.describe says what a value is, and what is in a struct, a pointer and a collection', async () => {
    await fresh()
    for (const name of ['One', 'Two', 'Two']) await c.run('ubertopo.complex.box', {name})
    const at = (path: string) => c.about('path.describe', {path})

    const location = await at('scene.objects["One"].transform.location')
    assert.deepEqual([location.kind, location.unit, location.displayUnit, location.components], ['Vec3', 'Length', 'm', ['X', 'Y', 'Z']])
    await c.run('render.material.new', {name: 'M'})
    const roughness = await at('materials["M"].roughness')
    assert.deepEqual([roughness.kind, roughness.hardMin, roughness.hardMax], ['Float', 0, 1])
    const unit = await at('scene.units.lengthUnit')
    assert.deepEqual(unit.items.slice(0, 2), [{key: 'meter', value: 0}, {key: 'kilometer', value: 1}])

    const objects = await at('scene.objects')
    assert.deepEqual([objects.kind, objects.target, objects.count], ['Collection', 'coredcc.SceneObject', 3])
    assert.deepEqual(objects.contents.map((o: {name: string}) => o.name), ['One', 'Two', 'Two'])
    /* Two of one name: the paths by index, and the refs, tell them apart. */
    assert.deepEqual(objects.contents[2], {path: 'scene.objects[2]', name: 'Two', value: await c.get('scene.objects[2]')})
    assert.notDeepEqual(objects.contents[1].value, objects.contents[2].value)
    const faces = await at('complexes[0].faces')
    assert.equal(faces.count, 6)
    assert.match(faces.contents[0].key, /^[0-9a-f]{32}$/)

    const member = (d: {members: {name: string}[]}, name: string) => d.members.find((m) => m.name === name)
    const object = await at('scene.objects["One"]')
    assert.deepEqual([object.kind, object.type], ['Struct', 'coredcc.Object'])
    assert.deepEqual(member(object, 'flags'), {name: 'flags', kind: 'Flags'}, "its parent struct's")
    assert.deepEqual(member(object, 'data'), {name: 'data', kind: 'Pointer', target: 'coredcc.ObjectData'})
    const transform = await at('scene.objects["One"].transform')
    assert.deepEqual([transform.kind, transform.type], ['Pointer', 'coredcc.TransformChannels:core.transform.trs'])
    assert.ok(member(transform, 'location'))
    const parent = await at('scene.objects["One"].parent')
    assert.deepEqual([parent.kind, parent.target, parent.value], ['Pointer', 'coredcc.SceneObject', null])
    assert.equal((await at('complexes.length')).kind, 'Length')
    await c.refuses('path.describe', {path: 'scene.nam'}, /no member 'nam'.*did you mean: name/, 'NotFound')
  })

  test('path.describe works for every member of the document, and lists at most 100 items', async () => {
    await fresh()
    for (const path of ['scene', 'scenes', 'complexes', 'commandDefaults', 'toolSettings', 'evaluated', 'driverGraphs', 'materials', 'images', 'lights', 'cameras']) {
      const d = await c.about('path.describe', {path})
      assert.ok(d.kind === 'Collection' ? d.contents.length === Math.min(d.count, 100) : d.members.length > 0, path)
    }
    await c.run('ubertopo.complex.prism', {sides: 200, name: 'Column'})
    const faces = await c.about('path.describe', {path: 'complexes["Column"].faces'})
    assert.deepEqual([faces.count, faces.contents.length], [202, 100])
  })
})
