# Sheets that cross: forgedcc's part

What was built in forgedcc for UberTopo's plan
[Sheets that cross each other on purpose](https://github.com/joeedh/UberTopo/blob/master/docs/plans/2026-12-28-crossing-sheets.md), stage 5, on 2026-12-29.
How to use it: [the guide](../scripting-geometry.md#sheets-that-cross). UberTopo's part is pinned with `b74b058`.

## What was built
- **For scripts:** `allowCrossing` and `forbidCrossing` in `source/forgedcc/ts/crossing.ts`, and the option `crossing` of `makeComplex` and `addFace`.
- **Guides:** the new section in the guide to geometry by script, with a clump of grass as its example; the outputs of `ubertopo.complex.validate` in
  [headless.md](../headless.md#looking-inside-a-model-and-checking-an-edit); `set_may_cross` in [plugins.md](../plugins.md#editing-a-complex).
- **For language models:** the topic `crossing` of the MCP server's `guide`, and `script_api` finds `allowCrossing` for "leaves" and "crossing".
- **No C++ was changed.** The renderer needed nothing.

## What pictures show
Crossing cards in one mesh, against the same cards as separate objects, on WARP:

| Picture | Result |
|---|---|
| Even light | the same to the last bit: color, depth and normals |
| Shadowed sun | shape and normals the same. Colors differ at the edges of shadows, in 967 of 11,305 pixels, 29 of them by more than 4 of 255 |
| Bounced light | the same with even light, with as many rays |
| Averaged normals | the same, on cards that were cut and bent |
| Cut view | the same: nothing is filled, the area is 0, and a warning says that it isn't a closed solid |

- **The shadows differ** because the sun's shadow map is fitted to the boxes of the objects, and one box of all cards isn't the boxes of each.
- **`inspect`** draws its outlines round objects, so cards in one mesh have none where they cross in front of each other.

## Known limits
- **The cut view fills six cards of one mesh that are placed as a box,** with area 1 and no warning, though they share no corner and enclose nothing. It did
  so before, also without the permission.
  - *Cause:* `closedPart` in `source/forgedcc/render/cut/closed.cc` joins corners by their positions, and then only leaves out triangles with an open edge.
  - *What a fix takes:* the extractor would tell the cut which faces have the permission and bound no solid, as it tells it which spaces are empty
    (`readSpaces` in `render/extract/complex_facts.cc`). `closedPart` would count those as open. Unmarked meshes with unwelded corners would still be filled,
    which people expect of an imported box.
  - It was left as it is. A test in `tests/node/crossing.test.ts` says what it does today, so a fix will show there.
- **Averaged normals join two sheets that end at the same place,** also without a shared corner.
- **A leaf with its back at the same place isn't averaged,** since four sides meet at each edge between its pieces. A gap of 0.001 helps.
- The picture mixes two sheets that face the same way and lie flat on each other. With a gap of 0.001 the right one is in front, for cards 2 wide that were seen from up to 29 away.

## Tests
- **`tests/node/crossing.test.ts`** (ctest `forgedcc_script_geometry`), 13 tests: the options, keys and ids, refusals with their texts, undo and redo, saving, pieces and
  sides, and all rows of the table above except the exact numbers of the sun's.
- **The guide's example** is run by `tests/node/mcp/reference.ts`, which runs all examples of the topics.
- **A plugin** that makes crossing sheets: `leaves` in `tests/node/plugins/sources.ts`, run by `forgedcc_headless_plugins`.

**Mistakes put in, one at a time:**

| Mistake | Tests that failed |
|---|---|
| `makeComplex` drops `crossing` | 6 |
| `addFace` drops `crossing` | 1 |
| the list of faces is ignored | 4 |
| `expectVersion` is ignored | 1 |
| an empty list goes through | 1 |
| allowing and forbidding are swapped | 5 |
| `changed` is never 0 | 2 |
| the separate cards stand 0.01 aside | 6 |
| only the cards in one mesh have averaged normals | 1 |
| the cached view isn't dropped | none: `topology` notices the new version by itself, and dropping it only frees memory earlier |

## What differs from the plan
- **Taking the permission away is a function of its own,** `forbidCrossing`, and not an argument of `allowCrossing`. A call then says what it does.
- `allowCrossing` and `forbidCrossing` both **refuse an empty list of faces**. Without a list they mean every face, so a filter that found nothing would otherwise be easy to mistake.
- **All tests are script suites.** Nothing needed a C++ test.

## With later UberTopo pins
- **`9ffd9ac`: `make` warns about faces that cross** ([UberTopo#65](https://github.com/joeedh/UberTopo/pull/65)). `makeComplex` gives that in `warnings`, and
  the first test of `crossing.test.ts` checks it.
- **`2fa341d`: the faster check** ([UberTopo#62](https://github.com/joeedh/UberTopo/pull/62)) changed nothing here.
