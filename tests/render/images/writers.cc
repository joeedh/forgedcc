/* writers.h. Compiled with warnings off, for stb_image_write. */
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb/stb_image_write.h"

#include "writers.h"

namespace imageTests {

namespace {

void collect(void *context, void *data, int size)
{
  Bytes &out = *static_cast<Bytes *>(context);
  const size_t at = out.size();
  out.resize(at + size_t(size));
  memcpy(out.data() + at, data, size_t(size));
}

void be32(Bytes &out, uint32_t v)
{
  for (int s = 24; s >= 0; s -= 8) {
    out.append(uint8_t(v >> s));
  }
}

void chunk(Bytes &out, const char *type, const uint8_t *data, size_t size)
{
  be32(out, uint32_t(size));
  const size_t from = out.size();
  collect(&out, const_cast<char *>(type), 4);
  if (size > 0) {
    collect(&out, const_cast<uint8_t *>(data), int(size));
  }
  be32(out, stbiw__crc32(out.data() + from, int(size) + 4));
}

} // namespace

Bytes png(int width, int height, int channels, const uint8_t *pixels)
{
  Bytes out;
  stbi_write_png_to_func(collect, &out, width, height, channels, pixels, width * channels);
  return out;
}

Bytes jpeg(int width, int height, int channels, const uint8_t *pixels)
{
  Bytes out;
  stbi_write_jpg_to_func(collect, &out, width, height, channels, pixels, 100);
  return out;
}

Bytes bmp(int width, int height, int channels, const uint8_t *pixels)
{
  Bytes out;
  stbi_write_bmp_to_func(collect, &out, width, height, channels, pixels);
  return out;
}

Bytes tga(int width, int height, int channels, const uint8_t *pixels)
{
  Bytes out;
  stbi_write_tga_to_func(collect, &out, width, height, channels, pixels);
  return out;
}

Bytes hdr(int width, int height, const float *rgb)
{
  Bytes out;
  stbi_write_hdr_to_func(collect, &out, width, height, 3, rgb);
  return out;
}

Bytes rawPng(uint32_t width, uint32_t height, int depth, int colorType, const uint8_t *raw, size_t rawSize,
             const uint8_t *palette, int paletteSize)
{
  Bytes out;
  const uint8_t signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
  collect(&out, const_cast<uint8_t *>(signature), 8);
  Bytes header;
  be32(header, width);
  be32(header, height);
  const uint8_t rest[5] = {uint8_t(depth), uint8_t(colorType), 0, 0, 0};
  collect(&header, const_cast<uint8_t *>(rest), 5);
  chunk(out, "IHDR", header.data(), header.size());
  if (palette != nullptr) {
    chunk(out, "PLTE", palette, size_t(paletteSize) * 3);
  }
  int packed = 0;
  unsigned char *z = stbi_zlib_compress(const_cast<uint8_t *>(raw), int(rawSize), &packed, 8);
  chunk(out, "IDAT", z, size_t(packed));
  STBIW_FREE(z);
  chunk(out, "IEND", nullptr, 0);
  return out;
}

} // namespace imageTests
