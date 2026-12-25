/**
 * The tools that explain forgedcc, `guide` and `script_api`. Only the MCP server has them. They answer from this process,
 * at once: they need neither a document nor forgedcc's own process, and don't wait for a call that runs.
 */
import type {Tool} from '@modelcontextprotocol/server'

import {checkParams, type Params, type ParamsSchema} from '../methods/method.ts'
import {styleOf} from '../style.ts'
import {guide, topicNames} from './guide.ts'
import {ScriptApiSearch} from './script_api.ts'

const {name} = styleOf('mcp')

export interface Reference {
  name: string
  description: string
  params: ParamsSchema
  answer(params: Params): string
}

/** The tools' names, descriptions and parameters, and what they answer. @p index is the file with the libraries' functions. */
export function referenceTools(index: string): Reference[] {
  let api: ScriptApiSearch | undefined
  return [
    {
      name: 'guide',
      description:
        'Explains how to work with forgedcc: scripts, geometry, paths and values, pictures, light, errors. Without a topic it lists the topics. Read "scripts" and "geometry" before your first script. Needs no document.',
      params: {
        type: 'object',
        properties: {topic: {type: 'string', enum: topicNames, description: 'The topic to read. Leave it out for a list with a line about each.'}},
        required: [],
        additionalProperties: false,
      },
      answer: ({topic}) => guide(topic as string | undefined),
    },
    {
      name: 'script_api',
      description:
        `Finds what a script of ${name('script.run')} can call, in the libraries cdcc and forgedcc: signatures, comments, and the types of the parameters. Look a function up before you use it for the first time. The parameter ctx is the document, which each script is given as ctx. Needs no document.`,
      params: {
        type: 'object',
        properties: {
          match: {
            type: 'string',
            description:
              'A name, such as box or forgedcc.extrude, several names, or words for what it does, such as "cut hole", which must all match. Leave it out for a list of all names.',
          },
        },
        required: [],
        additionalProperties: false,
      },
      answer({match}) {
        api ??= ScriptApiSearch.read(index)
        return api.answer(match as string | undefined)
      },
    },
  ]
}

/** What a call of one answers. Throws a ParamsError for parameters that don't fit. */
export function answerOf(reference: Reference, params: Params): string {
  checkParams(reference.name, reference.params, params)
  return reference.answer(params)
}

/** As the protocol lists them. */
export const asTool = ({name, description, params}: Reference): Tool => ({
  name,
  description,
  inputSchema: params as unknown as Tool['inputSchema'],
  annotations: {readOnlyHint: true, openWorldHint: false},
})
