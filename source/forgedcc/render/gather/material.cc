#include "forgedcc/render/gather/material.h"

#include "forgedcc/render/gather/sampling.h"
#include "forgedcc/render/images/decode.h"

#include <algorithm>
#include <cstring>

namespace forgedcc::render::gather {

namespace {

/* The last part that starts at or before it. Parts without triangles start where the next one does, so they are
 * never the last. */
int partOf(const RenderMesh &mesh, uint32_t triangle)
{
  int from = 0, to = int(mesh.parts.size());
  while (to - from > 1) {
    const int middle = (from + to) / 2;
    (mesh.parts[middle].firstIndex <= triangle * 3 ? from : to) = middle;
  }
  return from;
}

} // namespace

const RenderMaterial &materialOfCopy(const RenderWorld &world, uint32_t object, int32_t first, const RenderMesh &mesh,
                                     uint32_t triangle)
{
  return first < 0 ? world.objects[int(object)].material : world.partMaterials[first + partOf(mesh, triangle)];
}

const RenderMaterial &materialOfTriangle(const RenderWorld &world, uint32_t object, const RenderMesh &mesh,
                                         uint32_t triangle)
{
  const RenderObject &o = world.objects[int(object)];
  if (o.partMaterials < 0) {
    return o.material;
  }
  return world.partMaterials[o.partMaterials + partOf(mesh, triangle)];
}

namespace {

using images::DecodedImage;
using images::PixelFormat;

constexpr size_t kMostPixels = 65536;

double linear(double srgb)
{
  return srgb <= 0.04045 ? srgb / 12.92 : std::pow((srgb + 0.055) / 1.055, 2.4);
}

/* A half float that is finite and not below 0, as decoded images have them. */
double fromHalf(uint16_t h)
{
  const int exponent = h >> 10 & 31, digits = h & 1023;
  return exponent == 0 ? std::ldexp(digits, -24) : std::ldexp(digits + 1024, exponent - 25);
}

/* Weighted by alpha where the pixels are multiplied by it. */
double3 meanColor(const DecodedImage *image)
{
  if (image == nullptr || image->width == 0 || image->height == 0) {
    return double3(1.0, 0.0, 1.0);
  }
  const size_t pixels = size_t(image->width) * image->height, count = (std::min)(pixels, kMostPixels);
  const size_t stride = image->format == PixelFormat::Rgba16Float ? 8 : 4;
  double sum[4] = {0.0, 0.0, 0.0, 0.0};
  for (size_t i = 0; i < count; i++) {
    size_t at = i;
    if (pixels > kMostPixels) {
      double x, y;
      evenPoint(int(i), 0.0, 0.0, &x, &y);
      at = size_t(y * image->height) * image->width + size_t(x * image->width);
    }
    const uint8_t *p = image->pixels.data() + at * stride;
    for (int c = 0; c < 4; c++) {
      if (image->format == PixelFormat::Rgba16Float) {
        uint16_t half;
        memcpy(&half, p + 2 * c, sizeof(half));
        sum[c] += fromHalf(half);
      }
      else {
        const double v = p[c] / 255.0;
        sum[c] += image->format == PixelFormat::Rgba8Srgb && c < 3 ? linear(v) : v;
      }
    }
  }
  const double weight = image->premultiplied ? sum[3] : double(count);
  return weight > 0.0 ? double3(sum[0], sum[1], sum[2]) * (1.0 / weight) : double3(0.0, 0.0, 0.0);
}

float3 colorOf(const RenderShader &shader, const AverageColor &average)
{
  if (average.image < 0 || average.image >= int32_t(shader.images.size())) {
    return average.color;
  }
  return narrow(wide(average.color) * meanColor(shader.images[average.image].pixels));
}

} // namespace

NetworkColors::NetworkColors(const RenderWorld &world)
{
  for (const RenderShader &shader : world.shaders) {
    Entry e;
    e.knownBase = shader.averageBaseColor.known;
    e.knownEmission = shader.averageEmission.known;
    e.base = e.knownBase ? colorOf(shader, shader.averageBaseColor) : e.base;
    e.emission = e.knownEmission ? colorOf(shader, shader.averageEmission) : e.emission;
    entries_.append(e);
  }
}

Surface surfaceOf(const RenderWorld &world, const NetworkColors &networks, const RenderMaterial &material)
{
  const NetworkColors::Entry *network = networks.of(material);
  const float3 &base = network != nullptr && network->knownBase ? network->base : material.baseColor;
  const float3 &emission = network != nullptr && network->knownEmission ? network->emission : material.emission;
  Surface s;
  for (int k = 0; k < 3; k++) {
    s.reflects[k] = (std::min)(1.0f, (std::max)(0.0f, base[k]));
    s.glows[k] = (std::max)(0.0f, emission[k]) * world.shading.exposure;
  }
  s.glow = (s.glows[0] + s.glows[1] + s.glows[2]) / 3.0f;
  return s;
}

} // namespace forgedcc::render::gather
