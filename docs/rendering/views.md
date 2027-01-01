# Views, sheets, hiding and cutting

How to choose what a picture shows: a named view, several views in one picture, some of the objects, or the scene cut open.
What a render can be asked for in general, its settings and its result are in [Rendering from a script](../rendering.md).

## Views
`settings.view` names an orthographic view that frames the scene. z is up and the front of the scene faces −y.
- `front` looks along +y, `back` along −y, `left` along +x and `right` along −x, all with +z up.
- `top` looks down with +y up in the picture, and `bottom` looks up with −y up, so +x is to the right in both.
- `iso` looks from (1, −1, 1), the front, right and above, with +z up.
- The framing fits the corners of the scene's bounds to the picture, so the larger side of the scene fills it but for a
  5% margin. In the six straight views (`scene_views`), the outline of a box-shaped scene lies within 2 pixels of that
  margin.
- A view uses the settings' camera, even with `cameraFrom` "auto" and a camera in the scene. With `cameraFrom` "scene",
  or with `frameAll` false (which `lookFrom` and `useCameraOf` set), it is an error.
- `frameOn` frames one object, with a named view or with `frameAll`. Its bounds take the place of the scene's.
- Hidden objects (below) aren't framed.

## The same view again
`settings.useCameraOf(result)` copies the camera and its EV100 from a result, sets `cameraFrom` to "settings" and
`frameAll` to false. A render with it draws byte for byte the same pixels as the render it came from, whether that
camera was framed, set by `lookFrom`, or the scene's.
- It also keeps the camera's exact frame, which scripts don't see. Working the frame out again from the eye, target
  and up can differ in its last bits, and then so can pixels. The exact frame is used while `eye`, `target` and `up`
  are still the values it set; change any of them and the camera is worked out from them again.
- The EV100 is copied because the scene camera's isn't read once `cameraFrom` is "settings".
- It fails, and changes nothing, for a result whose render failed.

## Sheets
`forgedcc::renderSheet(host, settings, views)` draws several named views into one picture: `views` is a list such as
`"front, top, right, iso"`. From TypeScript it is `fd.renderSheet(host, s, views)`.
- Each view is a tile of `width` × `height`. Up to 3 views make one row; more make a grid of ⌈√n⌉ columns, filled by
  rows. A place that is left over has the color of the background, and no ids or depth.
- The result's pixels and files cover the whole sheet. `idAt`, `depthAt`, `positionAt` and the others take sheet
  pixels; `positionAt` uses the camera of the tile the pixel is in, and `tileAt(x, y)` names that view.
- A sheet has several cameras, so the result's camera fields stay at their defaults, and `useCameraOf` refuses it:
  "This result is a sheet of 4 views. Render one view to use its camera."
- Each tile is a render of its own. Its counts and times are summed in the result. With bounced light, each tile gathers its
  own light.

## Hiding
- `settings.hide(object)` leaves an object out of this render: the picture, the ids, the framing and the shadows.
  `isolate(object)` draws only the objects isolated, and `showAll()` clears both lists. Name an object as
  `coredcc::sceneObjects` and `objectOf` write it.
- **An object whose geometry can't be read** is left out of every render, with a warning that names it and says why, until it
  is changed. It may be hidden or isolated like any other; `frameOn` refuses it, as there is nothing to frame.
- A hidden object stays in the document and in the renderer's memory, so drawing it again uploads nothing.
- Naming something that isn't an object in the scene is an error that names it.
- `fd.drawnObjects(host)` lists the objects a render of the whole scene would draw, without drawing: read `ids()` and
  `objectOf(id)` of its result. Lights, empty groups and hidden objects aren't in it.

## Cutting
A plane cuts the scene for one render, to look inside it. What is on one side is left out, and closed solids show a filled
face where they are cut. The document doesn't change.
- **`settings.cutAt("front", 0.5)`** leaves out what is in front of y = 0.5 and turns the cut on. The view `front` then
  looks straight at the cut. `side` is `front`, `back`, `left`, `right`, `top` or `bottom`.
- **Any other plane:** set `cut.on`, `cut.point` and `cut.normal`. The side the normal points to is left out. It needn't be
  unit length.
- **Colors** are linear, from 0 to 1, and matte. With `cut.colorFrom` "object" each cut face has its object's base color. A
  material made by a shading network gives its own base color field, not the network's color.
- **What the result says:**
  - `isCut(x, y)`: whether the pixel shows a cut face. The cut turns the ids on for this.
  - `cutAreas()`: one line for each object the plane cuts, its whole area in scene units squared and the object, as
    `0.36 @block(…) : coredcc.Object`. The area is 0 for one that isn't filled.
  - `overlaps()`: one line for each two objects whose cut faces overlap, as `0.105 <object> and <object>`.
  - `cutAreaCount` and `overlapCount`: how many there are. With `cut.most` above 0 each list has at most that many lines, for
    the largest areas, the largest first. In a scene of thousands of objects that saves making the texts.
  - `idAt` and `objectOf` give a cut face its object. Where two overlap they give the one first in the id table. `faceAt`
    gives "" on a cut face, which is no face of the model.
  - `compareRenders` counts a pixel as changed when only one of the two renders shows a cut face there.
- **Many copies in one object** ([surfaces.md](surfaces.md#many-copies-in-one-object)) are cut one by one, like objects of their own:
  - `cutAreas()` has one line for the object, with the area of its own mesh and its cut copies together. What several of them fill counts once.
  - `overlaps()` counts copies with their object too, and each part of the plane once for two objects. When copies of one object overlap, the
    line names it twice, as `0.2 <object> and <object>`. That line's area is the part of the cut that two or more of the copies fill.
  - Where copies overlap, `instanceAt` gives the one that comes first in the object's list. It stays the same one when the plane moves or
    when other copies come and go.
  - The wires of a generated power line are fastened to it, and so are its insulators. What such a copy shares with its own object or with another
    copy of it isn't an overlap. So two wires of one power line that cross aren't reported. A wire that goes through another object is.
  - With `cut.colorFrom` "object" a copy's cut face has the base color that covers most of that copy's mesh.
  - At most 20,480 copies are cut in a picture. There is also a limit of 8 million triangles for what the cut leaves of them; copies that are cut
    alike count once. The first copies in the objects' lists are cut. The rest of those in the plane are missing in the picture, and a warning says
    how many. An object with missing copies has no line in `cutAreas()`, and its overlaps can be too small. The copies next to the plane are still
    drawn.
- **The camera stays.** Framing, `cameraTarget` and AO's automatic radius are those of the whole scene, so pictures at
  several places of the plane match.
- **Shadows:** the part left out casts none. Light falls into the opened solid, and cut faces block it.
- **Lines:** outlines go round a cut face. Cavity doesn't reach its edges, since it stays within one id.
- **Touching parts** have one color with `colorFrom` "settings", so without outlines you can't tell them apart on the cut.
  Use outlines, or `colorFrom` "object".
- **A mesh of open sheets,** such as leaves, isn't filled, also where the sheets [cross](../scripting-geometry.md#sheets-that-cross).
  - Known limit: edges at the same place count as joined, though the sheets share no corner. So six separate cards of one mesh that are placed as a box
    are filled like a solid, without a warning. A gap of 0.001, or an object for each card, prevents that.
- **Sheets** cut every tile by the same plane. Hidden objects aren't cut.
- **The values are checked with the cut off too.** A bad one is refused with its name, as "cut.normal is (0, 0, 0): give the
  direction to the side to leave out, as (0, -1, 0). It needn't be unit length."

**Rooms that stay open.** A space marked `EMPTY` stays open and one marked `SOLID` is filled. A space without a mark is judged
by its faces.
- **For a [generated object](../scripting/procedural-graphs.md#generated-objects)** the graph says which spaces are rooms, so there is nothing to mark. A cut
  that goes only through its rooms and through walls without thickness fills nothing, and gives no
  warning. An open sheet that the plane cuts in a closed ring, such as a parapet, still gives the warning that it isn't a closed solid.
- **Where a solid and an empty space cross,** the solid is filled. Join or subtract such solids first: where a room only
  crosses a solid, the room can be filled although it is marked.
- **A missing wall** gives a warning, as "A wall of 'House' is missing where it is cut", since a room can then be filled.
- **Mark a space by a point in it,** in world coordinates:
  `ubertopo.complex.setOccupancyAt(object='scene.objects["House"]' point=(2.0, 2.0, 2.0) value='EMPTY')`.
  - It answers with `face` and `side`, a face on the space's border and the side of it that the space is on, so a script
    can read the mark back with that face's `occupancyFront` or `occupancyBack`.
  - It refuses a point outside, one on a face or too near one to tell, and one that more than one space claims, each with
    its own message and with nothing changed.
  - It is one undo step, and `UNKNOWN` takes a mark back. The marks are saved with the document, and stay when the model
    is edited. The outside can't be marked.
- **Or by a face on its border:** `ubertopo.complex.setOccupancy(face='<face>' side='BACK' value='EMPTY')`, with the face as
  `faceAt` gives it. `FRONT` is the side the face's normal points to. This takes care with a room that is filled: its faces
  point away from it, so from inside the room you look through them and `faceAt` gives another room's face. Look from inside
  the wall in front of the room, with `lookFrom`; the room is then at the face's `BACK`.
- **Check with another cut** through the room: its area in `cutAreas()` is smaller.

**What to keep in mind**
- **No overlap in the picture doesn't mean there is none.** A cut shows one only where the plane passes through it.
- **A mesh must be closed to be filled.** One missing triangle leaves the solid unfilled. The warning comes only when nothing
  else of the object is filled, or when its spaces are marked.
- forgedcc may **fill a room inside thick walls** as if it were solid. Mark the room as empty to prevent that, as "Rooms that stay open" below describes.
- **Parts that only touch** aren't reported. An overlap must be wider than the error of 32-bit positions.
- The tests found 3 pixels in about 158,000, along the corners of overlaps, that show a quarter of what is behind them.

**The warnings** name up to 3 objects each and count the rest:
- "'Lid' isn't a closed solid, so its cut face isn't filled. Set backFaces to "marked" to see its inside."
- "The cut leaves nothing out: the plane doesn't reach the scene." or "The cut leaves nothing to draw: the whole scene is on
  the side that cut.normal points to." Both say how far to move the plane.
- "The cut goes through 21000 copies, and at most 20480 can be cut. So 520 copies of 'Forest' in its plane are left out of the picture, and the
  cut areas don't list that object. Move the cut so that it goes through fewer copies, or hide some objects."
- "The cut goes through 15000 copies. What it leaves of the first 11138 has 8 million triangles, about the most that a cut can have. So 3862 copies
  of 'Forest' in its plane are left out of the picture, …"
- "The cut's outline of 'Lid' crosses itself, so its cut face isn't filled. Move the cut a little."
- "The cut faces of 'Lid' and 'Pin' couldn't be compared with those they meet. So overlaps may be missing, areas count what copies share more
  than once, and the faces' colors may be mixed. Move the cut a little, or hide some of the objects or copies that lie in nearly one spot."
  This comes when outlines cross each other more than about half a million times: about 700 boxes, each moved by 1 mm. Boxes in a row, a grid or a
  diagonal, and 16,000 that lie 4 deep, stay far below or under it.
