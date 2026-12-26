/**
 * The tool `guide`: how to work with forgedcc, for a model that has never seen it. Its texts are sections of
 * docs/headless.md, docs/scripting-geometry.md and docs/plugins.md, which are bundled with the server.
 */
/// <reference path="../markdown.d.ts" />
import geometryGuide from '../../../../../docs/scripting-geometry.md'
import headlessGuide from '../../../../../docs/headless.md'
import pluginGuide from '../../../../../docs/plugins.md'

import {methodTable} from '../methods/index.ts'
import {renderToFile} from '../methods/render.ts'
import {styleOf, type MethodName} from '../style.ts'
import {sectionsOf, textOfSection, type Section} from './guide_text.ts'

const {name} = styleOf('mcp')

const documents = {'headless.md': sectionsOf(headlessGuide), 'scripting-geometry.md': sectionsOf(geometryGuide), 'plugins.md': sectionsOf(pluginGuide)}
type DocumentName = keyof typeof documents

interface Topic {
  title: string
  /** One line about it, for the list of topics. */
  about: string
  /** What the documents don't say, because it holds only for the tools. */
  note?: string
  from: DocumentName
  /** The anchors of its sections. */
  sections: string[]
}

const topics: Record<string, Topic> = {
  scripts: {
    title: 'Scripts',
    about: `what ${name('script.run')} gives a script and takes back, what doesn't work in one, and two examples`,
    note: '`script_api` finds the functions of `cdcc` and `forgedcc`, with their parameters.',
    from: 'headless.md',
    sections: ['scripts-1'],
  },
  geometry: {
    title: 'Geometry in scripts',
    about: 'making a mesh from numbers, reading faces, edges and vertices, extruding, cutting holes, and an example',
    note: "Functions without a prefix are forgedcc's: `makeComplex` is `forgedcc.makeComplex` in a script. `script_api` gives the parameters of each. The whole script is one undo step, also where a function is said to be one.",
    from: 'scripting-geometry.md',
    sections: ['keys', 'making-a-complex', 'reading', 'editing', 'an-example'],
  },
  values: {
    title: 'Paths and values',
    about: 'paths to values in the document, and how objects, bytes, enums and large numbers are written',
    from: 'headless.md',
    sections: ['paths', 'values'],
  },
  documents: {
    title: 'Documents, commands and undo',
    about: 'opening, saving and listing a document, finding and running commands, and what one undo step is',
    from: 'headless.md',
    sections: ['documents', 'commands', 'undo'],
  },
  pictures: {
    title: 'Pictures',
    about: 'rendering, cutting a model open, finding overlaps, showing single objects, and comparing before and after an edit',
    note: `Two tools take the parameters below. \`${name('render')}\` shows the pictures, which come after the text of its result, and has no \`path\`. \`${renderToFile}\` writes them to \`path\`.`,
    from: 'headless.md',
    sections: ['pictures', 'looking-inside-a-model-and-checking-an-edit'],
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
    from: 'headless.md',
    sections: ['refused-requests', 'when-forgedccs-process-ends'],
  },
  plugins: {
    title: 'C++ plugins',
    about: `adding a command in C++ when no command and no script function does what you need: a whole example, ${name('plugin.load')}, errors and crashes`,
    note: 'Read the topic "operators" as well before you write one that edits a mesh.',
    from: 'plugins.md',
    sections: ['when-to-write-one', 'a-whole-plugin', 'loading-running-and-replacing', 'reading-the-compilers-errors', 'what-a-plugin-must-not-do', 'when-a-plugin-crashes'],
  },
  operators: {
    title: 'Operators in C++',
    about: 'reading and changing a mesh in a plugin, ids and undo, checking the result, and an example that only measures',
    from: 'plugins.md',
    sections: ['editing-a-complex', 'a-command-that-changes-nothing'],
  },
  limits: {
    title: 'Limits',
    about: 'what is slow, how long lists get, and which image paths work',
    from: 'headless.md',
    sections: ['limits'],
  },
}
export const topicNames = Object.keys(topics)

function sectionOf(document: DocumentName, anchor: string): Section {
  const found = documents[document].find((s) => s.anchor === anchor)
  if (!found) throw new Error(`docs/${document} has no section #${anchor}`)
  return found
}

/** The topic that a link in @p document leads to: one that has the section, or the first from a whole document. */
function topicOf(document: DocumentName, target: string): string | undefined {
  const [file, anchor] = target.split('#')
  const to = file || document
  return topicNames.find((t) => topics[t].from === to && (anchor === undefined || topics[t].sections.includes(anchor)))
}

const dotted = [...methodTable(styleOf('headless')).keys()].filter((method) => method.includes('.'))
/** The names of the headless mode's methods, but not where they are part of a longer name. */
const dottedName = new RegExp(`(?<![\\w.])(${dotted.join('|').replaceAll('.', '\\.')})(?![\\w])`, 'g')
const withToolNames = (code: string) => code.replace(dottedName, (method) => name(method as MethodName))

/** One topic as Markdown. */
export function topicText(topic: string): string {
  const {title, note, from, sections} = topics[topic]
  const rewrite = {
    nameOf(target: string) {
      const to = topicOf(from, target)
      return to === undefined || to === topic ? undefined : `topic ${to}`
    },
    code: withToolNames,
  }
  const level = sections.length > 1 ? 2 : 0
  const texts = sections.map((anchor) => textOfSection(sectionOf(from, anchor), level, rewrite))
  return [`# ${title}`, ...(note ? [note] : []), ...texts].join('\n\n')
}

/** What the tool answers. */
export function guide(topic?: string): string {
  if (topic !== undefined) return topicText(topic)
  const lines = topicNames.map((t) => `- ${t}: ${topics[t].about}`)
  return ['Topics. Call guide again with one of them as "topic":', ...lines].join('\n')
}
