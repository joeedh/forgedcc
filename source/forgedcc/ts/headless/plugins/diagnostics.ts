/** The compiler's messages as an answer has them: few enough to read, and each with the line that it is about. */
import {readFileSync} from 'node:fs'

import type {Diagnostic} from 'forgedcc-script/plugin_build.ts'

import type {SourceDiagnostic} from './records.ts'

/* An error of the MCP server may have 10,000 characters in all (mcp/results.ts). */
const mostMessages = 20
const mostCharacters = 5000
const longestText = 600
const longestLine = 200

const start = (text: string, limit: number) => (text.length > limit ? `${text.slice(0, limit - 3)}...` : text)

/** Puts the source's line beside each message. */
function withLines(list: readonly Diagnostic[]): SourceDiagnostic[] {
  const files = new Map<string, string[]>()
  const linesOf = (file: string) => {
    let lines = files.get(file)
    if (!lines) {
      try {
        lines = readFileSync(file, 'utf8').split(/\r?\n/)
      } catch {
        lines = []
      }
      files.set(file, lines)
    }
    return lines
  }
  return list.map((d) => {
    const line = d.file !== undefined && d.line !== undefined ? linesOf(d.file)[d.line - 1]?.trim() : undefined
    return {...d, text: start(d.text, longestText), ...(line && {source: start(line, longestLine)})}
  })
}

/**
 * The most important messages of @p list, in its order: those of @p severity first, then the notes that explain them, then the
 * rest, for as long as there is room. `omitted` counts the others.
 */
export function important(list: readonly Diagnostic[], severity: 'error' | 'warning'): {diagnostics: SourceDiagnostic[]; omitted?: number} {
  const all = withLines(list)
  const rank = ({severity: s}: Diagnostic) => (s === severity ? 0 : s === 'note' ? 1 : 2)
  const chosen = new Set<SourceDiagnostic>()
  let characters = 0
  for (const d of [...all].sort((a, b) => rank(a) - rank(b))) {
    characters += JSON.stringify(d).length
    if (chosen.size >= mostMessages || (characters > mostCharacters && chosen.size > 0)) break
    chosen.add(d)
  }
  const omitted = all.length - chosen.size
  return {diagnostics: all.filter((d) => chosen.has(d)), ...(omitted > 0 && {omitted})}
}

/** Where a message is about, as compilers write it: `file:line:column`. */
export const placeOf = ({file, line, column}: Diagnostic) => [file, line, column].filter((x) => x !== undefined).join(':')
