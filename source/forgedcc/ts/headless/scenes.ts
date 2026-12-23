/**
 * The scenes of a document. No function and no path lists them, so they are read from the document as it is saved to
 * memory: from the block table of coredcc's library file (its docs/file-format.md, "The container", "NAME", "BLCK").
 */
const sceneType = 'coredcc.Scene'

export interface SceneEntry {
  /** As coredcc writes refs. */
  ref: string
  name: string
}

/** Reads little-endian numbers and texts one after another. */
class Reader {
  private at = 0
  constructor(private readonly bytes: Buffer) {}
  take(size: number): Buffer {
    if (this.at + size > this.bytes.length) throw new Error('the library file ends too early')
    return this.bytes.subarray(this.at, (this.at += size))
  }
  u8 = () => this.take(1).readUInt8()
  u32 = () => this.take(4).readUInt32LE()
  u64 = () => this.take(8).readBigUInt64LE()
  blob = () => this.take(this.u32())
}

/** One LZ4 block, @p size bytes when decompressed. */
function decompress(from: Buffer, size: number): Buffer {
  const out = Buffer.alloc(size)
  let at = 0
  let end = 0
  /* A length of 15 goes on in the bytes that follow, until one that isn't 255. */
  const length = (first: number) => {
    let n = first
    for (let more = first === 15 ? 255 : 0; more === 255; n += more) more = from[at++]
    return n
  }
  while (at < from.length) {
    const token = from[at++]
    const literals = length(token >> 4)
    from.copy(out, end, at, at + literals)
    at += literals
    end += literals
    if (at >= from.length) break
    const back = from.readUInt16LE(at)
    at += 2
    /* Byte by byte: a match may overlap what it writes. */
    for (let n = length(token & 15) + 4; n > 0; n--, end++) out[end] = out[end - back]
  }
  if (end !== size) throw new Error('a compressed part of the library file has the wrong size')
  return out
}

function chunks(bytes: Uint8Array): Map<string, Reader> {
  const r = new Reader(Buffer.from(bytes.buffer, bytes.byteOffset, bytes.byteLength))
  r.take(24)
  const found = new Map<string, Reader>()
  for (let count = r.u32(); count > 0; count--) {
    const tag = r.take(4).toString('latin1')
    const compressed = (r.u32() & 2) !== 0
    const size = Number(r.u64())
    const stored = r.take(Number(r.u64()))
    if (tag === 'NAME' || tag === 'BLCK') found.set(tag, new Reader(compressed ? decompress(stored, size) : stored))
  }
  return found
}

/** The scenes in a saved document, in its order. */
export function scenesIn(library: Uint8Array): SceneEntry[] {
  const parts = chunks(library)
  const names = parts.get('NAME')
  const blocks = parts.get('BLCK')
  if (!names || !blocks) return []
  /* A name is kept as text, or as an id that no text is known for. */
  const texts = Array.from({length: names.u32()}, () => (names.u8() === 0 ? names.blob().toString('utf8') : void names.u64()))
  const scenes: SceneEntry[] = []
  for (let count = blocks.u32(); count > 0; count--) {
    const record = new Reader(blocks.blob())
    const client = texts[record.u32() - 1]
    const [hi, lo] = [record.u64(), record.u64()].map((half) => half.toString(16).padStart(16, '0'))
    if (texts[record.u32() - 1] !== sceneType || client === undefined) continue
    scenes.push({ref: `@block(${client}, ${hi}${lo}) : ${sceneType}`, name: record.blob().toString('utf8')})
  }
  return scenes
}
