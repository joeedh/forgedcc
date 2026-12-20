#include "forgedcc/render/images/decode.h"

#include "forgedcc/render/environment.h"
#include "forgedcc/render/images/stb_decode.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace forgedcc::render::images {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;

namespace {

/* The decoder's memory beyond the pixels': its tables and the rounding up to whole blocks. */
constexpr size_t kDecoderSlack = size_t(16) << 20;

Status damaged(const char *why)
{
  return Status::error(StatusCode::InvalidArgument, why);
}

uint32_t le(const uint8_t *p, int bytes)
{
  uint32_t v = 0;
  for (int i = 0; i < bytes; i++) {
    v |= uint32_t(p[i]) << (8 * i);
  }
  return v;
}

uint32_t be32(const uint8_t *p)
{
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

/* Whether a PNG's chunks are whole up to its last one, IEND. */
bool pngEnds(const uint8_t *d, size_t n)
{
  for (size_t at = 8; n >= 12 && at <= n - 12;) {
    const uint64_t length = be32(d + at);
    if (length > n - at - 12) {
      return false;
    }
    if (memcmp(d + at + 4, "IEND", 4) == 0) {
      return true;
    }
    at += size_t(length) + 12;
  }
  return false;
}

/* stb_image fills in what a cut-off JPEG lacks, so look for the end marker (FFD9) after the last scan's start (FFDA).
 * Neither can be among a scan's own bytes, where FF is followed by 00 or a restart marker. */
bool jpegEnds(const uint8_t *d, size_t n)
{
  for (size_t i = n; i >= 2; i--) {
    if (d[i - 2] == 0xff && d[i - 1] == 0xd9) {
      return true;
    }
    if (d[i - 2] == 0xff && d[i - 1] == 0xda) {
      return false;
    }
  }
  return false;
}

/* Likewise for a BMP, whose rows are all there or not. stb_image reads no compressed ones. */
bool bmpEnds(const uint8_t *d, size_t n, uint32_t width, uint32_t height)
{
  if (n < 30) {
    return false;
  }
  const uint64_t bits = le(d + 14, 4) == 12 ? le(d + 24, 2) : le(d + 28, 2);
  const uint64_t row = (uint64_t(width) * bits + 31) / 32 * 4;
  return uint64_t(le(d + 10, 4)) + row * height <= n;
}

Status checkSide(uint32_t width, uint32_t height, const DecodeLimits &limits)
{
  if (width > limits.maxSide || height > limits.maxSide) {
    char text[200];
    snprintf(text, sizeof(text), "it is %ux%u; the largest side that can be drawn is %u", width, height, limits.maxSide);
    return Status::error(StatusCode::OutOfRange, text);
  }
  return Status();
}

Status checkSize(uint32_t width, uint32_t height, PixelFormat format, const DecodeLimits &limits)
{
  CDCC_TRY(checkSide(width, height, limits));
  const uint64_t bytes = textureBytes(width, height, format);
  if (bytes > limits.maxTextureBytes) {
    char text[200];
    snprintf(text, sizeof(text), "it is %ux%u and takes %llu MiB on the GPU; the most is %llu", width, height,
             (unsigned long long)(bytes >> 20), (unsigned long long)(limits.maxTextureBytes >> 20));
    return Status::error(StatusCode::OutOfRange, text);
  }
  return Status();
}

float fromSrgb(float v)
{
  return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
}

void putHalf(uint8_t *out, float v)
{
  const uint16_t h = floatToHalf(v < kHalfMax ? v : kHalfMax);
  memcpy(out, &h, 2);
}

Result<DecodedImage> decodeHdr(const uint8_t *data, size_t size, const DecodeLimits &limits)
{
  DecodedImage out;
  CDCC_TRY(readHdrSize(data, size, &out.width, &out.height));
  out.format = PixelFormat::Rgba16Float;
  CDCC_TRY(checkSize(out.width, out.height, out.format, limits));
  Result<HdrImage> image = readHdr(data, size);
  CDCC_TRY(image.status());
  const size_t count = size_t(out.width) * out.height;
  out.pixels.resize(count * 8);
  for (size_t i = 0; i < count; i++) {
    for (int c = 0; c < 3; c++) {
      putHalf(out.pixels.data() + i * 8 + c * 2, image->rgb.data()[i * 3 + c]);
    }
    putHalf(out.pixels.data() + i * 8 + 6, 1.0f);
  }
  return out;
}

/* Whether any pixel's alpha is below the largest. */
template <class T> bool transparent(const T *pixels, size_t count)
{
  for (size_t i = 0; i < count; i++) {
    if (pixels[i * 4 + 3] != T(~T(0))) {
      return true;
    }
  }
  return false;
}

template <class T> void toHalf(const T *in, size_t count, bool srgb, bool premultiply, uint8_t *out)
{
  /* Every value's color, worked out once. */
  const size_t values = size_t(T(~T(0))) + 1;
  litestl::util::Vector<float> table;
  table.resize(values);
  for (size_t v = 0; v < values; v++) {
    const float x = float(v) / float(values - 1);
    table.data()[v] = srgb ? fromSrgb(x) : x;
  }
  for (size_t i = 0; i < count; i++) {
    const float alpha = float(in[i * 4 + 3]) / float(values - 1);
    for (int c = 0; c < 3; c++) {
      putHalf(out + i * 8 + c * 2, table.data()[in[i * 4 + c]] * (premultiply ? alpha : 1.0f));
    }
    putHalf(out + i * 8 + 6, alpha);
  }
}

} // namespace

uint32_t bytesPerPixel(PixelFormat format)
{
  return format == PixelFormat::Rgba16Float ? 8 : 4;
}

uint64_t textureBytes(uint32_t width, uint32_t height, PixelFormat format)
{
  uint64_t pixels = 0;
  for (;;) {
    pixels += uint64_t(width) * height;
    if (width <= 1 && height <= 1) {
      return pixels * bytesPerPixel(format);
    }
    width = width > 1 ? width / 2 : 1;
    height = height > 1 ? height / 2 : 1;
  }
}

Result<DecodedImage> decodeImage(const uint8_t *data, size_t size, ColorSpace space, const DecodeLimits &limits)
{
  if (size >= 2 && data[0] == '#' && data[1] == '?') {
    return decodeHdr(data, size, limits);
  }
  if (size > size_t(INT32_MAX)) {
    return Status::error(StatusCode::OutOfRange, "the file is over 2 GiB");
  }
  stb::Info info;
  const char *why = "";
  const bool jpeg = size >= 2 && data[0] == 0xff && data[1] == 0xd8;
  const bool bmp = size >= 2 && data[0] == 'B' && data[1] == 'M';
  const bool png = size >= 4 && data[0] == 0x89 && memcmp(data + 1, "PNG", 3) == 0;
  if (!jpeg && !bmp && !png) {
    return Status::error(StatusCode::Unsupported, "it isn't a PNG, JPEG, BMP or Radiance .hdr file");
  }
  /* stb_image fails on a very large PNG without saying that it is the size. */
  if (png && size >= 24 && memcmp(data + 12, "IHDR", 4) == 0) {
    CDCC_TRY(checkSide(be32(data + 16), be32(data + 20), limits));
  }
  if (!stb::readInfo(data, size, &info, &why)) {
    return damaged("its header is damaged, or of a kind that isn't read"); /* stb_image's reason is the last format's */
  }
  DecodedImage out;
  out.width = info.width;
  out.height = info.height;
  out.format = info.sixteenBit        ? PixelFormat::Rgba16Float
               : space == ColorSpace::Srgb ? PixelFormat::Rgba8Srgb
                                           : PixelFormat::Rgba8;
  CDCC_TRY(checkSize(out.width, out.height, out.format, limits));
  if ((png && !pngEnds(data, size)) || (jpeg && !jpegEnds(data, size)) ||
      (bmp && !bmpEnds(data, size, out.width, out.height)))
  {
    return damaged("the file is cut off");
  }

  const size_t count = size_t(out.width) * out.height;
  const size_t decoded = count * (info.sixteenBit ? 8 : 4);
  void *pixels = stb::decode(data, size, info.sixteenBit, decoded * 6 + size * 4 + kDecoderSlack, &why);
  if (pixels == nullptr) {
    return damaged(why);
  }
  const uint8_t *eight = static_cast<const uint8_t *>(pixels);
  const uint16_t *sixteen = static_cast<const uint16_t *>(pixels);
  out.premultiplied = space != ColorSpace::Data &&
                      (info.sixteenBit ? transparent(sixteen, count) : transparent(eight, count));
  if (out.premultiplied) {
    out.format = PixelFormat::Rgba16Float;
  }
  /* Transparency doubles an 8-bit image's size, which the header didn't say. */
  const Status fits = checkSize(out.width, out.height, out.format, limits);
  if (!fits.ok()) {
    stb::release(pixels);
    return fits;
  }
  out.pixels.resize(count * bytesPerPixel(out.format));
  if (info.sixteenBit) {
    toHalf(sixteen, count, space == ColorSpace::Srgb, out.premultiplied, out.pixels.data());
  }
  else if (out.premultiplied) {
    toHalf(eight, count, space == ColorSpace::Srgb, true, out.pixels.data());
  }
  else {
    memcpy(out.pixels.data(), eight, count * 4);
  }
  stb::release(pixels);
  return out;
}

} // namespace forgedcc::render::images
