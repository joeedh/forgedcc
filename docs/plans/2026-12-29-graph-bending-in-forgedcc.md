# Twisting and bending in graphs: forgedcc's part

What was built in forgedcc for stage 4 of UberTopo's plan
[Bending and twisting shapes in a procedural graph](https://github.com/joeedh/UberTopo/blob/master/docs/plans/2026-12-29-graph-bending.md), on 2026-12-29.
How to use it: [the guide](../scripting/procedural-graphs.md#twisting-and-bending-a-shape). UberTopo's part is pinned with `d439a2f`.
[Placed parts that follow](#placed-parts-that-follow), stage 5, came on 2026-12-30 with `5b03991`.

## What was built
- **A test by script,** `tests/node/bent_shapes.test.ts` (ctest `forgedcc_procedural_bent`), about 12 s on each adapter. Its shapes are in `tests/node/bent_maker.ts`:
  - a tower of 8 storeys with windows, twisted by 60 degrees, and a terrace of houses with doors, windows and a roof, bent by 60 degrees
  - both are drawn, their faces picked, their angles changed, undone, saved and loaded
  - what averaged normals hide on a twisted bar and on the terrace
- **Pictures for people:** `tests/node/pictures/bent_shapes.ts`, run by hand.
- **I added a part on twisting and bending to the guide.** Its text on procedural graphs is now a file of its own, because the old file was over 35 KB.
- **For language models:** the topic `graph_bending` of the MCP server's `guide`, with a whole twisted tower as an example.
- **No C++ was changed.**

## What the pictures show
- **The twisted tower** has no gaps in its walls. The floors stayed level and no window was cut apart. With flat shading, each half of a twisted wall is a facet, and one half of a pane can shine white
  in the sun. Averaged normals at 45 degrees remove both, and the edges round the windows stay sharp.
- **Curved terrace:** closed. The houses change color where they should, and doors, windows, glass and the roof are right.
- **Leaning towers, square and flat bars, a corkscrew, a coil, a lamp and a railing** look right. The shadows fit the shapes.
- **The tower has no parapet in the pictures.** The inner side of a parapet isn't drawn, since the back of a wall without thickness never is.

## Smooth shading

| Shape | Folds between neighbouring faces | Limit that works |
|---|---|---|
| Square bar, 0.3 m wide and 1.5 m long, twisted by 180 degrees | 36 degrees, inside each band | 45. At 25 nothing changes |
| Baluster, 5 cm wide, one turn in 70 cm | 26 degrees, by the formula below | 45 |
| Tower, 12 m wide and 24 m high, twisted by 60 degrees | 30 degrees, inside each band | 45 |
| Terrace, bent by 60 degrees in 8 or 12 bands | 7.5 or 5 degrees, between bands | 25, the default |

- **After a twist more bands don't help.** The two triangles of a band meet at about angle × width / length, whatever the number of bands.
- **At 45 degrees** a few faint lines stay along the bands of a twisted shape, because shadows and ambient occlusion use the flat triangles. `inspect` also draws
  short false lines on sides that are seen at a very flat angle.

## Faults found
Neither was fixed here. Both are fixed since.

- **UberTopo: the bottom of a solid block wasn't drawn.** Fixed in [UberTopo#76](https://github.com/joeedh/UberTopo/pull/76), pinned with `5b03991`. `proc.extrude` makes its lowest floor with the front up (`shape/faces/extrude.cc` says so), and
  `proc.body.finish` with `inside` = `solid` leaves it that way. Such faces are now turned round when they are drawn.
  - *To see it before the fix:* finish a block of 0.3 × 0.3 × 0.4 m as solid, place it 1 m up and draw it from below. With `backFaces` = `marked` its bottom was magenta.
  - It showed on parts that hang or are bent over, such as a lamp's head or the end of a coil. `placed_parts.test.ts` draws such a block now.
- **forgedcc's renderer: a faint dark line on a sunlit wall where a floor meets it from inside,** when the sun is at a flat angle to the wall.
  - *To see it:* a straight generated block of 20 × 9 m with two storeys of 3 m and `inside` = `empty`, a sun at (-98, -12, 85) that looks at the origin,
    a camera at (2, -8, 4) that looks at (6, -4.5, 3), and no ambient occlusion. The line is at a height of 3 m. With the sun at (-60, -80, 85) there is none.
  - Bending, ambient occlusion and shadows from the environment don't cause it. It was the bias of the sun's shadow map, fixed on 2026-12-31
    ([cause](../debugging/rendering.md#a-faint-dark-line-on-a-sunlit-wall-where-a-floor-meets-it-from-inside)).

## Tests
- **`bent_shapes.test.ts`:** 6 tests, on WARP and on an RTX 5050.
- **`mcp.test.ts`:** 63 tests on WARP. It runs the guide's example.

**Mistakes put in, one at a time.** Each was found:
- the tower without `bands`: another angle gives other keys, and the picked face is gone
- no undo after the change of angle
- the terrace without its axis
- a limit of 100 degrees for averaged normals, which rounds the corners

## What differs from the plan
- **The frame named `end` is placed where `extent` ends,** which can be before the end of the shape. It lies inside a bar that is longer than that, which is easy to get wrong with a lamp's arm.
- **The default limit of `shadeSmooth` is too low for twisted bars.** It stays at 25 degrees, which suits bends, and the guide names 45 for a twist.

## Placed parts that follow
Stage 5 of UberTopo's plan, on 2026-12-30: the nodes `proc.place.twist` and `proc.place.bend`
([UberTopo's outcome](https://github.com/joeedh/UberTopo/blob/master/docs/plans/2026-12-29-graph-bending/stage-5-places.md)). No C++ of forgedcc was changed.

**What was built**
- **A test by script,** `tests/node/placed_parts.test.ts`, in the ctest `forgedcc_procedural_bent`. It takes about 1 s for the parts, and 2 s more for the first picture.
  - *Twisted tower:* 14 balconies at the floors and 7 lamps between them. *Curved terrace:* 6 lamps, 7 downpipes, and 35 bollards from before the bend to beyond it.
  - *How:* a click on the front, a side and the bottom of each part gives its place and its turn. The test computes both from the angle, and they agree to 1 mm. Clicks on the
    wall beside balconies and lamps show that the wall went to the same place.
  - *Another angle:* the shape and its parts are linked to the same inputs of the graph. One `cdcc.set` moves all of them, and undo brings them back. The parts keep their ids.
  - *Bottom of a solid block:* drawn from below, `backFacePixels` is 0, and the bottom is there.
- **Pictures,** in `tests/node/pictures/bent_shapes.ts`: `balconies`, `street` and `garden`. The head of the lamp in `bars` is the right way up now.
- **The guide** says how parts follow, and its example has a balcony at each floor. The topic `graph_bending` of the MCP server has the same text.

**What the pictures show**
- Balconies at the floors stand on the wall, and their floors are seen from below. Lamps near an upright edge between the floors look right too.
- Lamps, downpipes and bollards follow the terrace, and posts the garden wall. The lamp at the frame `end` stands where the curve ends.
- Under a balcony, the twisted wall leans away from it a little. The gap comes from the wall's shape, so the balcony is not misplaced.

**Good to know**
- **Between two cuts, a part's position moves along a straight line** as the angle changes, like the corners of the shape. It does not follow a circle. Only its turn goes with the height. The first version of the test had this wrong, by 9 mm.
- **To share values, give the graph inputs of its own** (`graph.input`), with the value in `inputs["angle"].default`. No node of a procedural graph only holds a number.

**Mistakes put in, one at a time.** Each was found:
- the parts with an angle of their own, another number of bands, another extent, or no axis (which only the terrace needs)
- the parts not moved at all
- the tower or the terrace with 57 degrees, and their parts with 60
- the block with `inside` = `empty`
- no undo after the change of angle

**What ran,** with clang-cl in RelWithDebInfo:
- `forgedcc_procedural_bent` and the 30 tests `scene_generated_*` pass. `placed_parts.test.ts` ran on WARP and on an RTX 5050.
- `mcp.test.ts` passed twice and failed once. In that run the case "relative paths start at the project" took 3.4 s, and its server ends calls after 3 s. It draws its first picture
  in that time, which took 2.2 s in all in a run that passed. The case after a time limit failed too, as it counts the processes. Other work on the machine is the likely cause.
- The other tests didn't run here.
