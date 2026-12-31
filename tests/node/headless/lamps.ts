/** A graph with tables, as a script. */

/** Makes a block "Lamps" of poles with an arm that turns. The graph has lists of places, turns and poses. Returns the lists' paths. */
export const MAKE_LAMPS = `
  const {graph} = cdcc.run(ctx, 'ubertopo.generated.new', {name: 'Lamps'})
  const path = 'graphs["Lamps"]'
  const add = (op, values, links = {}) => {
    const node = cdcc.addGraphNode(ctx, path, 'proc.' + op)
    for (const [name, value] of Object.entries(values)) cdcc.set(ctx, path + '.nodes[#' + node + '].' + name, value)
    for (const [name, [from, socket]] of Object.entries(links)) cdcc.addGraphLink(ctx, path, from, socket, node, name)
    return node
  }
  const outline = add('section.make', {'inputs.closed': false, 'params.corners': [{key: 'foot', x: 0, y: 0, class: ''},
    {key: 'edge', x: 0.1, y: 0, class: ''}, {key: 'top', x: 0.1, y: 2, class: ''}, {key: 'middle', x: 0, y: 2, class: ''}]})
  const shape = add('revolve', {'inputs.material': 'steel'}, {section: [outline, 'section']})
  const body = add('body.finish', {'inputs.inside': 'solid'}, {shape: [shape, 'shape']})
  const pole = add('proto.make.body', {'params.connectors': [{name: 'top', kind: '', at: [0, 0, 2], x: [1, 0, 0], z: [0, 1, 0]},
    {name: 'foot', kind: '', at: [0, 0, 0], x: [1, 0, 0], z: [0, -1, 0]}]}, {content: [body, 'body']})
  const frame = add('frame.make', {})
  const poles = add('place.set', {'inputs.key': 1}, {prototype: [pole, 'prototype'], frame: [frame, 'frame']})
  const tops = add('place.connectors', {'inputs.name': 'top'}, {items: [poles, 'items']})
  const loose = add('place.at', {}, {frames: [tops, 'items'], prototype: [pole, 'prototype']})
  const arms = add('place.joint', {'inputs.connector': 'foot', 'inputs.parent_connector': 'top', 'inputs.least': -90, 'inputs.most': 90,
    'inputs.name': 'turn'}, {items: [loose, 'items'], parents: [poles, 'items']})
  const one = add('assembly.add', {'inputs.name': 'poles'}, {items: [poles, 'items']})
  const lamp = add('assembly.add', {'inputs.name': 'arms'}, {before: [one, 'parts'], items: [arms, 'items']})
  const places = add('place.points', {'params.points': [{key: 'west', x: 0, y: 0, direction: 0}, {key: 'east', x: 6, y: 0, direction: 90}]})
  const keys = add('attr.get', {'params.name': 'key'}, {items: [places, 'items']})
  const turns = add('column.by_text', {'params.numbers': [{text: 'west', number: 0}, {text: 'east', number: 60}]}, {keys: [keys, 'values']})
  const turned = add('attr.set', {'params.name': 'turn'}, {items: [places, 'items'], values: [turns, 'values']})
  const all = add('assembly.place', {'params.poses': [{joint: 'turn', column: '', times: 1, plus: 0}]},
    {parts: [lamp, 'parts'], frames: [turned, 'items']})
  const output = cdcc.addGraphNode(ctx, path, 'graph.output')
  cdcc.addGraphLink(ctx, path, all, 'parts', output, '#' + cdcc.addGraphInterface(ctx, path, 'output', 'lamps', 'proc.assembly'))
  cdcc.set(ctx, 'generated["Lamps"].output', 'lamps')
  cdcc.run(ctx, 'render.material.new', {name: 'steel'})
  return {points: path + '.nodes[#' + places + '].params.points', turns: path + '.nodes[#' + turns + '].params.numbers', poses: path + '.nodes[#' + all + '].params.poses'}`
