#include "forgedcc/render/output/files.h"
#include "forgedcc/render/environment.h"
#include "forgedcc/render/output/readable.h"

#include <cstdio>
#include <cstring>

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#endif

namespace forgedcc::render::output {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::Vector;

namespace {

FILE *openForWrite(const char *path)
{
#ifdef _WIN32
  wchar_t wide[1024];
  if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, 1024) <= 0) {
    return nullptr;
  }
  return _wfopen(wide, L"wb");
#else
  return fopen(path, "wb");
#endif
}

Status cantWrite(const char *path)
{
  return Status::error(StatusCode::Internal, (litestl::util::string("can't write ") + path).c_str());
}

Status checkFormat(const gpu::Readback &r, uint32_t bytesPerTexel, const char *what)
{
  if (r.width == 0 || r.height == 0 || r.bytesPerTexel != bytesPerTexel ||
      r.data.size() != size_t(r.width) * r.height * bytesPerTexel)
  {
    return Status::error(StatusCode::InvalidArgument,
                         (litestl::util::string("the frame has no ") + what + " output to write").c_str());
  }
  return Status();
}

/* @p channels floats a pixel, rows from the top; written from the bottom. */
Status writePfm(const char *path, uint32_t width, uint32_t height, int channels, const Vector<float> &pixels)
{
  FILE *f = openForWrite(path);
  if (f == nullptr) {
    return cantWrite(path);
  }
  fprintf(f, "%s\n%u %u\n-1.0\n", channels == 1 ? "Pf" : "PF", width, height);
  bool ok = true;
  for (uint32_t y = height; ok && y-- > 0;) {
    const size_t n = size_t(width) * channels;
    ok = fwrite(pixels.data() + size_t(y) * n, sizeof(float), n, f) == n;
  }
  ok = fclose(f) == 0 && ok;
  return ok ? Status() : cantWrite(path);
}

} // namespace

float halfToFloat(uint16_t h)
{
  const uint32_t sign = uint32_t(h & 0x8000) << 16;
  uint32_t exponent = (h >> 10) & 0x1f, mantissa = h & 0x3ff, bits;
  if (exponent == 0x1f) {
    bits = sign | 0x7f800000u | (mantissa << 13);
  }
  else if (exponent != 0) {
    bits = sign | ((exponent + 112) << 23) | (mantissa << 13);
  }
  else if (mantissa == 0) {
    bits = sign;
  }
  else {
    /* Subnormal: shift the mantissa up until its leading one is the implicit bit. */
    exponent = 113;
    while ((mantissa & 0x400) == 0) {
      mantissa <<= 1;
      exponent--;
    }
    bits = sign | (exponent << 23) | ((mantissa & 0x3ff) << 13);
  }
  float f;
  memcpy(&f, &bits, 4);
  return f;
}

Status writeDisplay(const char *path, const gpu::Readback &display, bool transparent)
{
  CDCC_TRY(checkFormat(display, 4, "display"));
  if (transparent) {
    return writePng(path, display.width, display.height, 4, display.data.data());
  }
  Vector<uint8_t> opaque = display.data;
  for (size_t i = 3; i < opaque.size(); i += 4) {
    opaque[int(i)] = 255;
  }
  return writePng(path, display.width, display.height, 4, opaque.data());
}

Status writeHdr(const char *path, const gpu::Readback &radiance, float scale, uint64_t *limited)
{
  const bool whole = radiance.bytesPerTexel == 16;
  CDCC_TRY(checkFormat(radiance, whole ? 16 : 8, "radiance"));
  const size_t n = size_t(radiance.width) * radiance.height;
  Vector<float> rgb;
  rgb.resize(n * 3);
  *limited = 0;
  const uint8_t *from = radiance.data.data();
  for (size_t i = 0; i < n; i++, from += radiance.bytesPerTexel) {
    bool atLimit = false;
    for (int c = 0; c < 3; c++) {
      float v;
      if (whole) {
        memcpy(&v, from + c * 4, 4);
      }
      else {
        uint16_t h;
        memcpy(&h, from + c * 2, 2);
        v = halfToFloat(h);
      }
      v *= scale;
      atLimit = atLimit || !(v < kRadianceLimit); /* true for NaN */
      rgb.data()[i * 3 + c] = v > 0.0f ? (v < kHalfMax ? v : kHalfMax) : 0.0f;
    }
    *limited += atLimit ? 1 : 0;
  }
  return writeHdrPixels(path, radiance.width, radiance.height, rgb.data());
}

Status writeDepth(const char *path, const gpu::Readback &depth)
{
  CDCC_TRY(checkFormat(depth, 4, "depth"));
  Vector<float> pixels;
  pixels.resize(int(depth.width * depth.height));
  memcpy(pixels.data(), depth.data.data(), depth.data.size());
  return writePfm(path, depth.width, depth.height, 1, pixels);
}

Status writeNormals(const char *path, const gpu::Readback &normals)
{
  CDCC_TRY(checkFormat(normals, 8, "normal"));
  const size_t n = size_t(normals.width) * normals.height;
  Vector<float> pixels;
  pixels.resize(int(n * 3));
  for (size_t i = 0; i < n; i++) {
    for (int c = 0; c < 3; c++) {
      uint16_t h;
      memcpy(&h, &normals.data[int(i * 8 + c * 2)], 2);
      pixels[int(i * 3 + c)] = halfToFloat(h);
    }
  }
  return writePfm(path, normals.width, normals.height, 3, pixels);
}

Status writeIds(const char *rawPath, const char *pngPath, const gpu::Readback &ids)
{
  CDCC_TRY(checkFormat(ids, 4, "id"));
  if (rawPath != nullptr && rawPath[0] != 0) {
    FILE *f = openForWrite(rawPath);
    if (f == nullptr) {
      return cantWrite(rawPath);
    }
    const bool ok = fwrite(ids.data.data(), 1, ids.data.size(), f) == ids.data.size();
    if (fclose(f) != 0 || !ok) {
      return cantWrite(rawPath);
    }
  }
  if (pngPath != nullptr && pngPath[0] != 0) {
    Vector<uint8_t> rgba = ids.data;
    for (size_t i = 3; i < rgba.size(); i += 4) {
      rgba[int(i)] = 255;
    }
    return writePng(pngPath, ids.width, ids.height, 4, rgba.data());
  }
  return Status();
}

Status writeIdColors(const char *path, const gpu::Readback &ids)
{
  CDCC_TRY(checkFormat(ids, 4, "id"));
  const size_t n = size_t(ids.width) * ids.height;
  Vector<uint32_t> values;
  values.resize(int(n));
  memcpy(values.data(), ids.data.data(), n * 4);
  const Vector<uint8_t> rgba = idColorPixels(values.data(), n);
  return writePng(path, ids.width, ids.height, 4, rgba.data());
}

Status writeFaceColors(const char *path, const gpu::Readback &ids, const gpu::Readback &faces)
{
  CDCC_TRY(checkFormat(ids, 4, "id"));
  CDCC_TRY(checkFormat(faces, 4, "face"));
  if (ids.width != faces.width || ids.height != faces.height) {
    return Status::error(StatusCode::Internal, "the face and id images differ in size");
  }
  const size_t n = size_t(ids.width) * ids.height;
  Vector<uint8_t> rgba;
  rgba.resize(int(n * 4));
  for (size_t i = 0; i < n; i++) {
    uint32_t id, face;
    memcpy(&id, ids.data.data() + i * 4, 4);
    memcpy(&face, faces.data.data() + i * 4, 4);
    const uint32_t c = faceColor(id, face);
    rgba[int(i * 4)] = uint8_t(c >> 16);
    rgba[int(i * 4 + 1)] = uint8_t(c >> 8);
    rgba[int(i * 4 + 2)] = uint8_t(c);
    rgba[int(i * 4 + 3)] = 255;
  }
  return writePng(path, ids.width, ids.height, 4, rgba.data());
}

Status writeDepthPng(const char *path, const gpu::Readback &depth, float *nearDepth, float *farDepth)
{
  CDCC_TRY(checkFormat(depth, 4, "depth"));
  const size_t n = size_t(depth.width) * depth.height;
  Vector<float> values;
  values.resize(int(n));
  memcpy(values.data(), depth.data.data(), n * 4);
  const DepthGrey g = depthGrey(values.data(), n);
  *nearDepth = g.nearDepth;
  *farDepth = g.farDepth;
  return writePng(path, depth.width, depth.height, 2, g.pixels.data());
}

} // namespace forgedcc::render::output
