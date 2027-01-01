# Bridges and culverts in procedural graphs

A road in a graph can cross a river on a beam bridge, and a brook on a culvert: a dam with a tunnel for the water. UberTopo's guides have all inputs, errors and limits:
[gaps in a road](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-road-gaps.md),
[bridges](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-bridges.md) and
[culverts](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-culverts.md).
[Lakes and rivers](procedural-water.md) makes the water, and [Procedural graphs from scripts](procedural-graphs.md) says how a script changes a graph.

## Bridges and culverts

**Make the parts in this order:**
1. **Water:** before any other step, dig all river beds and add all rivers. The first `proc.water.river` gets the key `river`, the next ones `river B` and `river C`.
2. **The road's line:** `proc.ground.follow` on the ground from before the beds were dug.
3. **Gaps:** `proc.water.crossings` gives a table with a row for each stretch over water. `proc.curve.raise` lifts the line to the `height` of each row.
   - `room` is how far the road is above the water. A bridge needs the free room plus the deck's `thickness`, and a culvert the free height plus 0.7 m.
   - **For a bridge and a culvert do this twice:** first with the bridge's `room` for its row, then along the raised line for all rows, as in the example.
4. **The road:** `proc.corridor.fit` with the table as `gaps`, then `proc.corridor.place`.
5. **A bridge:** `proc.corridor.deck`, `proc.corridor.supports` for the places of the piers, and `proc.corridor.edge` for the lines of the railings. Give each the `gap`.
6. **A culvert:** `proc.corridor.culvert` with its rows, and the height of each roof: `level` of the row plus the free height.

**Good to know:**
- **After a change** of a stream or the road, gaps, heights, deck and tunnel follow. Nothing connects `room` with the free height or `thickness`, so change them together.
- **If a culvert is refused** as too wide, let the brook cross at a right angle, or build a bridge.
- **`forgedcc.generatedOverlaps` lists parts that are meant to overlap:** deck and culvert go 5 cm into the walls, piers into deck, water and ground. A `tolerance` of 0.06 hides the first two.
- **For a cut view or to hide parts,** show each output in an object of its own. In one object, water and earth look alike where they are cut.

**The example below builds a road that crosses a river and a brook.**
```ts
// The names that the bodies give their faces.
const looks = {meadow: [0.2, 0.32, 0.1], soil: [0.3, 0.2, 0.12], stream: [0.02, 0.06, 0.08], asphalt: [0.06, 0.06, 0.065], concrete: [0.5, 0.49, 0.46], railing: [0.5, 0.52, 0.54]}
for (const [name, baseColor] of Object.entries(looks)) cdcc.run(ctx, 'render.material.new', {name, baseColor, roughness: name === 'stream' ? 0.05 : 0.9})
// Heights every 2 m, which fall to the south. The tile is 160 by 80 m, and the samples go 8 m beyond it on each side.
const [rows, columns] = [49, 89]
const heights = Float64Array.from({length: rows * columns}, (_, i) => 20 + 0.01 * (Math.floor(i / columns) * 2 - 48))
const {block} = cdcc.run(ctx, 'ubertopo.heights.new', {name: 'Plain', rows, columns, values: new Uint8Array(heights.buffer)})
const {object} = cdcc.run(ctx, 'ubertopo.generated.new', {name: 'Crossings'})
const graph = 'graphs["Crossings"]'
// Adds a node. An input is a value, or [node, output] for a link.
const add = (type, inputs, params = {}) => {
  const node = cdcc.addGraphNode(ctx, graph, 'proc.' + type)
  for (const [name, value] of Object.entries(params)) cdcc.set(ctx, `${graph}.nodes[#${node}].params.${name}`, value)
  for (const [name, value] of Object.entries(inputs)) {
    if (Array.isArray(value) && typeof value[1] === 'string') cdcc.addGraphLink(ctx, graph, value[0], value[1], node, name)
    else cdcc.set(ctx, `${graph}.nodes[#${node}].inputs.${name}`, value)
  }
  return node
}
const line = (...points) => add('curve.alignment', {}, {points: points.map(([x, y], i) => ({key: 'point ' + i, x, y, radius: 0, transition: 0}))})
const column = (items, name) => [add('attr.get', {items}, {name}), 'values']
const plus = (a, number, op = 'add') => [add('column.math', {a, number}, {op}), 'values']
// The beds and the water of a river, 10 m wide, and a brook of 4 m. The river is added first, so its key is `river`.
const plain = [add('terrain.grid', {spacing: 2, margin: 4}, {heights: block}), 'terrain']
const brookLine = line([45, 60], [45, -60])
const streams = [[line([-30, 60], [-30, -60]), 10, 1.2], [brookLine, 4, 0.7]].map(([at, width, depth]) =>
  ({width, depth, curve: [add('ground.descend', {terrain: plain, curve: [at, 'curve'], width: width + 4}), 'curve']}))
let [dug, water] = [plain]
for (const {curve, width, depth} of streams) dug = [add('terrain.channel', {terrain: dug, curve, width, depth}), 'terrain']
for (const {curve} of streams) water = [add('water.river', {terrain: dug, curve, ...(water && {before: water})}), 'water']
// The road's line on the ground from before, and two lanes.
let curve = [add('ground.follow', {terrain: plain, curve: [line([-120, 0], [120, 0]), 'curve']}), 'curve']
let lanes
for (const side of ['left', 'right']) {
  lanes = [add('road.lane', {key: side, crossfall: -0.02, class: 'lane', material: 'asphalt', ...(lanes && {before: lanes})}, {side, widths: [{key: '0', distance: 0, width: 4}]}), 'lanes']
}
// Lifts the line over the rows of a table, and splits a table into the river's row and the others.
const raise = (spans) => [add('curve.raise', {curve, spans, heights: column(spans, 'height')}), 'curve']
const split = (items) => add('filter', {items, flags: [add('column.is', {a: column(items, 'key'), text: 'river'}), 'flags']})
// First the bridge: 2 m of room and a deck of 0.8 m. Then all gaps, along the line that the bridge has raised.
curve = raise([split([add('water.crossings', {terrain: dug, water, curve, lanes, room: 2.8}), 'items']), 'match'])
const gaps = [add('water.crossings', {terrain: dug, water, curve, lanes, room: 1.5, margin: 0.5}), 'items']
curve = raise(gaps)
const corridor = [add('corridor.fit', {terrain: dug, curve, lanes, gaps, material: 'meadow', wall_material: 'concrete'}), 'corridor']
const ground = [add('terrain.body', {terrain: dug, material: 'meadow', earth: 'soil'}), 'body']
// The tunnel's roof is 0.8 m above the water.
const brook = [split(gaps), 'rest']
const tunnel = add('corridor.culvert', {corridor, gaps: brook, roofs: plus(column(brook, 'level'), 0.8)})
const deck = add('corridor.deck', {corridor, gap: 'river'})
// A pier is a box of 8 m across the road and 6 m high. It hangs from the top that the table asks for, so its foot is deep in the ground.
const sweep = (corners, along, material) => add('sweep', {curve: along, material,
  section: [add('section.make', {closed: true}, {corners: corners.map(([x, y], i) => ({key: 'corner ' + i, x, y, class: ''}))}), 'section']})
const across = [add('curve.polyline', {}, {points: [-4, 4].map((y) => ({key: 'at ' + y, x: 0, y, z: 0}))}), 'curve']
const pier = sweep([[-0.5, 0], [0.5, 0], [0.5, 6], [-0.5, 6]], across, 'concrete')
const stands = [add('corridor.supports', {corridor, terrain: dug, gap: 'river', most_span: 10}), 'items']
const zero = plus(column(stands, 'height'), 0, 'mul')
const down = [add('column.vec3', {x: zero, y: zero, z: plus(column(stands, 'height'), -6)}), 'values']
const hung = [add('place.turn', {items: stands, each: [add('column.frame', {at: down}), 'values']}), 'items']
// The outputs, which the object shows together.
const output = cdcc.addGraphNode(ctx, graph, 'graph.output')
const show = (name, items) => cdcc.addGraphLink(ctx, graph, items[0], items[1], output, `#${cdcc.addGraphInterface(ctx, graph, 'output', name, 'proc.coll')}`)
const part = (body) => [add('proto.make.body', {content: body}), 'prototype']
const solid = (shape) => part([add('body.finish', {shape: [shape, 'shape'], inside: 'solid'}), 'body'])
const once = (prototype) => [add('place.set', {prototype, frame: [add('frame.make', {}), 'frame']}), 'items']
show('ground', once(part([add('corridor.place', {ground, corridor}), 'body'])))
show('water', once(part([add('water.body', {terrain: dug, water, material: 'stream'}), 'body'])))
show('culvert', once(solid(tunnel)))
show('deck', once(solid(deck)))
show('piers', [add('place.at', {frames: hung, prototype: solid(pier)}), 'items'])
// Railings 1 m above the deck's raised edges, with a post every 2 m.
const post = solid(add('revolve', {section: [add('section.make', {closed: false}, {corners: [[0, 0], [0.03, 0], [0.03, 1], [0, 1]].map(([x, y], i) => ({key: 'corner ' + i, x, y, class: ''}))}), 'section'], segments: 8, material: 'railing'}))
for (const side of ['left', 'right']) {
  const edge = (height) => [add('corridor.edge', {corridor, gap: 'river', height}, {side}), 'curve']
  show(side + ' bar', once(solid(sweep([[-0.04, 0], [0.04, 0], [0.04, 0.08], [-0.04, 0.08]], edge(1.3), 'railing'))))
  const places = [add('curve.stations', {curve: edge(0.3), spacing: 2, anchor: 0.25}, {spread: 'exact'}), 'items']
  show(side + ' posts', [add('place.at', {frames: places, prototype: post}), 'items'])
}
const [{state, error}] = forgedcc.updateGenerated(ctx)
return {object, state, error, brook: `${graph}.nodes[#${brookLine}].params.points`}
```
It returns the state `Ready`, and the path of the brook's line. To move the brook, set `x` of both points.

## Clicks, cut views and times

These were seen with UberTopo's example `bridge_and_culvert`, which has a tile of 180 x 90 m with an object for each output.

- **A click** gives the `class` of the face: `top`, `edge`, `side` and `bottom` on a deck, `abutment` on the walls beside it, and `top`, `slope`, `head wall` and `roof` on a culvert.
  A pier has the `rowKey` `river/1`. Deck, culvert and railings have none, and `rowsOf` finds nothing for a pier, because its row comes from a node and not from a list.
- **A cut view along the brook** (`cutAt('right', x)`) shows the tunnel open, with the water below it, and concrete and earth filled. The yellow strip under the water is where it reaches into the ground.
- The joints between the road, the deck and the culvert don't flicker when viewed.
- **At the edge of the tile** a strip of 10 cm beside and below the water flickers, because the ends of water and ground are in one plane there. Hide the edge from the camera.
- **A change takes** about 130 ms when the brook moves and 65 ms when the road does, without the picture.
- **When a culvert is refused,** only its object is `Failed`. The ground is still drawn, with an open gap in the road.

`tests/node/bridge_maker.ts` makes that example in a document, and `tests/node/pictures/bridge.ts` draws it.
