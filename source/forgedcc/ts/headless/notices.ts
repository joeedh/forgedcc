/**
 * Messages that a client must receive before its next request about the document runs. A notice can report that
 * forgedcc's process ended between two requests, that a plugin is gone, or what an unanswered request did.
 */

export interface Notice {
  /**
   * `restart`: that the process ended between two requests; a later one replaces it. `document`: it has no use any more
   * once another document is open. `session`: it holds whatever is open.
   */
  about: 'restart' | 'document' | 'session'
  text: string
  /** How to take back what was done. It goes when the undo history does. */
  hint?: string
}

/** The notices as the message that a request gets in place of its result. */
export function noticeText(notices: readonly Notice[]): string {
  const texts = notices.map(({text, hint}) => (hint ? `${text} ${hint}` : text))
  const last = 'This request was not run: send it again if it still fits.'
  return texts.length > 1 ? [...texts, last].join('\n') : `${texts[0]} ${last}`
}

/** What is left of them after a restart, which clears the undo history. */
export const withoutHints = (notices: readonly Notice[]): Notice[] => notices.map(({about, text}) => ({about, text}))
