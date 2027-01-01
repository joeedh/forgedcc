# Lakes and rivers in procedural graphs

A graph can put water into its ground: lakes up to a level, and rivers along a line. The water is an object of its own, with a level surface, a bed and the material
`water`. UberTopo's guide [Lakes and rivers](https://github.com/joeedh/UberTopo/blob/master/docs/design/procedural-water.md) has all inputs, all errors and what the
water costs. [Procedural graphs from scripts](procedural-graphs.md) says how a script changes a graph and reads what it made.

## Lakes and rivers

**Make the parts in this order.** Each step uses the ground that the one before it gives.
1. **A hollow:** `proc.terrain.basin` digs one with the outline `area`, `depth` metres deep. Leave it out if the ground has a hollow already.
2. **The river's line:** `proc.curve.alignment` takes its corners, in the direction in which the water flows. `proc.ground.descend` then gives it heights that only fall.
   - Set its `lowest` to the level of the lake, and its `width` to that of the river and two distances between samples.
   - The river begins outside the tile and ends in the open water, or outside the tile.
3. **The river's bed:** `proc.terrain.channel` digs it. `width` is that of the water, and `depth` that in its middle.
4. **The lake:** `proc.water.lake` fills the hollow around each row of `places` up to its number in `levels`.
5. **The river's water:** `proc.water.river` takes the lake as `before`, and the line of step 2 as `curve`.
6. **The bodies:** `proc.terrain.body` makes the ground, and `proc.water.body` the water. Give both the ground of step 3.

**Good to know:**
- **Make each river at least as wide as the distance between two samples of the ground,** and preferably twice as wide. With samples 5 m apart a brook of 2 m is an error.
- **Give the graph an output each for ground and water,** and show them in two objects. Then each can be hidden, and the water can have a material of its own.
- **You can't see through water.** It looks best with a dark color, a `roughness` of about 0.05 and a Bump node for small waves.
- **It reaches a few metres into the banks,** so that no gap shows at the shore. `forgedcc.generatedOverlaps` and a cut view show this strip.
- **To keep trees away,** ask `proc.water.at` for the `distance` to the shore, and remove places with `proc.column.compare` and `proc.filter`.
- **A road crosses water on a dam.** `proc.water.cover` gives the ground with the water on top, from which `proc.ground.follow` gives the road its heights. Or it crosses on a [bridge or a culvert](procedural-bridges.md#bridges-and-culverts).
- **forgedcc reports an error if you join two rivers or make a river flow out of a lake.** A lake that runs out over the edge of the tile is also an error. That error names the highest level at which it stays inside.

**Example: a lake 2 m deep, and a river 8 m wide that flows into it.**
```ts
// The names that the bodies give their faces.
const looks = {grass: [[0.2, 0.32, 0.1], 0.9], earth: [[0.3, 0.2, 0.12], 0.95], water: [[0.02, 0.06, 0.08], 0.05]}
for (const [name, [baseColor, roughness]] of Object.entries(looks)) cdcc.run(ctx, 'render.material.new', {name, baseColor, roughness})
// Heights every 2 m: a valley that falls to the east. The tile is 200 m wide, and the samples go 20 m beyond it on each side.
const count = 121
const heights = Float64Array.from({length: count * count}, (_, i) => {
  const [x, y] = [(i % count) * 2 - 120, Math.floor(i / count) * 2 - 120]
  return 20 - 0.02 * x + 0.0008 * y * y
})
const {block} = cdcc.run(ctx, 'ubertopo.heights.new', {name: 'Valley', rows: count, columns: count, values: new Uint8Array(heights.buffer)})
const [ground, water] = ['Ground', 'Water'].map((name) => cdcc.run(ctx, 'ubertopo.generated.new', {name}).object)
const graph = 'graphs["Ground"]'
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
const level = 18
const valley = add('terrain.grid', {spacing: 2, margin: 10}, {heights: block})
const outline = [[-30, -20], [25, -30], [40, 0], [20, 30], [-25, 25]].map(([x, y], i) => ({key: 'corner ' + i, x, y, ring: 0}))
const area = add('profile.make', {}, {corners: outline})
const middle = add('frame.make', {at: [40, 0, 0]})
const basin = add('terrain.basin', {terrain: [valley, 'terrain'], area: [area, 'profile'], frame: [middle, 'frame'], depth: 3, slope: 0.25})
const bends = [[-150, 10, 0], [-60, -10, 60], [30, 0, 0]].map(([x, y, radius], i) => ({key: 'bend ' + i, x, y, radius, transition: 0}))
const line = add('curve.alignment', {}, {points: bends})
const river = add('ground.descend', {terrain: [basin, 'terrain'], curve: [line, 'curve'], width: 12, lowest: level})
const bed = add('terrain.channel', {terrain: [basin, 'terrain'], curve: [river, 'curve'], width: 8, depth: 1})
const places = add('place.points', {}, {points: [{key: 'lake', x: 40, y: 0, direction: 0}]})
const keys = add('attr.get', {items: [places, 'items']}, {name: 'key'})
const levels = add('column.by_text', {keys: [keys, 'values']}, {numbers: [{text: 'lake', number: level}]})
const lake = add('water.lake', {terrain: [bed, 'terrain'], places: [places, 'items'], levels: [levels, 'values']})
const all = add('water.river', {terrain: [bed, 'terrain'], before: [lake, 'water'], curve: [river, 'curve']})
const output = cdcc.addGraphNode(ctx, graph, 'graph.output')
const bodies = {ground: add('terrain.body', {terrain: [bed, 'terrain'], material: 'grass'}), water: add('water.body', {terrain: [bed, 'terrain'], water: [all, 'water']})}
for (const [name, body] of Object.entries(bodies)) {
  const part = add('proto.make.body', {content: [body, 'body']})
  const placed = add('place.set', {prototype: [part, 'prototype'], frame: [add('frame.make', {}), 'frame']})
  const socket = cdcc.addGraphInterface(ctx, graph, 'output', name, 'proc.coll')
  cdcc.addGraphLink(ctx, graph, placed, 'items', output, `#${socket}`)
}
cdcc.set(ctx, 'generated["Water"].graph', cdcc.get(ctx, graph))
cdcc.set(ctx, 'generated["Ground"].output', 'ground')
cdcc.set(ctx, 'generated["Water"].output', 'water')
const states = forgedcc.updateGenerated(ctx).map(({name, state, error}) => [name, state, error])
return {ground, water, states, level: `${graph}.nodes[#${levels}].params.numbers[0].number`}
```
Both objects are `Ready`, and it returns the path of the lake's level. The river's `lowest` is the same number in `proc.ground.descend`, so change both together. In a larger
graph, one input of a group can give both.

`tests/node/lake_maker.ts` makes a larger tile with an island, a road on a dam and trees, and `tests/node/pictures/lake.ts` draws it. <!-- not in the guide tool -->
