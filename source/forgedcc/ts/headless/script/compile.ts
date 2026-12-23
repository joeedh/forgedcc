/** The text of a script as a function that can be called, and its mistakes with the line they are in. */
import {stripTypeScriptTypes} from 'node:module'
import {compileFunction} from 'node:vm'

/** The name of a script in stack traces. */
export const fileName = 'script.ts'

/** Where something is in a script, from 1. */
export interface Place {
  line: number
  column?: number
}

export const placeText = ({line, column}: Place) => (column === undefined ? `line ${line}` : `line ${line}, column ${column}`)

/** A script that can't be compiled, or that did what a script can't. */
export class ScriptMistake extends Error {
  constructor(
    message: string,
    readonly place?: Place
  ) {
    super(message)
  }
}

export const importMessage =
  "import and export don't work in a script. It is given ctx, cdcc (coredcc's library), forgedcc (forgedcc-script) and console. " +
  "Types need no import: they are not checked. process.getBuiltinModule('node:fs') gives a module of Node."
export const awaitMessage =
  "await doesn't work in a script: it is one undo step, so it has to be done when it returns. Call what returns at once, such as readFileSync in place of readFile."
const enumMessage = "enum doesn't work in a script, because types are only removed from it. Use an object: const Side = {FRONT: 0, BACK: 1} as const."

/** What to do about a mistake, by what Node says of it. */
function explain(message: string): string {
  if (/\b(import|export)\b/.test(message)) return importMessage
  if (/\bawait\b|^Unexpected reserved word/.test(message)) return awaitMessage
  if (/^TypeScript enum/.test(message)) return enumMessage
  const other = /^TypeScript (.+) is not supported in strip-only mode/.exec(message)
  if (other) return `a ${other[1]} doesn't work in a script, because types are only removed from it: write it in JavaScript`
  return message
}

/**
 * The place that a SyntaxError's stack starts with: the line's number, that line and perhaps some before it, and a
 * mark under the mistake.
 * @p added is how much stands before the script in its first line.
 */
function placeOf(e: unknown, code: string, added: number): Place | undefined {
  const found = /^(?:script\.ts)?:(\d+)\n(?:(?:.*\n)+?( *)\^+ *\n)?/.exec((e as Error).stack ?? '')
  if (!found) return undefined
  const line = Number(found[1])
  /* Past the last line is what was added after the script: something was left open. */
  if (line > code.split(/\r\n|[\n\r]/).length) return undefined
  if (found[2] === undefined) return {line}
  const column = found[2].length + 1 - (line === 1 ? added : 0)
  return column > 0 ? {line, column} : {line}
}

function mistake(e: unknown, code: string, added: number): ScriptMistake {
  const place = placeOf(e, code, added)
  const message = explain((e as Error).message)
  return new ScriptMistake(place ? message : `something is not closed at the end of the script (${message})`, place)
}

/* Strict, so that a variable without const or let is an error, and not a global that later scripts see. */
const strict = "'use strict';"
/* Removing types refuses a return outside a function. It leaves everything else where it was. */
const opening = `(function(){${strict}`
const closing = '\n})'

export type Compiled = (ctx: unknown, cdcc: unknown, forgedcc: unknown, console: unknown) => unknown

/**
 * Compiles the body of a function, whose types are removed and not checked. Throws a ScriptMistake. In stack traces its
 * lines and columns are those of @p code. @p onImport is called when it uses `import()`, which never gives anything.
 */
export function compile(code: string, onImport: () => void): Compiled {
  let js: string
  try {
    js = stripTypeScriptTypes(opening + code + closing).slice(opening.length, -closing.length)
  } catch (e) {
    throw mistake(e, code, opening.length)
  }
  const importModuleDynamically = () => {
    onImport()
    return new Promise<never>(() => {})
  }
  try {
    return compileFunction(strict + js, ['ctx', 'cdcc', 'forgedcc', 'console'], {
      filename: fileName,
      columnOffset: -strict.length,
      importModuleDynamically,
    }) as Compiled
  } catch (e) {
    throw mistake(e, code, strict.length)
  }
}

/** Where in the script @p e was thrown, or the line of the script that led there. */
export function thrownAt(e: unknown): Place | undefined {
  const stack = (e as Error | undefined)?.stack
  const found = typeof stack === 'string' ? /\bscript\.ts:(\d+):(\d+)/.exec(stack) : null
  return found ? {line: Number(found[1]), column: Number(found[2])} : undefined
}
