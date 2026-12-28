/* What forgedcc::render gives back (host/render/result.h): reading its pixels, and its binding. */
#include "forgedcc/host/render/result.h"

#include "forgedcc/render/output/readable.h"
#include "forgedcc/render/view.h"

#include "litestl/util/alloc.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace forgedcc {

using litestl::math::double3;
using litestl::util::string;
using litestl::util::Vector;
namespace lbt = litestl::binding::types;

int32_t RenderResult::idAt(int32_t x, int32_t y) const
{
  if (x < 0 || y < 0 || x >= width || y >= height || idPixels.size() != size_t(width) * height) {
    return -1;
  }
  return int32_t(idPixels[y * width + x]);
}

litestl::util::string RenderResult::faceAt(int32_t x, int32_t y) const
{
  const size_t n = size_t(width) * height;
  if (x < 0 || y < 0 || x >= width || y >= height || facePixels.size() != n || idPixels.size() != n) {
    return litestl::util::string();
  }
  const uint32_t face = facePixels[y * width + x];
  if (face == 0) {
    return litestl::util::string();
  }
  const uint64_t key = faceKey(idPixels[y * width + x], face);
  const uint64_t *first = faceKeys.data(), *last = first + faceKeys.size();
  const uint64_t *at = std::lower_bound(first, last, key);
  return at != last && *at == key ? facePathList[int(at - first)] : litestl::util::string();
}

litestl::util::string RenderResult::instanceAt(int32_t x, int32_t y) const
{
  if (x < 0 || y < 0 || x >= width || y >= height || instancePixels.size() != size_t(width) * height) {
    return litestl::util::string();
  }
  const uint32_t copy = instancePixels[y * width + x];
  return copy == 0 || copy > instanceKeys.size() ? litestl::util::string() : instanceKeys[int(copy - 1)];
}

bool RenderResult::isCut(int32_t x, int32_t y) const
{
  const bool inside = x >= 0 && y >= 0 && x < width && y < height;
  return inside && cutPixels.size() == size_t(width) * height && cutPixels[y * width + x] != 0;
}

double RenderResult::colorAt(int32_t x, int32_t y) const
{
  if (x < 0 || y < 0 || x >= width || y >= height || displayPixels.size() != size_t(width) * height) {
    return -1.0;
  }
  return double(displayPixels[y * width + x]);
}

double RenderResult::depthAt(int32_t x, int32_t y) const
{
  if (x < 0 || y < 0 || x >= width || y >= height || depthPixels.size() != size_t(width) * height) {
    return -1.0;
  }
  return depthPixels[y * width + x];
}

string RenderResult::objectOf(int32_t id) const
{
  for (int i = 0; i < int(idList.size()); i++) {
    if (idList[i] == id) {
      return objectList[i];
    }
  }
  return string();
}

string RenderResult::idColor(int32_t id) const
{
  char text[8];
  snprintf(text, sizeof(text), "#%06x", id > 0 ? render::output::idColor(uint32_t(id)) : 0u);
  return string(text);
}

Vector<string> RenderResult::legend() const
{
  Vector<string> lines;
  if (idPixels.size() != size_t(width) * height || idPixels.size() == 0) {
    return lines;
  }
  int32_t largest = 0;
  for (int32_t id : idList) {
    largest = id > largest ? id : largest;
  }
  Vector<uint8_t> seen;
  seen.resize(largest + 1);
  memset(seen.data(), 0, seen.size());
  for (uint32_t id : idPixels) {
    if (id <= uint32_t(largest)) {
      seen[int(id)] = 1;
    }
  }
  for (int i = 0; i < int(idList.size()); i++) {
    const int32_t id = idList[i];
    if (id > 0 && seen[id]) {
      char head[32];
      snprintf(head, sizeof(head), " %d ", int(id));
      lines.append(idColor(id) + head + objectList[i]);
    }
  }
  return lines;
}

double3 RenderResult::normalAt(int32_t x, int32_t y) const
{
  if (x < 0 || y < 0 || x >= width || y >= height || normalPixels.size() != size_t(width) * height * 3) {
    return double3(0.0, 0.0, 0.0);
  }
  const float *n = normalPixels.data() + (size_t(y) * width + x) * 3;
  /* Between the corners of a triangle with smooth normals, the picture's own is shorter than 1. */
  const double length = std::sqrt(double(n[0]) * n[0] + double(n[1]) * n[1] + double(n[2]) * n[2]);
  const double scale = length > 0.0 ? 1.0 / length : 0.0;
  return double3(n[0] * scale, n[1] * scale, n[2] * scale);
}

string RenderResult::tileAt(int32_t x, int32_t y) const
{
  for (const Tile &t : tiles) {
    if (x >= t.x && y >= t.y && x < t.x + t.width && y < t.y + t.height) {
      return t.view;
    }
  }
  return string();
}

double3 RenderResult::positionAt(int32_t x, int32_t y) const
{
  const double depth = depthAt(x, y);
  render::RenderCamera c;
  uint32_t w = uint32_t(width), h = uint32_t(height);
  double px = x + 0.5, py = y + 0.5;
  bool camera = hasCamera;
  c.projection = orthographic ? render::Projection::Orthographic : render::Projection::Perspective;
  c.world = render::Mat4d::fromColumns(cameraWorld);
  c.fovY = fovY;
  c.orthoHeight = orthoHeight;
  /* In a sheet, the tile's own camera, over the tile's pixels. */
  for (const Tile &t : tiles) {
    if (x >= t.x && y >= t.y && x < t.x + t.width && y < t.y + t.height) {
      c.projection = t.orthographic ? render::Projection::Orthographic : render::Projection::Perspective;
      c.world = render::Mat4d::fromColumns(t.cameraWorld);
      c.fovY = t.fovY;
      c.orthoHeight = t.orthoHeight;
      w = uint32_t(t.width), h = uint32_t(t.height);
      px -= t.x, py -= t.y;
      camera = true;
    }
  }
  if (depth <= 0.0 || !camera) {
    return double3(0.0, 0.0, 0.0);
  }
  /* The depth is the distance along the view direction, from the camera's plane (render/shaders/mesh.slang). */
  const render::Ray ray = render::pixelRay(c, w, h, px, py);
  const double3 forward = c.world.direction(double3(0.0, 0.0, -1.0));
  const double along = ray.direction[0] * forward[0] + ray.direction[1] * forward[1] + ray.direction[2] * forward[2];
  const double t = depth / along;
  return double3(ray.origin[0] + ray.direction[0] * t, ray.origin[1] + ray.direction[1] * t,
                 ray.origin[2] + ray.direction[2] * t);
}

bool RenderResult::hit(int32_t x, int32_t y) const
{
  if (idAt(x, y) >= 0) {
    return idAt(x, y) > 0;
  }
  if (depthAt(x, y) >= 0.0) {
    return depthAt(x, y) > 0.0;
  }
  const double3 n = normalAt(x, y);
  return n[0] != 0.0 || n[1] != 0.0 || n[2] != 0.0;
}

const lbt::Struct<RenderResult> *RenderResult::defineBindings()
{
  static lbt::Struct<RenderResult> *st = nullptr;
  if (!st) {
    litestl::alloc::PermanentGuard guard;
    st = new lbt::Struct<RenderResult>("forgedcc::RenderResult", sizeof(RenderResult));
    BIND_STRUCT_COPY_CONSTRUCTOR(st);
    BIND_STRUCT_MEMBER(st, status);
    BIND_STRUCT_MEMBER(st, adapter);
    BIND_STRUCT_MEMBER(st, width);
    BIND_STRUCT_MEMBER(st, height);
    BIND_STRUCT_MEMBER(st, objectsDrawn);
    BIND_STRUCT_MEMBER(st, objectsWritten);
    BIND_STRUCT_MEMBER(st, meshesUploaded);
    BIND_STRUCT_MEMBER(st, imagesUploaded);
    BIND_STRUCT_MEMBER(st, bytesUploaded);
    BIND_STRUCT_MEMBER(st, lists);
    BIND_STRUCT_MEMBER(st, listsCulled);
    BIND_STRUCT_MEMBER(st, bundlesEncoded);
    BIND_STRUCT_MEMBER(st, castGroups);
    BIND_STRUCT_MEMBER(st, castersDrawn);
    BIND_STRUCT_MEMBER(st, shadowMaps);
    BIND_STRUCT_MEMBER(st, sunShadowMaps);
    BIND_STRUCT_MEMBER(st, shadowedLights);
    BIND_STRUCT_MEMBER(st, samples);
    BIND_STRUCT_MEMBER(st, programsPending);
    BIND_STRUCT_MEMBER(st, programsFailed);
    BIND_STRUCT_MEMBER(st, programsCompiled);
    BIND_STRUCT_MEMBER(st, scatterObjects);
    BIND_STRUCT_MEMBER(st, networksKept);
    BIND_STRUCT_MEMBER(st, networksRefilled);
    BIND_STRUCT_MEMBER(st, networksCompiled);
    BIND_STRUCT_MEMBER(st, compileMs);
    BIND_STRUCT_MEMBER(st, meshesBuilt);
    BIND_STRUCT_MEMBER(st, objectsSkipped);
    BIND_STRUCT_MEMBER(st, facesSkipped);
    BIND_STRUCT_MEMBER(st, lights);
    BIND_STRUCT_MEMBER(st, cameras);
    BIND_STRUCT_MEMBER(st, lightsFrom);
    BIND_STRUCT_MEMBER(st, cameraFrom);
    BIND_STRUCT_MEMBER(st, cameraEye);
    BIND_STRUCT_MEMBER(st, cameraTarget);
    BIND_STRUCT_MEMBER(st, cameraUp);
    BIND_STRUCT_MEMBER(st, orthographic);
    BIND_STRUCT_MEMBER(st, fovY);
    BIND_STRUCT_MEMBER(st, orthoHeight);
    BIND_STRUCT_MEMBER(st, nearClip);
    BIND_STRUCT_MEMBER(st, farClip);
    BIND_STRUCT_MEMBER(st, ev100);
    BIND_STRUCT_MEMBER(st, hdrToNits);
    BIND_STRUCT_MEMBER(st, backFacePixels);
    BIND_STRUCT_MEMBER(st, aoRadius);
    BIND_STRUCT_MEMBER(st, depthPngNear);
    BIND_STRUCT_MEMBER(st, depthPngFar);
    BIND_STRUCT_MEMBER(st, startMs);
    BIND_STRUCT_MEMBER(st, generateMs);
    BIND_STRUCT_MEMBER(st, extractMs);
    BIND_STRUCT_MEMBER(st, renderMs);
    BIND_STRUCT_MEMBER(st, writeMs);
    BIND_STRUCT_MEMBER(st, totalMs);
    BIND_STRUCT_MEMBER(st, cutMs);
    BIND_STRUCT_MEMBER(st, gatherMs);
    BIND_STRUCT_MEMBER(st, gatherRays);
    BIND_STRUCT_MEMBER(st, cutAreaCount);
    BIND_STRUCT_MEMBER(st, overlapCount);
    BIND_STRUCT_METHOD(st, ids, MARGS());
    BIND_STRUCT_METHOD(st, passes, MARGS());
    BIND_STRUCT_METHOD(st, warningCount, MARGS());
    BIND_STRUCT_METHOD(st, warning, MARGS("i"));
    BIND_STRUCT_METHOD(st, idAt, MARGS("x", "y"));
    BIND_STRUCT_METHOD(st, depthAt, MARGS("x", "y"));
    BIND_STRUCT_METHOD(st, colorAt, MARGS("x", "y"));
    BIND_STRUCT_METHOD(st, objectOf, MARGS("id"));
    BIND_STRUCT_METHOD(st, idColor, MARGS("id"));
    BIND_STRUCT_METHOD(st, legend, MARGS());
    BIND_STRUCT_METHOD(st, normalAt, MARGS("x", "y"));
    BIND_STRUCT_METHOD(st, positionAt, MARGS("x", "y"));
    BIND_STRUCT_METHOD(st, hit, MARGS("x", "y"));
    BIND_STRUCT_METHOD(st, tileAt, MARGS("x", "y"));
    BIND_STRUCT_METHOD(st, faceAt, MARGS("x", "y"));
    BIND_STRUCT_METHOD(st, instanceAt, MARGS("x", "y"));
    BIND_STRUCT_METHOD(st, isCut, MARGS("x", "y"));
    BIND_STRUCT_METHOD(st, cutAreas, MARGS());
    BIND_STRUCT_METHOD(st, overlaps, MARGS());
  }
  return st;
}

} // namespace forgedcc
