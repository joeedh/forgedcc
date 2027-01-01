# Bridges and culverts in forgedcc

- **Status:** built and merged on 2027-01-01 ([#189](https://github.com/joeedh/forgedcc/pull/189)). The new permanent test wasn't run on the owner's machine; it passed on CI with clang.
- **This is stage 5** of UberTopo's [plan for bridges and culverts](https://github.com/joeedh/UberTopo/blob/master/docs/plans/2026-12-31-bridges.md). That plan was pressure-tested there.
- **For scripts:** [the guide](../scripting/procedural-bridges.md).

## What was built
- **The pin:** UberTopo `f3586296` ([record](../tasklist/pins/from-2026-12-30.md)). forgedcc's C++ needed no change.
- **The test** `tests/node/bridge.test.ts`, in the ctest `forgedcc_procedural`. `bridge_maker.ts` makes UberTopo's example `bridge_and_culvert` from its text.
- **Pictures:** `tests/node/pictures/bridge.ts`, run by hand.
- **The guide** and the topic `graph_bridges` of the MCP server. It has 8,772 characters of the 10,000 that are allowed.

## What was checked
Throwaway programs looked at the example on an RTX 5050 Laptop GPU.

| Question | Answer |
|---|---|
| Is the tunnel open in a cut view? | Yes. Along the brook it is 0.80 m high in all 517 columns of the picture, with 0.36 to 0.48 m of water below it. Across it is 6.02 m wide. Concrete and earth are filled |
| Do the joints of road, deck and culvert flicker? | No. In 48 views from 1 to 40 m away, no line of pixels changes between two objects more often than it should |
| Does the cut view warn about overlaps? | It lists those that exist: the water reaches into the ground, and deck and culvert go 5 cm into the walls |
| Does a click give the right part? | Yes, for deck, railing, pier, head wall, roof, water, road and abutment. Only the pier has a `rowKey`, `river/1`. `rowsOf` gives nothing for it, as its row comes from a node |
| What does `generatedOverlaps` list? | Six pairs, all meant. With a `tolerance` of 0.06 m the two pairs with the walls are gone |
| Are insides seen? | Not in 72 views around the tile, the bridge and the culvert, but for one whose camera was in the ground |
| How long does a change take? | 131 ms when the brook moves and 66 ms when the road does, and then about 35 ms for a picture of 1800 x 1200. Making the example takes 40 ms, and its first run 164 ms |
| Does the guide's example run as written? | Yes, in 194 ms through the MCP server, after all earlier examples in the same document. Its picture has no warnings |

## What is open
- **Posts and railings have no `rowKey`.** UberTopo's example makes the posts from stations along a line, which have no names.
- **A refused culvert leaves a hole.** Only the culvert's object is `Failed`. The road is still drawn with the open gap.

## For UberTopo
- **Repaired on 2027-01-01** ([UberTopo#114](https://github.com/joeedh/UberTopo/pull/114)): the water now ends 4 mm inside the edge. This is what was found:
- **Water flickered at the edge of a tile.** The ends of `water.body` and `terrain.body` are in one plane there. The water reaches about 10 cm into the ground, so both are drawn in this strip,
  below the bed and beside the banks.
  - **To see it:** draw `bridge_and_culvert` with the camera at (-45, -60, 62) and the target (-41, -45, 55.5).
  - **It isn't new.** It comes from `water.body`, which is older than the bridges. The river in the guide's example has it too.
  - **A repair** could let the water end a few millimetres before the edge, or end at the bed there.
