/* forgedcc::renderSheet (host/render_api.h): several named views as tiles of one picture. Each tile is a render of
 * its own, composed here, so a sheet drawn again encodes no bundle but writes the objects and the view once a tile. */
#include "forgedcc/host/render/frame.h"

#include "forgedcc/host/generated.h"
#include "forgedcc/host/host.h"
#include "forgedcc/render/view.h"

#include "coredcc/bind/foreign_command.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace forgedcc {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;

namespace {

/* "front, top" as its names, trimmed. */
Vector<string> splitViews(const string &views)
{
  Vector<string> names;
  string cur;
  const char *t = views.c_str();
  for (size_t i = 0;; i++) {
    const char ch = t[i];
    if (ch == ',' || ch == 0) {
      if (cur.size() > 0) {
        names.append(cur);
      }
      cur = string();
      if (ch == 0) {
        break;
      }
    }
    else if (ch != ' ' && ch != '\t') {
      char one[2] = {ch, 0};
      cur = cur + one;
    }
  }
  return names;
}

/* @p tile's rows into @p sheet at tile position (@p col, @p row); the sheet is made on the first tile. */
void place(const gpu::Readback &tile, int col, int row, int cols, int rows, gpu::Readback *sheet)
{
  if (tile.data.size() == 0) {
    return;
  }
  if (sheet->data.size() == 0) {
    sheet->width = tile.width * uint32_t(cols);
    sheet->height = tile.height * uint32_t(rows);
    sheet->bytesPerTexel = tile.bytesPerTexel;
    sheet->data.resize(int(size_t(sheet->width) * sheet->height * sheet->bytesPerTexel));
    memset(sheet->data.data(), 0, sheet->data.size());
  }
  const size_t rowBytes = size_t(tile.width) * tile.bytesPerTexel;
  for (uint32_t y = 0; y < tile.height; y++) {
    const size_t to = (size_t(row) * tile.height + y) * sheet->width * sheet->bytesPerTexel + size_t(col) * rowBytes;
    memcpy(&sheet->data[int(to)], &tile.data[int(y * rowBytes)], rowBytes);
  }
}

/* Fills the places that @p count tiles leave in the last row with the last tile's first pixel. That is background: a
 * named view is framed with a margin. Where nothing is drawn, black would look like a view that failed. */
void fillRest(int count, int cols, int rows, gpu::Readback *sheet)
{
  if (sheet->data.size() == 0 || count == cols * rows) {
    return;
  }
  const size_t texel = sheet->bytesPerTexel, rowBytes = size_t(sheet->width) * texel;
  const size_t tileBytes = rowBytes / size_t(cols), tileRows = sheet->height / uint32_t(rows);
  const int last = count - 1;
  const uint8_t *from = &sheet->data[int(size_t(last / cols) * tileRows * rowBytes + size_t(last % cols) * tileBytes)];
  for (size_t y = size_t(rows - 1) * tileRows; y < sheet->height; y++) {
    for (size_t x = size_t(count % cols) * tileBytes; x < rowBytes; x += texel) {
      memcpy(&sheet->data[int(y * rowBytes + x)], from, texel);
    }
  }
}

/* A result's cut pixels as a readback, for place(). */
gpu::Readback cutOf(RenderResult &&r)
{
  gpu::Readback b;
  b.width = uint32_t(r.width);
  b.height = uint32_t(r.height);
  b.bytesPerTexel = 1;
  b.data = static_cast<Vector<uint8_t> &&>(r.cutPixels);
  return b;
}

bool has(const Vector<string> &lines, const string &line)
{
  for (const string &l : lines) {
    if (l == line) {
      return true;
    }
  }
  return false;
}

/* Adds @p r's copies' keys to @p sheet's, and moves the numbers in @p copies, that tile's pixels, to match. */
void mergeInstances(const RenderResult &r, gpu::Readback *copies, RenderResult *sheet)
{
  const uint32_t before = uint32_t(sheet->instanceKeys.size());
  for (size_t at = 0; before > 0 && at < copies->data.size(); at += 4) {
    uint32_t code;
    memcpy(&code, copies->data.data() + at, 4);
    code += code != 0 ? before : 0;
    memcpy(copies->data.data() + at, &code, 4);
  }
  for (const string &key : r.instanceKeys) {
    sheet->instanceKeys.append(key);
  }
  for (const uint8_t body : r.instanceIsBody) {
    sheet->instanceIsBody.append(body);
  }
}

/* Adds @p tile's faces to @p sheet's table, which is sorted by key; a key in both names one face. */
void mergeFaces(const RenderResult &tile, RenderResult *sheet)
{
  Vector<uint64_t> keys;
  Vector<string> paths;
  int a = 0, b = 0;
  const Vector<uint64_t> &x = sheet->faceKeys, &y = tile.faceKeys;
  while (a < int(x.size()) || b < int(y.size())) {
    const bool fromSheet = b >= int(y.size()) || (a < int(x.size()) && x[a] <= y[b]);
    const uint64_t key = fromSheet ? x[a] : y[b];
    keys.append(key);
    paths.append(fromSheet ? sheet->facePathList[a] : tile.facePathList[b]);
    a += (a < int(x.size()) && x[a] == key) ? 1 : 0;
    b += (b < int(y.size()) && y[b] == key) ? 1 : 0;
  }
  sheet->faceKeys = static_cast<Vector<uint64_t> &&>(keys);
  sheet->facePathList = static_cast<Vector<string> &&>(paths);
}

} // namespace

RenderResult renderSheet(Host &h, const RenderSettings &settings, const string &views)
{
  RenderResult sheet;
  if (Status g = coredcc::script::hostGate(h.context(), "forgedcc::renderSheet", coredcc::script::HostGate::Read); !g.ok()) {
    sheet.status = g;
    return sheet;
  }
  const RenderCall call;
  if (call.nested) {
    sheet.status = RenderCall::refusal();
    return sheet;
  }
  const Vector<string> names = splitViews(views);
  render::NamedView unused;
  for (const string &n : names) {
    if (!render::namedView(n.c_str(), &unused)) {
      sheet.status = Status::error(StatusCode::InvalidArgument,
                                   (string("The sheet's view \"") + n +
                                    "\" isn't one: give front, back, left, right, top, bottom or iso, with commas.")
                                       .c_str());
      return sheet;
    }
  }
  if (names.size() == 0) {
    sheet.status = Status::error(StatusCode::InvalidArgument,
                                 "A sheet needs at least one view, as \"front, top, right, iso\".");
    return sheet;
  }
  const int n = int(names.size());
  const int cols = n <= 3 ? n : int(std::ceil(std::sqrt(double(n))));
  const int rows = (n + cols - 1) / cols;
  /* Once, so that all tiles show the same. */
  const auto start = std::chrono::steady_clock::now();
  sheet.status = bringGeneratedUpToDate(h.context());
  if (!sheet.status.ok()) {
    return sheet;
  }
  const double generateMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  render::FrameOutputs all;
  gpu::Readback cut;
  beginRenderCall();
  for (int i = 0; i < n; i++) {
    RenderSettings one = settings;
    one.view = names[i];
    one.frameAll = true;
    /* The files' paths stay, as they say what to draw; renderFrame writes none. */
    RenderResult r;
    render::FrameOutputs out;
    if (!renderFrame(h, one, &r, &out)) {
      sheet.status = r.status;
      sheet.adapter = r.adapter;
      return sheet;
    }
    const int col = i % cols, row = i / cols;
    if (i > 0) {
      mergeInstances(r, &out.copy, &sheet);
    }
    for (auto [from, to] : {std::pair{&out.display, &all.display}, std::pair{&out.depth, &all.depth},
                            std::pair{&out.normal, &all.normal}, std::pair{&out.id, &all.id},
                            std::pair{&out.backMask, &all.backMask}, std::pair{&out.face, &all.face},
                            std::pair{&out.copy, &all.copy}, std::pair{&out.hdr, &all.hdr}})
    {
      place(*from, col, row, cols, rows, to);
    }
    place(cutOf(static_cast<RenderResult &&>(r)), col, row, cols, rows, &cut);
    all.hdrScale = out.hdrScale; /* the same in every tile: they differ in their cameras only */
    RenderResult::Tile t;
    t.view = names[i];
    t.x = col * settings.width;
    t.y = row * settings.height;
    t.width = settings.width;
    t.height = settings.height;
    for (int k = 0; k < 16; k++) {
      t.cameraWorld[k] = r.cameraWorld[k];
    }
    t.orthographic = r.orthographic;
    t.fovY = r.fovY;
    t.orthoHeight = r.orthoHeight;
    if (i == 0) {
      sheet = r;
      sheet.tiles.clear();
    }
    else {
      /* The counts and times of all the tiles. */
      sheet.objectsWritten += r.objectsWritten;
      sheet.meshesUploaded += r.meshesUploaded;
      sheet.bytesUploaded += r.bytesUploaded;
      sheet.bundlesEncoded += r.bundlesEncoded;
      sheet.castersDrawn += r.castersDrawn;
      sheet.shadowMaps += r.shadowMaps;
      sheet.sunShadowMaps = std::max(sheet.sunShadowMaps, r.sunShadowMaps);
      sheet.listsCulled += r.listsCulled;
      sheet.programsCompiled += r.programsCompiled;
      sheet.meshesBuilt += r.meshesBuilt;
      sheet.startMs += r.startMs;
      sheet.extractMs += r.extractMs;
      sheet.renderMs += r.renderMs;
      sheet.totalMs += r.totalMs;
      sheet.compileMs += r.compileMs;
      sheet.cutMs += r.cutMs;
      sheet.gatherMs += r.gatherMs;
      sheet.gatherRays += r.gatherRays;
      for (const string &w : r.warningList) {
        /* Every tile has the same objects and the same cut, so it would say the same again. */
        if (!has(sheet.warningList, w)) {
          sheet.warningList.append(w);
        }
      }
      mergeFaces(r, &sheet);
    }
    sheet.tiles.append(t);
  }
  sheet.generateMs = generateMs;
  sheet.totalMs += generateMs;
  fillRest(n, cols, rows, &all.display);
  fillRest(n, cols, rows, &all.hdr);
  /* A sheet has several cameras: the result's own stay at their defaults. */
  RenderResult blank;
  sheet.cameraEye = blank.cameraEye;
  sheet.cameraTarget = blank.cameraTarget;
  sheet.cameraUp = blank.cameraUp;
  sheet.orthographic = blank.orthographic;
  sheet.fovY = blank.fovY;
  sheet.orthoHeight = blank.orthoHeight;
  sheet.nearClip = blank.nearClip;
  sheet.farClip = blank.farClip;
  sheet.hasCamera = false;
  sheet.width = settings.width * cols;
  sheet.height = settings.height * rows;
  sheet.cutPixels = static_cast<Vector<uint8_t> &&>(cut.data);
  finishRender(settings, all, &sheet);
  return sheet;
}

} // namespace forgedcc
