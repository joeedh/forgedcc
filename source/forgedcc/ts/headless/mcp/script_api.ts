/**
 * The tool `script_api`: the functions that a script can call, found by words. The index is made with the bundle, by
 * tools/script-api.mjs, from the sources of the libraries.
 */
import {readFileSync} from 'node:fs'

interface Described {
  /** The declaration, without its code. A function has a line for each way to call it. */
  text: string
  comment: string
  /** The types it names, by their names in the index. */
  uses: string[]
}
interface Value extends Described {
  /** With the library's name: `forgedcc.box`. */
  name: string
  /** Its name in the other library, if that exports it too. */
  also?: string
  kind: 'function' | 'class' | 'constant'
}
export interface ScriptApi {
  values: Value[]
  /** Keyed by type name. When two types share a name, the second key gets a number suffix: `Int#2`. */
  types: Record<string, Described>
}

/** How many of the best matches are given in full, and how many more in a line each. */
const fullCount = 3
const lineCount = 15
/** How many characters the types may take that the functions name. */
const typesLimit = 8_000

interface Entry extends Omit<Value, 'kind'> {
  kind: Value['kind'] | 'type'
  /** The name in lower case, without the library, and the words it is made of. */
  bare: string
  parts: string[]
}

const bareName = (name: string) => name.replace(/^(cdcc|forgedcc)\./, '').replace(/#\d+$/, '')
const partsOf = (name: string) => name.replace(/([a-z\d])([A-Z])/g, '$1 $2').toLowerCase().split(' ')
const asComment = (comment: string) => (comment ? `/** ${comment.replaceAll('\n', '\n * ').replaceAll(' * \n', ' *\n')} */\n` : '')
/** So that "columns" finds setColumn. */
const singular = (word: string) => (word.length > 3 ? word.replace(/s$/, '') : word)

function firstSentence(comment: string): string {
  const text = comment.replace(/\s+/g, ' ')
  const end = text.search(/\. (?=[A-Z`])/)
  return end < 0 ? text : text.slice(0, end + 1)
}

export class ScriptApiSearch {
  private readonly entries: Entry[]

  constructor(private readonly api: ScriptApi) {
    const entry = (value: Omit<Entry, 'bare' | 'parts'>): Entry => {
      const name = bareName(value.name)
      return {...value, bare: name.toLowerCase(), parts: partsOf(name)}
    }
    const values = api.values.map(entry)
    const classes = new Set(values.filter((v) => v.kind === 'class').map((v) => v.bare))
    const types = Object.entries(api.types).map(([name, type]) => entry({...type, name, kind: 'type'}))
    this.entries = [...values, ...types.filter((t) => !classes.has(t.bare))]
  }

  static read(file: string): ScriptApiSearch {
    return new ScriptApiSearch(JSON.parse(readFileSync(file, 'utf8')) as ScriptApi)
  }

  /** What the tool answers. */
  answer(match = ''): string {
    const words = match.split(/[\s,()]+/).filter(Boolean)
    if (words.length === 0) return this.everything()
    /* Several names at once, as in "box extrude". */
    const named = words.flatMap((word) => this.entries.filter((e) => isNamed(e, word)))
    if (words.every((word) => named.some((e) => isNamed(e, word)))) {
      const others = words.length === 1 ? this.search(words).filter((e) => !named.includes(e)) : []
      return this.show(match, [...new Set(named)], others)
    }
    const found = this.search(words)
    return found.length > 0 ? this.show(match, found.slice(0, fullCount), found.slice(fullCount)) : this.nothing(match, words)
  }

  /** Those that every word fits, the best first. */
  private search(words: string[]): Entry[] {
    const scored = this.entries.map((entry) => {
      const scores = words.map((word) => this.score(entry, word))
      return {entry, score: scores.includes(0) ? 0 : scores.reduce((a, b) => a + b)}
    })
    return scored.filter(({score}) => score > 0).sort((a, b) => b.score - a.score).map(({entry}) => entry)
  }

  /** How well a word fits: the name counts most, then the comment, then the parameters and their types. */
  private score(entry: Entry, word: string): number {
    const {bare, parts, kind, comment, text, uses} = entry
    if (isNamed(entry, word)) return 100
    const stem = singular(word.toLowerCase())
    const isPart = parts.some((part) => singular(part) === stem)
    /* A type is found by its name alone, and comes after what a script can call: that names the type itself. */
    if (kind === 'type') return isPart ? 3 : bare.includes(stem) ? 1 : 0
    if (isPart) return kind === 'function' ? 40 : 30
    if (bare.startsWith(stem)) return 25
    if (bare.includes(stem)) return 15
    const said = comment.toLowerCase()
    const at = said.indexOf(stem)
    /* When comments match equally well, prefer functions, and entries of the `forgedcc.` script library. */
    const likely = (kind === 'function' ? 1 : 0) + (entry.name.startsWith('forgedcc.') ? 1 : 0)
    if (at >= 0) return (/[a-z]/.test(said[at - 1] ?? '') ? 3 : 8) + likely
    if (text.toLowerCase().includes(stem)) return 5
    return uses.some((name) => this.api.types[name].text.toLowerCase().includes(stem)) ? 2 : 0
  }

  private show(match: string, full: Entry[], others: Entry[]): string {
    const lines = others.slice(0, lineCount).map(line)
    const more = others.length - lines.length
    const count = full.length + others.length
    const parts = [`${count} ${count === 1 ? 'entry matches' : 'entries match'} "${match}".`, ...full.map(inFull), ...this.typesOf(full)]
    if (lines.length > 0) parts.push(`Others that match, less well. Ask for one by its name to see all of it:\n${lines.join('\n')}`)
    if (more > 0) parts.push(`${more} more are not shown. Use more words, or a name.`)
    return parts.join('\n\n')
  }

  /** The types that the entries name, and those that these name, as far as there is room. */
  private typesOf(entries: Entry[]): string[] {
    const shown = new Set(entries.map((e) => e.bare))
    const names = [...new Set(entries.flatMap((e) => e.uses))]
    const texts: string[] = []
    const left: string[] = []
    let length = 0
    for (let i = 0; i < names.length; i++) {
      if (shown.has(bareName(names[i]).toLowerCase())) continue
      const {comment, text, uses} = this.api.types[names[i]]
      const all = asComment(comment) + text
      if (length + all.length > typesLimit) {
        left.push(bareName(names[i]))
        continue
      }
      length += all.length
      texts.push(all)
      for (const name of uses) if (!names.includes(name)) names.push(name)
    }
    const parts = texts.length > 0 ? [`Types:\n\n${texts.join('\n\n')}`] : []
    if (left.length > 0) parts.push(`Types that are not shown: ${left.join(', ')}. Ask for one by its name.`)
    return parts
  }

  private everything(): string {
    const names = (library: string) =>
      this.entries.filter((e) => e.kind !== 'type' && e.name.startsWith(`${library}.`)).map((e) => bareName(e.name)).join(', ')
    return [
      'All names. Ask with "match" for the parameters and comments of some.',
      `forgedcc, for geometry: ${names('forgedcc')}`,
      `cdcc, for commands, paths, undo and the scene: ${names('cdcc')}`,
    ].join('\n\n')
  }

  private nothing(match: string, words: string[]): string {
    const some = [...new Set(words.flatMap((word) => this.search([word]).slice(0, 5)))]
    const start = `Nothing matches "${match}".`
    const commands = 'Commands are not listed here: catalog finds them, and cdcc.run(ctx, id, inputs) runs one.'
    if (words.length > 1 && some.length > 0) {
      return [`${start} These match some of the words:\n${some.slice(0, lineCount).map(line).join('\n')}`, commands].join('\n\n')
    }
    return [`${start} Try another word for what it does, such as extrude, hole, column, face or undo. Without "match" you get all names.`, commands].join('\n\n')
  }
}

/** Types go by names that are common words, such as Name, so one is only meant if it is written the same. */
const isNamed = ({name, also, bare, kind}: Entry, word: string) =>
  kind === 'type' ? bareName(name) === word : [bare, name.toLowerCase(), also?.toLowerCase()].includes(word.toLowerCase())

function inFull({text, comment, also, kind}: Entry): string {
  const lines = comment ? `\n${comment.replace(/^(?=.)/gm, '  ')}` : ''
  /* A type's comment is above it, as in the list of types. */
  if (kind === 'type') return asComment(comment) + text
  return `${text}${lines}${also ? `\n  The same function is ${also}.` : ''}`
}

function line({text, comment, kind, name}: Entry): string {
  const what = kind === 'function' ? text.split('\n')[0] : `${kind} ${name.replace(/#\d+$/, '')}`
  return `- ${what}${comment ? ` // ${firstSentence(comment)}` : ''}`
}
