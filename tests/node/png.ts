/** PNG files: those the suites write, to read as images, and the renderer's, decoded. */
import assert from 'node:assert/strict'
import {crc32, deflateSync, inflateSync} from 'node:zlib'

/** An 8-bit RGB PNG of @p rgb, rows from the top. */
export const png = (width: number, height: number, rgb: Uint8Array) => {
  const chunk = (type: string, data: Buffer) => {
    const out = Buffer.alloc(12 + data.length)
    out.writeUInt32BE(data.length, 0)
    out.write(type, 4, 'latin1')
    data.copy(out, 8)
    out.writeUInt32BE(crc32(out.subarray(4, 8 + data.length)), 8 + data.length)
    return out
  }
  const head = Buffer.alloc(13)
  head.writeUInt32BE(width, 0)
  head.writeUInt32BE(height, 4)
  head.set([8, 2, 0, 0, 0], 8)
  const raw = Buffer.alloc((width * 3 + 1) * height)
  for (let y = 0; y < height; y++) raw.set(rgb.subarray(y * width * 3, (y + 1) * width * 3), y * (width * 3 + 1) + 1)
  const signature = Buffer.from([137, 80, 78, 71, 13, 10, 26, 10])
  return Buffer.concat([signature, chunk('IHDR', head), chunk('IDAT', deflateSync(raw)), chunk('IEND', Buffer.alloc(0))])
}

/** The pixels of an 8-bit RGBA PNG without interlacing, as colorAt gives them (0xAABBGGRR). */
export const pngPixels = (png: Buffer) => {
  const width = png.readUInt32BE(16)
  const height = png.readUInt32BE(20)
  assert.deepEqual([png[24], png[25], png[28]], [8, 6, 0], 'an 8-bit RGBA PNG')
  const parts: Buffer[] = []
  for (let at = 8; at < png.length; at += 12 + png.readUInt32BE(at)) {
    if (png.toString('latin1', at + 4, at + 8) === 'IDAT') parts.push(png.subarray(at + 8, at + 8 + png.readUInt32BE(at)))
  }
  const raw = inflateSync(Buffer.concat(parts))
  const row = width * 4
  const out = Buffer.alloc(row * height)
  for (let y = 0; y < height; y++) {
    const filter = raw[y * (row + 1)]
    for (let i = 0; i < row; i++) {
      const a = i >= 4 ? out[y * row + i - 4] : 0
      const b = y > 0 ? out[(y - 1) * row + i] : 0
      const c = i >= 4 && y > 0 ? out[(y - 1) * row + i - 4] : 0
      const [pa, pb, pc] = [Math.abs(b - c), Math.abs(a - c), Math.abs(a + b - 2 * c)]
      const paeth = pa <= pb && pa <= pc ? a : pb <= pc ? b : c
      out[y * row + i] = raw[y * (row + 1) + 1 + i] + [0, a, b, (a + b) >> 1, paeth][filter]
    }
  }
  return {width, height, at: (x: number, y: number) => out.readUInt32LE((y * width + x) * 4)}
}
