/* forgedcc::compareRenders (host/render/compare.h): what changed between two renders, and its binding. */
#include "forgedcc/host/render/compare.h"

#include "forgedcc/render/output/files.h"

#include "litestl/util/alloc.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace forgedcc {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;
namespace lbt = litestl::binding::types;

namespace {

constexpr double kDepthTolerance = 1e-5;
constexpr double kNormalTolerance = 1e-3;
enum Kind : uint8_t { kSame = 0, kChanged = 1, kShaded = 2 };

const char *nth(int i)
{
  return i == 0 ? "first" : "second";
}

Status missing(int i, const char *what, const char *setting)
{
  char text[160];
  snprintf(text, sizeof(text), "The %s render has no %s. Set `%s = true`.", nth(i), what, setting);
  return Status::error(StatusCode::FailedPrecondition, text);
}

bool sameCamera(const RenderResult &a, const RenderResult &b)
{
  for (int i = 0; i < 16; i++) {
    if (a.cameraWorld[i] != b.cameraWorld[i]) {
      return false;
    }
  }
  return a.orthographic == b.orthographic && a.fovY == b.fovY && a.orthoHeight == b.orthoHeight &&
         a.nearClip == b.nearClip && a.farClip == b.farClip;
}

/* Gives each name a code, equal for equal names across both renders: names[side][i] gets codes[side][i]. Code 0 is
 * the empty name. */
void codeNames(const Vector<string> *names[2], Vector<string> *table, Vector<int32_t> codes[2])
{
  struct Entry {
    const char *name;
    int side, index;
  };
  Vector<Entry> all;
  for (int side = 0; side < 2; side++) {
    codes[side].resize(names[side]->size());
    for (int i = 0; i < int(names[side]->size()); i++) {
      all.append(Entry{(*names[side])[i].c_str(), side, i});
    }
  }
  std::sort(all.data(), all.data() + all.size(),
            [](const Entry &a, const Entry &b) { return strcmp(a.name, b.name) < 0; });
  table->append(string());
  for (int i = 0; i < int(all.size()); i++) {
    const Entry &e = all[i];
    if (e.name[0] != '\0' && strcmp(e.name, table->last().c_str()) != 0) {
      table->append(string(e.name));
    }
    codes[e.side][e.index] = e.name[0] == '\0' ? 0 : int32_t(table->size()) - 1;
  }
}

/* Each pixel's object code: its id's name. An id not in the table gets a code of its own, never equal to another. */
Vector<int32_t> objectCodes(const RenderResult &r, const Vector<int32_t> &codes, int side)
{
  int32_t largest = 0;
  for (int32_t id : r.idList) {
    largest = std::max(largest, id);
  }
  Vector<int32_t> byId;
  byId.resize(largest + 1);
  for (int i = 0; i <= largest; i++) {
    byId[i] = -1;
  }
  byId[0] = 0;
  for (int i = 0; i < int(r.idList.size()); i++) {
    if (r.idList[i] > 0) {
      byId[r.idList[i]] = codes[i];
    }
  }
  Vector<int32_t> out;
  out.resize(r.idPixels.size());
  for (int i = 0; i < int(r.idPixels.size()); i++) {
    const uint32_t id = r.idPixels[i];
    const int32_t code = id <= uint32_t(largest) ? byId[int(id)] : -1;
    out[i] = code >= 0 ? code : -2 - side;
  }
  return out;
}

/* Each pixel's face code, by the face's path; 0 for no face. A number with no path gets a code of its own. */
Vector<int32_t> faceCodes(const RenderResult &r, const Vector<int32_t> &codes, int side)
{
  Vector<int32_t> out;
  out.resize(r.facePixels.size());
  const uint64_t *first = r.faceKeys.data(), *last = first + r.faceKeys.size();
  for (int i = 0; i < int(r.facePixels.size()); i++) {
    const uint32_t face = r.facePixels[i];
    if (face == 0) {
      out[i] = 0;
      continue;
    }
    const uint64_t key = RenderResult::faceKey(r.idPixels[i], face);
    const uint64_t *at = std::lower_bound(first, last, key);
    out[i] = at != last && *at == key ? codes[int(at - first)] : -2 - side;
  }
  return out;
}

bool depthMoved(float a, float b)
{
  return std::fabs(double(a) - double(b)) > kDepthTolerance * std::max(std::fabs(double(a)), std::fabs(double(b)));
}

bool normalMoved(const float *a, const float *b)
{
  return std::fabs(a[0] - b[0]) > kNormalTolerance || std::fabs(a[1] - b[1]) > kNormalTolerance ||
         std::fabs(a[2] - b[2]) > kNormalTolerance;
}

/* What compareRenders refuses: a failed render, a sheet, other sizes or cameras, ids or depth missing, and faces,
 * normals or the picture in one result only. */
Status checkPair(const RenderResult *r[2])
{
  for (int i = 0; i < 2; i++) {
    if (!r[i]->status.ok()) {
      char text[512];
      snprintf(text, sizeof(text), "The %s render failed: %s", nth(i), r[i]->status.message());
      return Status::error(StatusCode::FailedPrecondition, text);
    }
    if (r[i]->tiles.size() > 0) {
      char text[160];
      snprintf(text, sizeof(text), "The %s render is a sheet of %d views. Render one view to compare it.", nth(i),
               int(r[i]->tiles.size()));
      return Status::error(StatusCode::FailedPrecondition, text);
    }
  }
  if (r[0]->width != r[1]->width || r[0]->height != r[1]->height) {
    char text[160];
    snprintf(text, sizeof(text), "The two renders have different sizes: %d × %d and %d × %d.", int(r[0]->width),
             int(r[0]->height), int(r[1]->width), int(r[1]->height));
    return Status::error(StatusCode::FailedPrecondition, text);
  }
  if (!r[0]->hasCamera || !r[1]->hasCamera || !sameCamera(*r[0], *r[1])) {
    return Status::error(StatusCode::FailedPrecondition,
                         "The two renders have different cameras. Set the second with useCameraOf(first).");
  }
  const size_t n = size_t(r[0]->width) * r[0]->height;
  for (int i = 0; i < 2; i++) {
    if (r[i]->idPixels.size() != n) {
      return missing(i, "ids", "ids");
    }
    if (r[i]->depthPixels.size() != n) {
      return missing(i, "depth", "depth");
    }
  }
  struct Optional {
    size_t size0, size1, want;
    const char *what, *setting;
  };
  const Optional optional[3] = {
      {r[0]->facePixels.size(), r[1]->facePixels.size(), n, "faces", "faces"},
      {r[0]->normalPixels.size(), r[1]->normalPixels.size(), n * 3, "normals", "normals"},
      {r[0]->displayPixels.size(), r[1]->displayPixels.size(), n, "picture", "picture"},
  };
  for (const Optional &o : optional) {
    if ((o.size0 == o.want) != (o.size1 == o.want)) {
      return missing(o.size0 == o.want ? 1 : 0, o.what, o.setting);
    }
  }
  return Status();
}

} // namespace

RenderDifference compareRenders(const RenderResult &before, const RenderResult &after)
{
  RenderDifference d;
  const RenderResult *r[2] = {&before, &after};
  d.status = checkPair(r);
  if (!d.status.ok()) {
    return d;
  }
  const int w = before.width, h = before.height, n = w * h;
  const bool faces = before.facePixels.size() == size_t(n);
  const bool normals = before.normalPixels.size() == size_t(n) * 3;
  const bool picture = before.displayPixels.size() == size_t(n);

  /* Objects, then faces, as codes equal for equal names. */
  Vector<string> objectTable, faceTable;
  Vector<int32_t> objectCode[2], faceCode[2], objectPixel[2], facePixel[2];
  const Vector<string> *objectNames[2] = {&before.objectList, &after.objectList};
  codeNames(objectNames, &objectTable, objectCode);
  const Vector<string> *faceNames[2] = {&before.facePathList, &after.facePathList};
  codeNames(faceNames, &faceTable, faceCode);
  for (int side = 0; side < 2; side++) {
    objectPixel[side] = objectCodes(*r[side], objectCode[side], side);
    if (faces) {
      facePixel[side] = faceCodes(*r[side], faceCode[side], side);
    }
  }

  Vector<uint8_t> objectSeen, faceSeen;
  objectSeen.resize(objectTable.size());
  faceSeen.resize(faceTable.size());
  memset(objectSeen.data(), 0, objectSeen.size());
  memset(faceSeen.data(), 0, faceSeen.size());
  d.kinds.resize(n);
  for (int i = 0; i < n; i++) {
    bool changed = objectPixel[0][i] != objectPixel[1][i] || depthMoved(before.depthPixels[i], after.depthPixels[i]);
    changed = changed || (faces && facePixel[0][i] != facePixel[1][i]);
    changed = changed || (normals && normalMoved(&before.normalPixels[i * 3], &after.normalPixels[i * 3]));
    if (!changed) {
      const bool shaded = picture && before.displayPixels[i] != after.displayPixels[i];
      d.kinds[i] = shaded ? kShaded : kSame;
      d.shadedPixels += shaded ? 1 : 0;
      continue;
    }
    d.kinds[i] = kChanged;
    const int x = i % w, y = i / w;
    if (d.changedPixels++ == 0) {
      d.left = d.right = x;
      d.top = d.bottom = y;
    }
    d.left = std::min(d.left, x), d.right = std::max(d.right, x);
    d.top = std::min(d.top, y), d.bottom = std::max(d.bottom, y);
    for (int side = 0; side < 2; side++) {
      const int32_t o = objectPixel[side][i];
      if (o > 0) {
        objectSeen[o] = 1;
      }
      const int32_t f = faces ? facePixel[side][i] : 0;
      if (f > 0) {
        faceSeen[f] = 1;
      }
    }
  }
  /* The tables are sorted, so the lists are too. */
  for (int i = 1; i < int(objectTable.size()); i++) {
    if (objectSeen[i]) {
      d.objectList.append(objectTable[i]);
    }
  }
  for (int i = 1; i < int(faceTable.size()); i++) {
    if (faceSeen[i]) {
      d.faceList.append(faceTable[i]);
    }
  }
  d.same = d.changedPixels == 0;
  d.width = w;
  d.height = h;
  if (picture) {
    d.picture = after.displayPixels;
  }
  return d;
}

Status RenderDifference::writePicture(const string &path) const
{
  if (!status.ok()) {
    return Status::error(StatusCode::FailedPrecondition, "The comparison failed, so it has no picture.");
  }
  if (picture.size() != size_t(width) * height || width == 0) {
    return Status::error(StatusCode::FailedPrecondition,
                         "The renders compared have no picture. Set `picture = true` for both.");
  }
  Vector<uint8_t> rgba;
  rgba.resize(picture.size() * 4);
  for (int i = 0; i < int(picture.size()); i++) {
    const uint32_t c = picture[i];
    uint8_t *p = &rgba[i * 4];
    if (kinds[i] == kChanged) {
      p[0] = 255, p[1] = 140, p[2] = 0;
    }
    else if (kinds[i] == kShaded) {
      p[0] = 40, p[1] = 120, p[2] = 255;
    }
    else {
      /* Grey, dimmed, so that orange and blue stand out. */
      const double luma = 0.299 * (c & 0xff) + 0.587 * ((c >> 8) & 0xff) + 0.114 * ((c >> 16) & 0xff);
      p[0] = p[1] = p[2] = uint8_t(std::lround(40.0 + 0.6 * luma));
    }
    p[3] = 255;
  }
  return render::output::writePng(path.c_str(), uint32_t(width), uint32_t(height), 4, rgba.data());
}

const lbt::Struct<RenderDifference> *RenderDifference::defineBindings()
{
  static lbt::Struct<RenderDifference> *st = nullptr;
  if (!st) {
    litestl::alloc::PermanentGuard guard;
    st = new lbt::Struct<RenderDifference>("forgedcc::RenderDifference", sizeof(RenderDifference));
    BIND_STRUCT_COPY_CONSTRUCTOR(st);
    BIND_STRUCT_MEMBER(st, status);
    BIND_STRUCT_MEMBER(st, same);
    BIND_STRUCT_MEMBER(st, changedPixels);
    BIND_STRUCT_MEMBER(st, left);
    BIND_STRUCT_MEMBER(st, top);
    BIND_STRUCT_MEMBER(st, right);
    BIND_STRUCT_MEMBER(st, bottom);
    BIND_STRUCT_MEMBER(st, shadedPixels);
    BIND_STRUCT_METHOD(st, objects, MARGS());
    BIND_STRUCT_METHOD(st, faces, MARGS());
    BIND_STRUCT_METHOD(st, writePicture, MARGS("path"));
  }
  return st;
}

} // namespace forgedcc
