/** What a script prints, kept for its answer. */
import {Console} from 'node:console'
import {Writable} from 'node:stream'

/** So many characters are kept, the first ones. */
export const printLimit = 1_000_000

/** The first @p room characters of @p text, or one fewer when that would cut one that has two halves. */
export function firstOf(text: string, room: number): string {
  if (text.length <= room) return text
  const last = text.charCodeAt(room - 1)
  return text.slice(0, last >= 0xd800 && last < 0xdc00 ? room - 1 : room)
}

export class Printed {
  /** For the script. Every method of Node's console works, those that print and those that count and group. */
  readonly console: Console
  private parts: string[] = []
  private size = 0
  private dropped = 0
  private open = true

  constructor(private readonly limit = printLimit) {
    const stream = new Writable()
    stream.write = (text: string | Uint8Array) => {
      this.add(String(text))
      return true
    }
    /* Only a debugger does anything with these three, and a Console of its own doesn't have them. */
    const none = {profile() {}, profileEnd() {}, timeStamp() {}}
    this.console = Object.assign(new Console({stdout: stream, stderr: stream}), none)
  }

  /** The script is over. What it prints from now on, from a timer say, goes to the log. */
  close() {
    this.open = false
  }

  /** For the answer: the text, and how many characters more there were. */
  get result(): {printed: string; printedDropped?: number} {
    const printed = this.parts.join('')
    return this.dropped > 0 ? {printed, printedDropped: this.dropped} : {printed}
  }

  private add(text: string) {
    if (!this.open) {
      process.stdout.write(text)
      return
    }
    /* Once something is missing, all that follows is. */
    const kept = this.dropped > 0 ? '' : firstOf(text, this.limit - this.size)
    if (kept) this.parts.push(kept)
    this.size += kept.length
    this.dropped += text.length - kept.length
  }
}
