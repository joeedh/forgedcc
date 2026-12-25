/** What the methods answer, as the content of MCP tool results. */
import type {CallToolResult} from '@modelcontextprotocol/server'

import type {RpcError} from '../rpc.ts'
import {firstOf} from '../script/printed.ts'

/**
 * The most characters in a result's text. Claude Code puts a result of over 25,000 tokens into a file, and lists of
 * numbers and ids can have as few as 1.2 characters a token.
 */
export const textLimit = 30_000
/** And in an error's: of a longer one, Claude Code keeps only the start and the end. */
export const errorLimit = 10_000
/* What an error's message leaves for its status and the rest. */
const messageLimit = 7_000

/** The start of a text that is over its limit, and a line that says so. */
export function cut(text: string, limit: number, how: string): string {
  if (text.length <= limit) return text
  const note = `\n[Cut: this is only the start of ${text.length} characters. ${how}]`
  return firstOf(text, limit - note.length) + note
}

const text = (t: string) => ({type: 'text', text: t}) as const
const image = (png: string) => ({type: 'image', data: png, mimeType: 'image/png'}) as const

interface Pictures {
  png?: string
  /** The file that was written, for a render to a file. */
  path?: string
  /** Of a comparison. */
  changes?: {png?: string}
}

/** Takes the pictures out of a render's result: they follow the text as images. */
function pictureResult(body: string, how: string): CallToolResult {
  const {png, changes, ...rest} = JSON.parse(body) as Pictures
  const {png: marked, ...changed} = changes ?? {}
  const pictures = [png, marked].filter((p) => p !== undefined)
  let note = ''
  if (pictures.length === 0 && rest.path === undefined) note = '\nThere is no picture, since no pixel changed.'
  if (pictures.length === 2) note = '\nTwo pictures follow: the scene as it is now, and the same with the changes marked.'
  const json = JSON.stringify(changes ? {...rest, changes: changed} : rest)
  return {content: [text(cut(json, textLimit - note.length, how) + note), ...pictures.map(image)]}
}

/**
 * A method's result, which is JSON text. @p how says how to get a shorter one. Only a render has @p pictures: the
 * result of a script may have a `png` as well, and that is its own.
 */
export function resultContent(body: string, how: string, pictures: boolean): CallToolResult {
  return pictures ? pictureResult(body, how) : {content: [text(cut(body, textLimit, how))]}
}

/** An answer that is a text and no JSON. */
export const textContent = (body: string): CallToolResult => ({content: [text(cut(body, textLimit, 'Ask for less.'))]})

/** An error, as text that a model reads: the message first, then the status and what else there is. */
export function errorContent({message, data}: Pick<RpcError, 'message' | 'data'>): CallToolResult {
  const first = cut(message, messageLimit, 'The rest of the message is left out.')
  const all = data ? `${first}\n${JSON.stringify(data)}` : first
  return {content: [text(cut(all, errorLimit, 'The rest is left out.'))], isError: true}
}
