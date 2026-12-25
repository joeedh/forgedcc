/** Sections of forgedcc's own Markdown guides, turned into text for a model that has only the MCP server's tools. */

/** A paragraph, a point of a list or a row of a table with this comment is about something that a model doesn't have. */
const skipMark = '<!-- not in the guide tool -->'

export interface Section {
  /** The part of a link after the #, as GitHub makes it. */
  anchor: string
  level: number
  title: string
  /** What follows the heading, with the sections below it. */
  lines: string[]
}

const isFence = (line: string) => /^\s*```/.test(line)

export function sectionsOf(markdown: string): Section[] {
  const lines = markdown.replaceAll('\r', '').split('\n')
  const headings: {at: number; level: number; title: string}[] = []
  let fenced = false
  lines.forEach((line, at) => {
    if (isFence(line)) fenced = !fenced
    const [, marks, title] = (!fenced && /^(#+) (.*)$/.exec(line)) || []
    if (marks) headings.push({at, level: marks.length, title})
  })
  const seen = new Map<string, number>()
  return headings.map(({at, level, title}, i) => {
    const next = headings.slice(i + 1).find((h) => h.level <= level)
    const anchor = title.toLowerCase().replace(/[^\p{L}\p{N}\s_-]/gu, '').replaceAll(' ', '-')
    const before = seen.get(anchor) ?? 0
    seen.set(anchor, before + 1)
    return {anchor: before > 0 ? `${anchor}-${before}` : anchor, level, title, lines: lines.slice(at + 1, next?.at)}
  })
}

/** Leaves out what has the comment. What it stands in begins at an empty line, a point of a list or a row of a table. */
function withoutSkipped(lines: string[]): string[] {
  const blocks: string[][] = []
  let fenced = false
  for (const line of lines) {
    const begins = !fenced && /^\s*($|[-|]|\d+\. |```)/.test(line)
    if (isFence(line)) fenced = !fenced
    if (begins || blocks.length === 0) blocks.push([line])
    else blocks[blocks.length - 1].push(line)
  }
  return blocks.filter((block) => !block.some((line) => line.includes(skipMark))).flat()
}

export interface Rewrite {
  /** What a link's target is called for the reader; undefined if it has nothing there. */
  nameOf(target: string): string | undefined
  /** Changes a piece of inline code. */
  code(text: string): string
}

/** The section's text for a model, under a heading of @p level, or without one if that is 0. */
export function textOfSection({title, level: was, lines}: Section, level: number, {nameOf, code}: Rewrite): string {
  let fenced = false
  const out = withoutSkipped(lines).map((line) => {
    if (isFence(line)) fenced = !fenced
    if (fenced) return line
    return line
      .replace(/^#+(?= )/, (marks) => '#'.repeat(marks.length - was + Math.max(level, 1)))
      .replace(/\[([^\]]+)\]\(([^)\s]+)\)/g, (_, text: string, target: string) => {
        const name = nameOf(target)
        return name ? `${text} (${name})` : text
      })
      .replace(/`[^`]+`/g, code)
  })
  const text = out.join('\n').replace(/\n{3,}/g, '\n\n').trim()
  return level > 0 ? `${'#'.repeat(level)} ${title}\n${text}` : text
}
