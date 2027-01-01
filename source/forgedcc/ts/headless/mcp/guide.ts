/**
 * The tool `guide`: how to work with forgedcc, for a model that has never seen it. Its texts are sections of
 * docs/headless.md, docs/headless/methods.md, docs/scripting-geometry.md, docs/scripting/procedural-graphs.md,
 * docs/scripting/procedural-water.md, docs/scripting/procedural-bridges.md, docs/plugins.md and docs/plugins/graph-nodes.md,
 * which are bundled with the server.
 */
/// <reference path="../markdown.d.ts" />
import {posix} from 'node:path'

import geometryGuide from '../../../../../docs/scripting-geometry.md'
import headlessGuide from '../../../../../docs/headless.md'
import methodsGuide from '../../../../../docs/headless/methods.md'
import pluginGuide from '../../../../../docs/plugins.md'
import pluginNodeGuide from '../../../../../docs/plugins/graph-nodes.md'
import bridgeGuide from '../../../../../docs/scripting/procedural-bridges.md'
import graphGuide from '../../../../../docs/scripting/procedural-graphs.md'
import waterGuide from '../../../../../docs/scripting/procedural-water.md'

import {methodTable} from '../methods/index.ts'
import {renderToFile} from '../methods/render.ts'
import {styleOf, type MethodName} from '../style.ts'
import {sectionsOf, textOfSection, type Section} from './guide_text.ts'

const {name} = styleOf('mcp')

const documents = {
  'headless.md': sectionsOf(headlessGuide),
  'headless/methods.md': sectionsOf(methodsGuide),
  'scripting-geometry.md': sectionsOf(geometryGuide),
  'scripting/procedural-graphs.md': sectionsOf(graphGuide),
  'scripting/procedural-water.md': sectionsOf(waterGuide),
  'scripting/procedural-bridges.md': sectionsOf(bridgeGuide),
  'plugins.md': sectionsOf(pluginGuide),
  'plugins/graph-nodes.md': sectionsOf(pluginNodeGuide),
}
type DocumentName = keyof typeof documents

interface Topic {
  title: string
  /** One line about it, for the list of topics. */
  about: string
  /** What the documents don't say, because it holds only for the tools. */
  note?: string
  from: DocumentName
  /** The anchors of its sections. One in another document than `from` has that document's name before the #. */
  sections: string[]
}

const topics: Record<string, Topic> = {
  scripts: {
    title: 'Scripts',
    about: `what ${name('script.run')} gives a script and takes back, what doesn't work in one, and two examples`,
    note: '`script_api` finds the functions of `cdcc` and `forgedcc`, with their parameters.',
    from: 'headless.md',
    sections: ['scripts'],
  },
  geometry: {
    title: 'Geometry in scripts',
    about: 'making a mesh from numbers, reading faces, edges and vertices, extruding, cutting holes, and an example',
    note: "Functions without a prefix are forgedcc's: `makeComplex` is `forgedcc.makeComplex` in a script. `script_api` gives the parameters of each. The whole script is one undo step, also where a function is said to be one.",
    from: 'scripting-geometry.md',
    sections: ['keys', 'making-a-complex', 'reading', 'editing', 'an-example'],
  },
  bending: {
    title: 'Bending, twisting and smoothing',
    about: 'bending, twisting, curving or smoothing a mesh that exists (for a shape in a graph: graph_bending): the order of the steps, how many bands, two examples, smooth shading, and the same in C++',
    note: 'The functions are forgedcc\'s: `cutBands` is `forgedcc.cutBands` in a script. The whole script is one undo step.',
    from: 'scripting-geometry.md',
    sections: ['bending-twisting-and-smoothing', 'plugins.md#bending-in-a-plugin'],
  },
  crossing: {
    title: 'Sheets that cross',
    about: 'leaves, grass and cloth, whose faces may cross each other: how to allow it, when not to, leaves seen from both sides, and a clump of grass as an example',
    note: 'The functions are forgedcc\'s: `allowCrossing` is `forgedcc.allowCrossing` in a script.',
    from: 'scripting-geometry.md',
    sections: ['sheets-that-cross'],
  },
  procedural: {
    title: 'Procedural graphs',
    about: 'buildings, ground, woods and other objects that a graph makes: changing its values and tables, reading its faces, finding parts that stand in each other, and its errors',
    note: `Without a script, \`${name('path.set')}\` writes a value of a graph and \`${name('command.run')}\` runs the \`core.list\` commands. \`${name('document.summary')}\` lists the graphs and what they made.`,
    from: 'scripting/procedural-graphs.md',
    sections: ['generated-objects'],
  },
  graph_bending: {
    title: 'Twisting and bending in a graph',
    about: 'the nodes shape.twist and shape.bend, and place.twist and place.bend for the parts on them: twisted towers and bars, curved terraces, leaning towers, lamp arms, balconies, how many bands, smooth shading, and a whole graph as an example',
    note: "The functions without a prefix are forgedcc's: `shadeSmooth` is `forgedcc.shadeSmooth` in a script.",
    from: 'scripting/procedural-graphs.md',
    sections: ['twisting-and-bending-a-shape'],
  },
  graph_barriers: {
    title: 'Barriers that follow a bend',
    about: 'the node curve.chords, with which sweep follows the line of a road: crash barriers, curbs, handrails and pipes along bends and hills, their posts, how fine the pieces are, and a whole graph as an example',
    note: "The functions without a prefix are forgedcc's: `shadeSmooth` is `forgedcc.shadeSmooth` in a script.",
    from: 'scripting/procedural-graphs.md',
    sections: ['a-barrier-that-follows-a-bend'],
  },
  graph_houses: {
    title: 'Houses with their own outline and a pitched roof',
    about: 'the nodes profile.pick, profile.inset and roof.pitched: houses in the shape of an L, a T or with a courtyard, gable and hip roofs, a floor that is set back, houses with different outlines in one table, and a whole graph as an example',
    from: 'scripting/procedural-graphs.md',
    sections: ['houses-with-their-own-outline-and-a-pitched-roof'],
  },
  graph_water: {
    title: 'Lakes and rivers in a graph',
    about: 'the nodes water.lake, water.river and water.body, and terrain.basin, ground.descend and terrain.channel for the ground below them: the order of the steps, roads and trees near water, and a whole graph as an example',
    from: 'scripting/procedural-water.md',
    sections: ['lakes-and-rivers'],
  },
  graph_bridges: {
    title: 'Bridges and culverts in a graph',
    about: 'the nodes water.crossings, curve.raise, corridor.deck, corridor.supports, corridor.edge and corridor.culvert: a road over a river on a bridge with piers and railings, and over a brook that flows through a tunnel, with a whole graph as an example',
    from: 'scripting/procedural-bridges.md',
    sections: ['bridges-and-culverts'],
  },
  values: {
    title: 'Paths and values',
    about: 'paths to values in the document, and how objects, bytes, enums and large numbers are written',
    from: 'headless/methods.md',
    sections: ['paths', 'values'],
  },
  documents: {
    title: 'Documents, commands and undo',
    about: 'opening, saving and listing a document, finding and running commands, and what one undo step is',
    from: 'headless/methods.md',
    sections: ['documents', 'commands', 'undo'],
  },
  pictures: {
    title: 'Pictures',
    about: 'rendering, cutting a model open, finding overlaps, showing single objects, and comparing before and after an edit',
    note: `Two tools take the parameters below. \`${name('render')}\` shows the pictures, which come after the text of its result, and has no \`path\`. \`${renderToFile}\` writes them to \`path\`.`,
    from: 'headless.md',
    sections: ['headless/methods.md#pictures', 'looking-inside-a-model-and-checking-an-edit'],
  },
  light: {
    title: 'Light and materials',
    about: 'daylight with an example, light in rooms, exposure, and materials',
    from: 'headless.md',
    sections: ['light-and-materials'],
  },
  errors: {
    title: 'Errors',
    about: "what the status of an error means, and what is left after forgedcc's process ended",
    from: 'headless/methods.md',
    sections: ['refused-requests', 'when-forgedccs-process-ends'],
  },
  plugins: {
    title: 'C++ plugins',
    about: `adding a command or a graph node in C++ when none of forgedcc's and no script function does what you need: a whole command as an example, ${name('plugin.load')}, and what a plugin must not do`,
    note: 'Read the topic "operators" as well before you write a command that edits a mesh, and "cpp_nodes" before you write a node for graphs. "cpp_errors" helps with what the compiler says, and after a crash.',
    from: 'plugins.md',
    sections: ['when-to-write-one', 'a-whole-plugin', 'loading-running-and-replacing', 'what-a-plugin-must-not-do'],
  },
  cpp_errors: {
    title: 'When a C++ plugin does not compile, or crashes',
    about: "how to read the compiler's errors, common ones and their causes, and what is lost and what stays after a crash",
    from: 'plugins.md',
    sections: ['reading-the-compilers-errors', 'when-a-plugin-crashes'],
  },
  operators: {
    title: 'Operators in C++',
    about: 'reading and changing a mesh in a plugin, ids and undo, checking the result, and an example that only measures',
    from: 'plugins.md',
    sections: ['editing-a-complex', 'a-command-that-changes-nothing'],
  },
  cpp_nodes: {
    title: 'Nodes for graphs in C++',
    about: 'a node of your own for procedural graphs: when to write one, a whole plugin as an example, a script that shows what it makes, and what its function has to keep to',
    note: 'The topic "plugins" says how plugins are loaded and what no plugin may do. "cpp_node_values" is about reading inputs and making outlines and tables.',
    from: 'plugins/graph-nodes.md',
    sections: ['when-to-write-a-node', 'a-plugin-with-a-node', 'using-the-node-in-a-graph', 'what-the-function-may-do'],
  },
  cpp_node_values: {
    title: 'What a node in C++ reads and makes',
    about: 'the types of inputs, parameters and outputs of a node in C++: how to read numbers, texts, enums, lists, outlines and tables, how to make them, and an example with two nodes',
    from: 'plugins/graph-nodes.md',
    sections: ['values-that-a-node-reads', 'what-a-node-can-make'],
  },
  cpp_node_changes: {
    title: 'Changing nodes in C++, their documents and crashes',
    about: 'what happens to graphs when a node in C++ is changed or its plugin is missing, warnings about values, what to do when a node crashes, and what plugins cannot have',
    from: 'plugins/graph-nodes.md',
    sections: ['changing-a-node', 'documents-and-plugins', 'when-a-node-crashes', 'what-a-plugin-cant-have'],
  },
  limits: {
    title: 'Limits',
    about: 'what is slow, how long lists get, and which image paths work',
    from: 'headless.md',
    sections: ['limits'],
  },
}
export const topicNames = Object.keys(topics)

/** The document and the anchor of each of a topic's sections. */
const placesOf = ({from, sections}: Topic) =>
  sections.map((section) => (section.includes('#') ? section.split('#') : [from, section]) as [DocumentName, string])

function sectionOf(document: DocumentName, anchor: string): Section {
  const found = documents[document].find((s) => s.anchor === anchor)
  if (!found) throw new Error(`docs/${document} has no section #${anchor}`)
  return found
}

/** The topic that a link in @p document leads to: one that has the section, or the first from a whole document. */
function topicOf(document: DocumentName, target: string): string | undefined {
  const [file, anchor] = target.split('#')
  const to = file ? posix.join(posix.dirname(document), file) : document
  if (anchor === undefined) return topicNames.find((t) => topics[t].from === to)
  return topicNames.find((t) => placesOf(topics[t]).some(([place, a]) => place === to && a === anchor))
}

const dotted = [...methodTable(styleOf('headless')).keys()].filter((method) => method.includes('.'))
/** The names of the headless mode's methods, but not where they are part of a longer name. */
const dottedName = new RegExp(`(?<![\\w.])(${dotted.join('|').replaceAll('.', '\\.')})(?![\\w])`, 'g')
const withToolNames = (code: string) => code.replace(dottedName, (method) => name(method as MethodName))

/** One topic as Markdown. */
export function topicText(topic: string): string {
  const {title, note} = topics[topic]
  const places = placesOf(topics[topic])
  const rewrite = (document: DocumentName) => ({
    nameOf(target: string) {
      const to = topicOf(document, target)
      return to === undefined || to === topic ? undefined : `topic ${to}`
    },
    code: withToolNames,
  })
  const level = places.length > 1 ? 2 : 0
  const texts = places.map(([document, anchor]) => textOfSection(sectionOf(document, anchor), level, rewrite(document)))
  return [`# ${title}`, ...(note ? [note] : []), ...texts].join('\n\n')
}

/** What the tool answers. */
export function guide(topic?: string): string {
  if (topic !== undefined) return topicText(topic)
  const lines = topicNames.map((t) => `- ${t}: ${topics[t].about}`)
  return ['Topics. Call guide again with one of them as "topic":', ...lines].join('\n')
}
