/* What forgedcc::render gives back (host/render/result.h): reading its pixels, and its binding. */
#include "forgedcc/host/render/result.h"

#include "litestl/util/alloc.h"

namespace forgedcc {

using litestl::util::string;
namespace lbt = litestl::binding::types;

int32_t RenderResult::idAt(int32_t x, int32_t y) const
{
  if (x < 0 || y < 0 || x >= width || y >= height || idPixels.size() != size_t(width) * height) {
    return -1;
  }
  return int32_t(idPixels[y * width + x]);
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
    BIND_STRUCT_MEMBER(st, bytesUploaded);
    BIND_STRUCT_MEMBER(st, lists);
    BIND_STRUCT_MEMBER(st, listsCulled);
    BIND_STRUCT_MEMBER(st, bundlesEncoded);
    BIND_STRUCT_MEMBER(st, programsPending);
    BIND_STRUCT_MEMBER(st, programsFailed);
    BIND_STRUCT_MEMBER(st, programsCompiled);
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
    BIND_STRUCT_MEMBER(st, startMs);
    BIND_STRUCT_MEMBER(st, extractMs);
    BIND_STRUCT_MEMBER(st, renderMs);
    BIND_STRUCT_MEMBER(st, writeMs);
    BIND_STRUCT_MEMBER(st, totalMs);
    BIND_STRUCT_METHOD(st, ids, MARGS());
    BIND_STRUCT_METHOD(st, passes, MARGS());
    BIND_STRUCT_METHOD(st, warningCount, MARGS());
    BIND_STRUCT_METHOD(st, warning, MARGS("i"));
    BIND_STRUCT_METHOD(st, idAt, MARGS("x", "y"));
    BIND_STRUCT_METHOD(st, depthAt, MARGS("x", "y"));
    BIND_STRUCT_METHOD(st, colorAt, MARGS("x", "y"));
    BIND_STRUCT_METHOD(st, objectOf, MARGS("id"));
  }
  return st;
}

} // namespace forgedcc
