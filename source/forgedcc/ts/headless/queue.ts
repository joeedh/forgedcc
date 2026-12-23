import type {Incoming} from './rpc.ts'

/** The requests that wait for their turn, in the order they arrived. */
export class RequestQueue {
  private items: Incoming[] = []
  private closed = false
  private wake: (() => void) | undefined

  push(item: Incoming | undefined) {
    if (!item || this.closed) return
    this.items.push(item)
    this.wake?.()
  }

  /** No more will come. What is here is still handed out. */
  close() {
    this.closed = true
    this.wake?.()
  }

  /** Closes the queue, and returns what nobody will run. */
  stop(): Incoming[] {
    const left = this.items
    this.items = []
    this.close()
    return left
  }

  /** The next one; undefined once the queue is closed and empty. One caller at a time. */
  async next(): Promise<Incoming | undefined> {
    while (this.items.length === 0 && !this.closed) {
      await new Promise<void>((done) => (this.wake = done))
      this.wake = undefined
    }
    return this.items.shift()
  }
}
