# Twisting and bending in graphs: forgedcc's part

What was built in forgedcc for stage 4 of UberTopo's plan
[Bending and twisting shapes in a procedural graph](https://github.com/joeedh/UberTopo/blob/master/docs/plans/2026-12-29-graph-bending.md), on 2026-12-29.
How to use it: [the guide](../scripting/procedural-graphs.md#twisting-and-bending-a-shape). UberTopo's part is pinned with `d439a2f`.

## What was built
- **A test by script,** `tests/node/bent_shapes.test.ts` (ctest `forgedcc_procedural_bent`), about 12 s on each adapter. Its shapes are in `tests/node/bent_maker.ts`:
  - a tower of 8 storeys with windows, twisted by 60 degrees, and a terrace of houses with doors, windows and a roof, bent by 60 degrees
  - both are drawn, their faces picked, their angles changed, undone, saved and loaded
  - what averaged normals hide on a twisted bar and on the terrace
- **Pictures for people:** `tests/node/pictures/bent_shapes.ts`, run by hand.
- **The guide** has a part on twisting and bending. Its text on procedural graphs is now a file of its own, because the old file was over 35 KB.
- **For language models:** the topic `graph_bending` of the MCP server's `guide`, with a whole twisted tower as an example.
- **No C++ was changed.**

## What the pictures show
- **Twisted tower:** closed, with level floors and whole windows. With flat shading, each half of a twisted wall is a facet, and one half of a pane can shine white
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
Neither was fixed here.

- **UberTopo: the bottom of a solid block isn't drawn.** `proc.extrude` makes its lowest floor with the front up (`shape/faces/extrude.cc` says so), and
  `proc.body.finish` with `inside` = `solid` leaves it that way.
  - *To see it:* finish a block of 0.3 × 0.3 × 0.4 m as solid, place it 1 m up and draw it from below. With `backFaces` = `marked` its bottom is magenta.
  - It shows on parts that hang or are bent over, such as a lamp's head or the end of a coil. Turning the part upside down hides it.
- **forgedcc's renderer: a faint dark line on a sunlit wall where a floor meets it from inside,** when the sun is at a flat angle to the wall.
  - *To see it:* a straight generated block of 20 × 9 m with two storeys of 3 m and `inside` = `empty`, a sun at (-98, -12, 85) that looks at the origin,
    a camera at (2, -8, 4) that looks at (6, -4.5, 3), and no ambient occlusion. The line is at a height of 3 m. With the sun at (-60, -80, 85) there is none.
  - Bending, ambient occlusion and shadows from the environment don't cause it. The bias of the sun's shadow map is a likely cause, but this wasn't checked.

## Tests
- **`bent_shapes.test.ts`:** 6 tests, on WARP and on an RTX 5050.
- **`mcp.test.ts`:** 63 tests on WARP. It runs the guide's example.

**Mistakes put in, one at a time.** Each was found:
- the tower without `bands`: another angle gives other keys, and the picked face is gone
- no undo after the change of angle
- the terrace without its axis
- a limit of 100 degrees for averaged normals, which rounds the corners

## What differs from the plan
- **`end` is the frame at the end of `extent`,** not of the shape. It lies inside a bar that is longer than that, which is easy to get wrong with a lamp's arm.
- **The default limit of `shadeSmooth` is too low for twisted bars.** It stays at 25 degrees, which suits bends, and the guide names 45 for a twist.
