/** Every kind of value, into a document and back out, by paths and by commands. */
import assert from 'node:assert/strict'
import {after, before, describe, test} from 'node:test'

import {DocumentClient, type Any} from './client.ts'

describe('values', () => {
  let c: DocumentClient
  const box = 'scene.objects["Box"]'
  before(async () => {
    c = new DocumentClient()
    await c.open()
    await c.run('ubertopo.complex.box', {name: 'Box'})
  })
  after(async () => {
    await c.close()
  })

  /** Defines a custom property, sets each value, and expects it back the same. */
  async function custom(name: string, inputs: Any, values: Any[]) {
    await c.run('core.customProperty.add', {block: {path: box}, name, ...inputs})
    const at = `${box}.custom["${name}"].value`
    for (const v of values) {
      assert.equal(await c.set(at, v), null)
      assert.deepEqual(await c.get(at), v)
    }
    return at
  }

  test('numbers, texts and vectors', async () => {
    await custom('bool', {kind: 'BOOL'}, [true, false])
    const int = await custom('int', {kind: 'INT'}, [0, -7, 2 ** 53])
    await c.refuses('path.set', {path: int, value: 1.5}, /not an integer/, 'OutOfRange')
    await c.refuses('path.set', {path: int, value: '5'}, /expected Int, got String/, 'TypeMismatch')
    /* Past 2^53: out as a text. In only where JSON carries it exactly, here as a float. */
    c.write(`{"jsonrpc":"2.0","id":"big","method":"path.set","params":{"document":"${c.document}","path":${JSON.stringify(int)},"value":1e17}}\n`)
    assert.equal((await c.answer('big')).result, null)
    assert.equal(await c.get(int), '100000000000000000')
    c.write(`{"jsonrpc":"2.0","id":"odd","method":"path.set","params":{"document":"${c.document}","path":${JSON.stringify(int)},"value":9007199254740993}}\n`)
    assert.match((await c.answer('odd')).error!.message, /9007199254740993 is a whole number past 2\^53/)
    assert.equal(await c.get(int), '100000000000000000')

    await custom('float', {kind: 'FLOAT'}, [2, -0.25, 1e300])
    await custom('text', {kind: 'STRING'}, ['', 'two\nlines "quoted" héllo 世 😀'])
    await custom('vec2', {kind: 'VEC2'}, [[1, 2]])
    await custom('vec3', {kind: 'VEC3'}, [[1, 2.5, -3]])
    await custom('vec4', {kind: 'VEC4'}, [[1, 2, 3, 4]])
    await custom('quat', {kind: 'QUAT'}, [[0, 0, 1, 0]])
    await custom('mat4', {kind: 'MAT4'}, [[1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 7, 8, 9, 1]])
  })

  test('bytes, enums and flags', async () => {
    const bytes = await custom('bytes', {kind: 'BYTES'}, [{hex: ''}, {hex: '00ff10'}])
    await c.refuses('path.set', {path: bytes, value: {hex: 'abc'}}, /two hex digits for each byte/)
    const kind = await custom('enum', {kind: 'ENUM', items: ['a', 'b']}, ['b', 'a'])
    await c.refuses('path.set', {path: kind, value: 'c'}, /no item 'c'/, 'NotFound')
    await custom('flags', {kind: 'FLAGS', items: ['a', 'b', 'c']}, [['b'], ['a', 'c'], []])
    await c.set(`${box}.flags`, ['HIDDEN'])
    assert.deepEqual(await c.get(`${box}.flags`), ['HIDDEN'])
  })

  test('lists, also of a length that a vector could have', async () => {
    await custom('floats', {kind: 'LIST', itemKind: 'FLOAT'}, [[], [1], [1.5, 2], [1, 2, 3], [1, 2, 3, 4, 5]])
    await custom('ints', {kind: 'LIST', itemKind: 'INT'}, [[1, 2, 3], Array.from({length: 16}, (_, i) => i)])
    await custom('bools', {kind: 'LIST', itemKind: 'BOOL'}, [[true, false], [true, false, true, true, false]])
    await custom('texts', {kind: 'LIST', itemKind: 'STRING'}, [['a', 'b', 'c']])
    await custom('points', {kind: 'LIST', itemKind: 'VEC3'}, [[[1, 2, 3], [4, 5, 6]]])
  })

  test('pointers: by ref, by path, absent, and in lists', async () => {
    const {object} = await c.run('ubertopo.complex.box', {name: 'Other'})
    assert.match(object.ref, /^@block\(coredcc, [0-9a-f]{32}\) : coredcc\.Object$/)
    const active = 'scene.activeObject'
    assert.equal(await c.get(active), null)
    await c.set(active, object)
    assert.deepEqual(await c.get(active), object)
    await c.set(active, {path: box})
    assert.deepEqual(await c.get(active), await c.get(box))
    await c.set(active, null)
    assert.equal(await c.get(active), null)

    const at = await custom('objects', {kind: 'LIST', itemKind: 'POINTER', target: 'coredcc.SceneObject'}, [[]])
    await c.set(at, [{path: box}, object, null])
    /* In a list a ref ends with the list's type, not the block's: the part before " : " is what names the block. */
    const block = (p: Any) => p && p.ref.split(' : ')[0]
    assert.deepEqual((await c.get(at)).map(block), [block(await c.get(box)), block(object), null])
    /* What came out goes in again. */
    await c.set(at, (await c.get(at)).slice(0, 2).reverse())
    assert.deepEqual((await c.get(at)).map(block), [block(object), block(await c.get(box))])

    await c.refuses('path.set', {path: active, value: {path: 'scene.camera'}}, /no member 'camera'/, 'NotFound')
    await c.refuses('path.set', {path: active, value: {path: 'scene.name'}}, /"scene\.name"\}: it is a value, not something to point to/, 'TypeMismatch')
    await c.refuses('path.set', {path: active, value: {path: active}}, /it is empty/, 'TypeMismatch')
    await c.refuses('path.set', {path: active, value: {ref: 'nonsense'}}, /./, 'InvalidArgument')
    await c.refuses('path.set', {path: active, value: {ref: 5}}, /\{"ref": \.\.\.\} takes a text/)
    const {objects} = await c.run('core.object.duplicate', {objects: [{path: 'scene.objects["Other"]'}]})
    assert.equal(objects.length, 1)
    assert.match(objects[0].ref, /^@block/)
  })

  test('structs in a list: the stops of a color ramp', async () => {
    await c.run('render.material.new', {name: 'M'})
    const {network} = await c.run('render.material.newNetwork', {material: {path: 'materials["M"]'}})
    const {node} = await c.run('core.graph.node.add', {graph: network, type: 'render.shader.colorRamp'})
    const stops = `materials["M"].network.nodes[#${node}].params.stops`
    const value = [{position: 0, color: [1, 0, 0], alpha: 1}, {position: 0.5, color: [0, 0, 1], alpha: 0.25}]
    await c.set(stops, value)
    assert.deepEqual(await c.get(stops), value)
    /* A command whose input is named path, which at the top of the inputs means just that. */
    await c.run('core.list.insert', {path: stops, index: 1})
    assert.equal(await c.get(`${stops}.length`), 3)
    const {item} = await c.about('path.describe', {path: stops})
    assert.deepEqual(item.fields.map((f: {name: string}) => f.name), ['position', 'color', 'alpha'])
    await c.refuses('path.set', {path: stops, value: [{struct: {hex: '00'}}]}, /hex/, 'InvalidArgument')
  })

  test('command outputs: enums are keys, absent outputs null, bytes hex, and commands take keys', async () => {
    const [a, b] = [{path: box}, {path: 'scene.objects["Other"]'}]
    await c.set('scene.objects["Other"].transform.location', [3, 0, 0])
    const near = await c.run('ubertopo.complex.clearance', {objectA: a, objectB: b, sideA: 'FRONT'})
    assert.deepEqual([near.status, near.distance], ['APART', 2])
    const beyond = await c.run('ubertopo.complex.clearance', {objectA: a, objectB: b, maxDistance: 1})
    assert.deepEqual([beyond.status, beyond.faceA], ['BEYOND', null])
    await c.refuses('command.run', {id: 'ubertopo.complex.clearance', inputs: {objectA: a, objectB: b, sideA: 'SIDE'}}, /no item 'SIDE'/, 'NotFound')

    const made = await c.run('ubertopo.complex.box', {name: 'Moved', object: false})
    assert.equal(made.object, null)
    assert.deepEqual([made.vertIds.hex.length, made.faceIds.hex.length], [8 * 32, 6 * 32])
    /* Every 32 digits are one key: the first face goes up by one. */
    const [face] = made.faceIds.hex.match(/.{32}/g)
    await c.run('ubertopo.complex.extrude', {block: made.complex, keys: [face], offset: [0, 0, -1]})
    assert.equal(await c.get('complexes["Moved"].faces.length'), 10)
  })

  test('overlaps: a post sunk into a slab is found, and a stool that stands on it is not', async () => {
    const make = async (name: string, size: number[], location: number[]) =>
      (await c.run('ubertopo.complex.box', {name, size, location})).object as {ref: string}
    const slab = await make('Slab', [2, 2, 0.5], [40, 0, 0])
    const post = await make('Post', [0.25, 0.25, 1], [41, 1, 0.25])
    const stool = await make('Stool', [0.5, 0.5, 0.5], [40, 0, 0.5])
    const r = await c.run('ubertopo.complex.overlaps', {objects: [slab, post, stool], onlyEachOther: true})
    assert.deepEqual([r.overlapCount, r.undecidedCount, r.objectCount, r.notes], [1, 0, 3, []])
    const [hit] = r.overlaps
    assert.deepEqual([hit.nameA, hit.nameB].sort(), ['Post', 'Slab'])
    assert.ok(hit.ballDiameter > 0.249 && hit.ballDiameter <= 0.25, `${hit.ballDiameter}`)
    assert.deepEqual(hit.sharedBox, [0.25, 0.25, 0.25])
    assert.equal((await c.run('ubertopo.complex.overlaps', {objects: [stool]})).overlapCount, 0)
    const all = await c.run('ubertopo.complex.overlaps')
    assert.ok(all.overlaps.some((x: {nameA: string; nameB: string}) => [x.nameA, x.nameB].includes('Post')))
    await c.refuses('command.run', {id: 'ubertopo.complex.overlaps', inputs: {onlyEachOther: true}}, /needs objects/, 'InvalidArgument')
  })

  test('feedback on a complex: no wall is null, faults name both faces, and a hash tells a change', async () => {
    const {object, complex, faceIds} = await c.run('ubertopo.complex.box', {name: 'Block', size: [4, 3, 3], location: [20, 0, 0]})
    await c.run('ubertopo.complex.setOccupancyAt', {object, point: [22, 1.5, 1.5], value: 'SOLID'})
    const thick = await c.run('ubertopo.complex.thickness', {object, targetSamples: 2000})
    assert.deepEqual([thick.min, thick.max, thick.wallCount], [null, null, 0])
    assert.ok(thick.ballDiameter > 2.8 && thick.ballDiameter <= 3)

    const hash = async () => (await c.run('ubertopo.complex.contentHash', {block: complex})).hash
    const before = await hash()
    assert.match(before, /^[0-9a-f]{32}$/)
    assert.deepEqual(await c.run('ubertopo.complex.validate', {block: complex}), {
      valid: true, issueCount: 0, issues: [], openEdgeCount: 0, openEdges: [], openLoopCount: 0, openLoops: [],
      crossingFaces: 0, crossingUnused: 0, crossings: [], crossingsMore: false, crossingsJoined: [], crossingsJoinedNote: '',
    })
    await c.run('ubertopo.complex.extrude', {block: complex, keys: [faceIds.hex.slice(0, 32)], offset: [0, 0, -1]})
    assert.notEqual(await hash(), before)
    await c.about('undo')
    assert.equal(await hash(), before)

    /* Two squares that cross. */
    await c.script(`forgedcc.makeComplex(ctx, {
      positions: [0, 0, 0,  2, 0, 0,  2, 2, 0,  0, 2, 0,  1, 0.5, -1,  1, 1.5, -1,  1, 1.5, 1,  1, 0.5, 1],
      loops: [0, 1, 2, 3,  4, 5, 6, 7],
      loopSizes: [4, 4],
    }, {name: 'Crossed'})`)
    const {valid, issues} = await c.run('ubertopo.complex.validate', {block: {path: 'complexes["Crossed"]'}})
    assert.equal(valid, false)
    assert.deepEqual([issues[0].code, issues[0].domain], ['FaceIntersection', 'faces'])
    assert.ok(issues[0].key !== issues[0].face && issues[0].face.length === 32)
  })
})
