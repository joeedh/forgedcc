/** Splits a stream of bytes into lines. */

const newline = 0x0a
const carriageReturn = 0x0d

/**
 * Collects chunks until a line end comes, and searches each byte once, however many chunks a line arrives in.
 * Lines are cut as bytes, so a character split across chunks is whole again. A line over `limit` bytes is
 * reported once, as soon as it is known to be too long, and skipped up to its end.
 */
export class LineReader {
  private parts: Uint8Array[] = []
  private size = 0
  private skipping = false

  constructor(
    private readonly limit: number,
    private readonly onLine: (line: Uint8Array) => void,
    private readonly onTooLong: () => void
  ) {}

  push(chunk: Uint8Array) {
    let at = 0
    while (at < chunk.length) {
      const end = chunk.indexOf(newline, at)
      this.add(chunk.subarray(at, end < 0 ? chunk.length : end))
      if (end < 0) return
      this.finish()
      at = end + 1
    }
  }

  /** The stream ended: what is left is a line too. */
  end() {
    if (this.size > 0) this.finish()
  }

  private add(part: Uint8Array) {
    if (this.skipping || part.length === 0) return
    this.size += part.length
    /* One more than the limit: the line end may be CR LF. */
    if (this.size > this.limit + 1) {
      this.skip()
      return
    }
    this.parts.push(part)
  }

  private skip() {
    this.parts = []
    this.size = 0
    this.skipping = true
    this.onTooLong()
  }

  private finish() {
    if (this.skipping) {
      this.skipping = false
      return
    }
    let line: Uint8Array = this.parts.length === 1 ? this.parts[0] : Buffer.concat(this.parts, this.size)
    this.parts = []
    this.size = 0
    if (line.at(-1) === carriageReturn) line = line.subarray(0, -1)
    if (line.length > this.limit) this.onTooLong()
    else this.onLine(line)
  }
}
