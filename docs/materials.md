# Several materials in one object

An object can be drawn with several materials: a house has brick walls, a tiled roof and a painted door, and is one mesh. The mesh gives
names such as `brick` to its triangles, and this guide says which material a name means. How the renderer draws such an object is in
[the plan](plans/2026-12-24-object-materials.md).

## Which meshes have names
- **A block or an object type states them,** through coredcc's render geometry: a number for each triangle, and a name for each number. coredcc's
  [mesh-materials.md](https://github.com/joeedh/coredcc/blob/master/docs/mesh-materials.md) is the guide for writing them.
- **UberTopo's complexes state none yet.** `forgedcc.box`, `makeComplex` and the `ubertopo` commands make meshes without names, which are drawn with
  their single material.
- **[Generated objects](scripting/procedural-graphs.md#generated-objects) do:** a procedural graph names its faces, such as `brick`, `glass` and `wood`.
- **[Lists of copies](rendering/surfaces.md#many-copies-in-one-object)** have names too, for the parts of the copied meshes or for whole copies.
- **An object type of a script can,** with `materialNames` and `writeMaterials`. This one is two squares:
```ts
cdcc.defineKit(ctx, {id: 'mykit'}, () =>
  cdcc.defineObjectType(ctx, {
    id: 'mykit.squares',
    transformType: 'core.transform.trs',
    read: () => [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1],
    writeChannels: () => {},
    renderGeometry: {
      version: () => 1,
      materialNames: () => ['brick', 'glass'],
      fill: (key, sink) => {
        sink.begin(8, 12)
        sink.writePositions(0, new Float32Array([0,0,0, 1,0,0, 1,1,0, 0,1,0, 1,0,0, 2,0,0, 2,1,0, 1,1,0]))
        sink.writeIndices(0, new Uint32Array([0,1,2, 0,2,3, 4,5,6, 4,6,7]))
        sink.writeMaterials(0, new Uint32Array([0, 0, 1, 1])) // one number for each triangle
      },
    },
  })
)
```
- **When the names or numbers change, `version` has to change,** as for any other change of the mesh.

## Which material a name means
For the triangles called `brick`, the first of these that exists:
1. the material assigned to the **object** for `brick`;
2. the material assigned to the object's **data** (its mesh) for `brick`;
3. a material in the document **with the name `brick`**, if only one material has that name;
4. the material assigned to the object without a name;
5. the material assigned to its data without a name;
6. the default grey.

- **You don't have to assign a material to the `brick` triangles.** Make a material named `brick`, and they use it.
- **Triangles without a name** start at step 4. An object whose mesh has no names is drawn with its single material.
- **Names are case-sensitive and must match exactly.** A material named `Brick` doesn't match `brick`.
- **If two materials have the same name,** step 3 uses neither of them and a warning reports it. A duplicated material keeps its name, so this
  can happen by accident. Rename one, delete one, or assign the right one.
- **A material assigned without a name fills the gaps.** It doesn't paint parts that steps 1 to 3 have found a material for.
- **A deleted material is skipped,** and an undo brings it back.

## Assigning a material to a name
```ts
const run = (id, inputs) => cdcc.run(ctx, id, inputs, {lastUsed: false})
const {material} = run('render.material.new', {name: 'Old tiles', baseColor: [0.3, 0.1, 0.06]})
run('render.material.assign', {target: house, material, name: 'roof'}) // this house's roof
run('render.material.assign', {target: house, name: 'roof'})           // takes it off again
```
- **`target`** is an object, or its data. On the data it counts for every object that shares the mesh.
- **Without `name`** the command sets the single material.
- **Any name is taken,** also one that the mesh doesn't have now, because a generated mesh can lose a name and get it back. The render warns.
- **It is one undo step,** or none when the target has that assignment already, or doesn't have the one to take away.
- **It is saved with the document.** forgedcc versions from before 2026-12-25 can't read assignments saved by this one, and draw such objects grey.

## Finding out what is drawn
- **`forgedcc.objectMaterials(ctx, [house])`** gives a list for each object: every name its mesh states, the `material`, and in `from` the step that
  it came from: `objectPair`, `dataPair`, `name`, `object`, `data` or `none`. `several` is true when several materials have that name.
  - It draws nothing and doesn't read the triangles, so names that no triangle has are listed too.
  - The names of its list of copies come after those of its own mesh, and `instances` is the number of copies. The
    wires and the insulators of a power line are such copies. A wire's material is found by the name `wire`, for example.
  - If `materialNames` throws (or the list can't be read), the object gets an `error` in place of its names.
- **`document.summary`** of the [headless mode](headless.md) has the same as `materials` for each object with names, or `materialsError`. It lists at
  most 50 names an object. When there are more, `materialCount` says how many.

## Warnings
A render lists them in its result. They only speak of names that some triangle has, and each comes at most 8 times, with a line that counts the rest.

| Warning | What to do |
|---|---|
| `No material for 'trim', which 'House' and 11 more objects use, so it is drawn grey. ...` | Make a material called `trim`, or assign one with `name` |
| `3 materials are called 'brick', so none is taken by its name. ...` | Assign one, or rename the others |
| `'House' has a material for 'brik', but its mesh has no such name. It has 'brick', 'glass'.` | Assign it to the right name, and take this one off |
| `'Red', assigned to 'House', isn't drawn: every part of its mesh has a material of its own. ...` | Assign it with a `name`, or take it off |
| `'House' has a mesh of 300 parts with materials, and at most 256 can be drawn, so it is drawn with its single material.` | Use fewer names |
| `Object 'House' wasn't drawn: ...` | The script's `materialNames` failed, or it gave other names without a new `version`. One line names all objects that share the mesh |

- **All triangles with the same number form one part.** If parts with consecutive numbers have the same name, they are joined. A mesh with a number for each
  name therefore has a part for each name that is used, and one more for triangles without a name.

## In pictures
- **The id image, outlines and `faceAt`** go by object. A border between two materials isn't an outline.
- **The cut view** keeps the material of each face that is left. With `cut.colorFrom = "object"`, a cut face has the color of the material that covers
  the largest area of the mesh.
- **What it costs:** an object is drawn once for each part, and once in all in each shadow map. Parts that have the same material still count
  each, unless the whole object has one material.
