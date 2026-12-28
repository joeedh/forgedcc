/** script.run: what a script gets and gives, its undo step, and what is left when it fails. */
import assert from 'node:assert/strict'
import {after, before, describe, test} from 'node:test'

import {DocumentClient} from './client.ts'

describe('scripts', () => {
  let c: DocumentClient
  before(() => {
    /* stderr stays unread for all of them. */
    c = new DocumentClient({ignoreStderr: true})
  })
  after(() => c.close())
  const fresh = () => c.open('document.new', {discard: true})

  test('a script builds a complex from arrays, reads it through topology, and returns numbers', async () => {
    await fresh()
    const r = await c.about('script.run', {
      code: `
        const positions: number[] = []
        for (let i = 0; i < 8; i++) positions.push((i & 1) * 2, ((i >> 1) & 1) * 3, ((i >> 2) & 1) * 4)
        const loops = [0, 2, 3, 1, 4, 5, 7, 6, 0, 1, 5, 4, 2, 6, 7, 3, 0, 4, 6, 2, 1, 3, 7, 5]
        const made = forgedcc.makeComplex(ctx, {positions, loops, loopSizes: [4, 4, 4, 4, 4, 4]}, {name: 'Block'})
        const t = forgedcc.topology(ctx, 'Block')
        const top = [...t.verts()].filter((v) => v.position()[2] === 4)
        console.log('made', made.faceKeys().length, 'faces')
        return {object: made.object, faces: [...t.faces()].length, edges: [...t.edges()].length, top: top.length, size: new Float64Array([2, 3, 4])}
      `,
    })
    const {object, ...numbers} = r.result
    assert.deepEqual(numbers, {faces: 6, edges: 12, top: 4, size: [2, 3, 4]})
    assert.equal(r.printed, 'made 6 faces\n')
    assert.deepEqual(await c.get('scene.objects["Block"]'), object, 'a ref that other requests take')
  })

  test('a script is one undo step, and one without commands is none', async () => {
    await fresh()
    await c.run('ubertopo.complex.box', {name: 'Before'})
    await c.script('for (const name of ["A", "B", "C"]) forgedcc.box(ctx, [1, 1, 1], {name}); cdcc.set(ctx, "scene.objects[0].transform.location", [0, 0, 7])')
    assert.equal(await c.script('return cdcc.get(ctx, "complexes.length")'), 4)
    assert.deepEqual(await c.about('undo'), {canUndo: true, canRedo: true})
    const now = async () => [await c.get('complexes.length'), await c.get('scene.objects[0].transform.location')]
    assert.deepEqual(await now(), [1, [0, 0, 0]])
    /* One whose commands had nothing to do is none either. The box has only triangles from here on. */
    await c.about('redo')
    assert.deepEqual(await now(), [4, [0, 0, 7]])
    const split = {id: 'ubertopo.complex.triangulate', inputs: {block: {path: 'complexes[0]'}}}
    await c.about('command.run', split)
    await c.script('cdcc.set(ctx, "scene.objects[0].transform.location", [0, 0, 8])')
    await c.about('undo')
    await c.about('command.run', split)
    await c.script('for (let i = 0; i < 2; i++) forgedcc.triangulate(ctx, cdcc.get(ctx, "complexes[0].name"))')
    assert.deepEqual(await c.about('redo'), {canUndo: true, canRedo: false})
    assert.deepEqual(await now(), [4, [0, 0, 8]])
  })

  test('a script cuts a box into bands and twists it, in one undo step', async () => {
    await fresh()
    await c.run('ubertopo.complex.box', {name: 'Post', size: [1, 1, 4]})
    const twisted = await c.script(`
      const {cuts, pieces, faces} = forgedcc.cutBands(ctx, 'Post', {along: [0, 0, 1], count: 8, from: [0, 0, 0], to: 4})
      const corners = [...forgedcc.topology(ctx, 'Post').verts()]
      const to = corners.flatMap((v) => {
        const [x, y, z] = v.position()
        const [c, s] = [Math.cos(z / 4), Math.sin(z / 4)]
        return [x * c - y * s, x * s + y * c, z]
      })
      const split = forgedcc.setPositions(ctx, 'Post', corners.map((v) => v.key()), to, {split: true})
      return {cuts, cut: pieces().size, faces: faces.length, triangles: split.faceIds.length / 16}
    `)
    /* four sides of eight bands, and the two ends */
    assert.deepEqual(twisted, {cuts: 7, cut: 4, faces: 34, triangles: 64})
    await c.scriptFails("forgedcc.cutBands(ctx, 'Post', {along: [0, 0, 1], count: 4, to: 9})", /`to` is 9, but along this direction the faces reach from 0 to 4/)
    await c.about('undo')
    assert.equal(await c.script("return forgedcc.topology(ctx, 'Post').count('face')"), 6)
  })

  test('a script that throws after edits: they are taken back, the undo history stays, and the error says where', async () => {
    await fresh()
    await c.run('ubertopo.complex.box', {name: 'Before'})
    const code = 'console.log("one")\nforgedcc.box(ctx, [1, 1, 1])\nconsole.error("two"); throw new Error("no more")\n'
    const e = await c.scriptFails(code, /^line 3, column 29: Error: no more$/, 'ScriptThrew')
    assert.deepEqual(e.data, {status: 'ScriptThrew', line: 3, column: 29, printed: 'one\ntwo\n'})
    assert.equal(await c.get('complexes.length'), 1)
    /* A refusal keeps coredcc's status and suggestions. */
    await c.scriptFails('forgedcc.box(ctx, [1, 1, 1])\ncdcc.run(ctx, "ubertopo.complex.boxx")', /^line 2, column 6: no command .* \(did you mean: ubertopo\.complex\.box/, 'NotFound')
    await c.scriptFails('throw {why: "odd"}', /the script threw \{ why: 'odd' \}/, 'ScriptThrew')
    await c.scriptFails('throw undefined', /the script threw undefined/, 'ScriptThrew')
    assert.deepEqual(await c.about('undo'), {canUndo: false, canRedo: true})
    assert.equal(await c.get('complexes.length'), 0)
  })

  test('a script that throws after what undo does not cover: the document is loaded again, and the error says so', async () => {
    const gone = /undo history is gone/
    await fresh()
    await c.run('ubertopo.complex.box', {name: 'Before'})
    const {document} = await c.call('info')
    const e = await c.scriptFails('cdcc.setScene(ctx, undefined); throw new Error("x")', gone, 'ScriptThrew')
    assert.equal(e.data!.undoHistoryLost, true)
    assert.equal(await c.get('scene.objects[0].name'), 'Before')
    assert.deepEqual((await c.call('info')).document, document)
    await c.refuses('undo', {}, /nothing to undo/)

    await c.run('ubertopo.complex.box', {name: 'Second'})
    const cleared = await c.scriptFails('forgedcc.closeGroups(ctx); forgedcc.box(ctx, [1, 1, 1]); cdcc.clearHistory(ctx); throw 1', gone, 'ScriptThrew')
    assert.equal(cleared.data!.undoHistoryLost, true)
    assert.equal(await c.get('complexes.length'), 2)
    /* The same with nothing else changed: only the history is gone. */
    await c.run('ubertopo.complex.box', {name: 'Third'})
    await c.scriptFails('forgedcc.closeGroups(ctx); cdcc.clearHistory(ctx); throw 1', /The script cleared the undo history/)
    assert.equal(await c.get('complexes.length'), 3)
  })

  test('what a timer of an earlier script did counts as unsaved, and stays when a later script fails', async () => {
    await fresh()
    await c.script('setTimeout(() => forgedcc.box(ctx, [1, 1, 1]), 1)')
    await new Promise((done) => setTimeout(done, 100))
    assert.equal((await c.call('info')).document.unsaved, true)
    await c.script('setTimeout(() => forgedcc.box(ctx, [1, 1, 1]), 1)')
    await new Promise((done) => setTimeout(done, 100))
    await c.scriptFails('forgedcc.box(ctx, [1, 1, 1]); throw 1', /the script threw 1$/)
    assert.equal(await c.get('complexes.length'), 2)
    assert.equal((await c.about('undo')).canUndo, true)
  })

  test('an interactive command left open is taken back, and later requests run', async () => {
    await fresh()
    const {complex} = await c.run('ubertopo.complex.box', {name: 'Slab'})
    const begin = 'cdcc.beginInteractive(ctx, "ubertopo.complex.drag", {block: cdcc.get(ctx, "complexes[0]")}); cdcc.writeInteractive(ctx, "complexes[0].faces[0].weight", 0.5)'
    await c.scriptFails(begin, /left the interactive command ubertopo\.complex\.drag open: end it with/, 'InvalidArgument')
    await c.scriptFails(`${begin}; throw new Error("x")`, /Error: x$/)
    assert.equal(await c.get('complexes[0].faces[0].weight'), 0)
    await c.script(`${begin}; cdcc.commitInteractive(ctx)`)
    assert.equal(await c.get('complexes[0].faces[0].weight'), 0.5)
    assert.deepEqual(await c.about('undo'), {canUndo: true, canRedo: true})
    assert.ok(complex.ref)
  })

  test('odd results still say something, and the edits stay', async () => {
    await fresh()
    const r = await c.script(`
      forgedcc.box(ctx, [1, 1, 1])
      const a = {n: 2n ** 70n, none: undefined}
      a.self = a
      return [a, 5n, new Map([['k', 1]])]`)
    assert.deepEqual(r, [{n: '1180591620717411303424', none: null, self: '[Circular]'}, '5', [['k', 1]]])
    assert.equal(await c.script('forgedcc.box(ctx, [1, 1, 1])'), null)
    assert.equal(await c.get('complexes.length'), 2)
  })

  test('200 KB printed come back whole, and past the limit the answer says how much is missing', async () => {
    const r = await c.about('script.run', {code: 'for (let i = 0; i < 2000; i++) console.log("x".repeat(99)); process.stdout.write("to the log\\n")'})
    assert.equal(r.printed.length, 200_000)
    assert.equal(r.printedDropped, undefined)
    const more = await c.about('script.run', {code: 'for (let i = 0; i < 20; i++) console.log("x".repeat(99_999))'})
    assert.deepEqual([more.printed.length, more.printedDropped], [1_000_000, 1_000_000])
  })

  test('what does not work in a script says what to do instead', async () => {
    await fresh()
    await c.scriptFails('const x = 1\nimport fs from "node:fs"', /^line 2, column 1: import and export don't work in a script.*getBuiltinModule/, 'InvalidArgument')
    await c.scriptFails('import("node:fs").then(() => {}); return 1', /import and export don't work/)
    await c.scriptFails('return import("node:fs").readFileSync("x")', /import and export don't work/)
    await c.scriptFails('  const x = await fetch("x")', /^line 1, column 13: await doesn't work in a script/)
    await c.scriptFails('enum Side {A}', /^line 1, column 1: enum doesn't work.*Use an object/)
    await c.scriptFails('return (async () => 1)()', /returned a promise, and nothing waits for it/)
    assert.deepEqual(await c.script('return process.getBuiltinModule("node:path").basename("a/b")'), 'b')
    /* The rest of an async function runs later. What it does at once is taken back too. */
    await c.scriptFails('return (async () => { await 0; forgedcc.box(ctx, [1, 1, 1]) })()', /returned a promise.*undo history is gone/)
    assert.equal(await c.get('complexes.length'), 0)
  })
})
