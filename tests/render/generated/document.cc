#include "document.h"

#include "forgedcc/host/generated.h"

#include "ubertopo/shape/wire/wire_tube.h"

#include "coredcc/api/library_io.h"
#include "coredcc/api/ref_text.h"
#include "coredcc/api/resolve.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/lib/library.h"

#include "litestl/util/alloc.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace generated_tests {

int failures = 0;

bool check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
  return ok;
}

bool checkOk(const Status &s, const char *what)
{
  if (!s.ok()) {
    printf("FAILED: %s: %s\n", what, s.toString().c_str());
    failures++;
  }
  return s.ok();
}

Document::Document(bool withScene) : h(withScene ? newDocument() : newEmptyDocument()) {}

Document::~Document()
{
  litestl::alloc::Delete(h);
}

bool Document::load(std::span<const uint8_t> bytes)
{
  if (!checkOk(coredcc::loadLibrary(ctx(), bytes).status(), "loading the document")) {
    return false;
  }
  return checkOk(useFirstScene(*h), "its scene");
}

bool Document::loadKept(const char *name)
{
  const std::string path = std::string(FORGEDCC_KEPT_DOCUMENTS "/") + name + ".document";
  std::vector<uint8_t> bytes;
  FILE *f = fopen(path.c_str(), "rb");
  if (f == nullptr) {
    printf("%s can't be read\n", path.c_str());
    return CHECK(!"a kept document");
  }
  for (int c = fgetc(f); c != EOF; c = fgetc(f)) {
    bytes.push_back(uint8_t(c));
  }
  fclose(f);
  return load(bytes);
}

bool Document::addMaterials()
{
  bool ok = true;
  for (const char *name : {"bitumen", "brick", "concrete", "glass", "porcelain", "steel", "stone", "wire", "wood"}) {
    const std::string call = std::string("render.material.new(name='") + name + "')";
    ok = checkOk(coredcc::invoke(ctx(), call.c_str()).status(), call.c_str()) && ok;
  }
  return ok;
}

std::string Document::text(const std::string &path)
{
  const coredcc::Result<PropValue> v = coredcc::getValue(ctx(), path.c_str());
  return checkOk(v.status(), path.c_str()) ? std::string(v->asString().c_str()) : std::string();
}

double Document::number(const std::string &path)
{
  const coredcc::Result<PropValue> v = coredcc::getValue(ctx(), path.c_str());
  return checkOk(v.status(), path.c_str()) ? v->asFloat() : 0.0;
}

bool Document::set(const std::string &path, const PropValue &v)
{
  return checkOk(coredcc::setValueUndo(ctx(), path.c_str(), v), path.c_str());
}

std::string Document::ref(const std::string &path)
{
  const coredcc::Result<PropValue> v = coredcc::getValue(ctx(), path.c_str());
  return checkOk(v.status(), path.c_str()) ? coredcc::formatRef(ctx().runtime(), *v->tryPointer()).c_str() : "";
}

bool Document::undo()
{
  return checkOk(ctx().executor()->undo(ctx()), "undo");
}

const dcc::Generated *Document::generated(const char *name)
{
  const dcc::Generated *found = nullptr;
  const coredcc::Library &lib = *ctx().library();
  lib.forEachOfType(coredcc::TypeId::of(dcc::kGeneratedType), [&](coredcc::BlockHandle b) {
    found = strcmp(lib.get(b)->name().c_str(), name) == 0 ? dcc::generated_of(lib, b) : found;
  });
  return found;
}

const PlacedMesh *Document::mesh(const char *name)
{
  const dcc::Generated *block = generated(name);
  return CHECK(block != nullptr && block->shown && block->shown->mesh) ? block->shown->mesh.get() : nullptr;
}

std::shared_ptr<const PlacedMesh> Document::wholeMesh(const char *name)
{
  std::shared_ptr<const PlacedMesh> whole;
  for (const bool copies : {false, true}) {
    checkOk(listGeneratedBodies(ctx(), copies), "where bodies are drawn");
    checkOk(updateGenerated(ctx()).status, "an update");
    if (!copies && mesh(name) != nullptr) {
      whole = generated(name)->shown->mesh;
      CHECK(whole->copies.size() == 0);
    }
  }
  return whole;
}

bool Document::setStoreys(const char *graph, int storeys)
{
  return set(std::string("graphs[\"") + graph + "\"].nodes[#101].sockets[#2].value", PropValue::ofInt(storeys));
}

RenderSettings sized(int w, int h)
{
  RenderSettings s;
  s.width = w;
  s.height = h;
  s.ids = true;
  s.depth = true;
  return s;
}

RenderResult draw(Document &d, const RenderSettings &s, const char *what)
{
  RenderResult r = renderDocument(*d.h, s);
  checkOk(r.status, what);
  printf("%s: %d drawn, %d meshes and %.0f bytes uploaded, graphs %.2f ms, all %.1f ms\n", what, r.objectsDrawn,
         r.meshesUploaded, r.bytesUploaded, r.generateMs, r.totalMs);
  for (int i = 0; i < r.warningCount(); i++) {
    printf("  %s\n", r.warning(i).c_str());
  }
  return r;
}

int warningsWith(const RenderResult &r, const char *text)
{
  int n = 0;
  for (int i = 0; i < r.warningCount(); i++) {
    n += strstr(r.warning(i).c_str(), text) != nullptr ? 1 : 0;
  }
  return n;
}

bool samePicture(const RenderResult &a, const RenderResult &b)
{
  const auto same = [](const auto &x, const auto &y) { return std::equal(x.begin(), x.end(), y.begin(), y.end()); };
  return a.displayPixels.size() > 0 && same(a.displayPixels, b.displayPixels) && same(a.depthPixels, b.depthPixels);
}

bool isWire(const RenderResult &r, int x, int y)
{
  /* Without copies in the picture there are no such pixels. */
  const uint32_t copy = r.instancePixels.size() > 0 ? r.instancePixels[y * r.width + x] : 0;
  return copy != 0 && r.instanceIsBody[int(copy - 1)] == 0;
}

int coveredPixels(const RenderResult &r)
{
  return int(std::count_if(r.idPixels.begin(), r.idPixels.end(), [](uint32_t id) { return id != 0; }));
}

std::vector<WireTube> wireTubes(Document &d, const char *name)
{
  const dcc::Generated *block = d.generated(name);
  if (!CHECK(block != nullptr && block->shown) || !block->shown->wires) {
    return {};
  }
  const ubertopo::shape::WireList &l = block->shown->wires->list();
  std::vector<WireTube> tubes(l.count());
  for (int i = 0; i < int(tubes.size()); i++) {
    const ubertopo::shape::TubeShape &shape = l.tubes[int(l.tube[i])].shape;
    ubertopo::shape::TubeMesh mesh;
    CHECK(make_tube(shape, mesh) && l.material[i] >= 0);
    WireTube &t = tubes[size_t(i)];
    t.indices.assign(mesh.indices.begin(), mesh.indices.end());
    t.material = l.material[i] >= 0 ? l.materials[l.material[i]].c_str() : "";
    t.radius = shape.radius;
    const float *m = &l.transforms[i * 12];
    const auto turned = [m](int row, const auto &v) {
      return double(m[4 * row]) * double(v[0]) + double(m[4 * row + 1]) * double(v[1]) + double(m[4 * row + 2]) * double(v[2]);
    };
    for (int k = 0; k < 3; k++) {
      t.start[size_t(k)] = l.origin[k] + double(m[4 * k + 3]);
      t.end[size_t(k)] = t.start[size_t(k)] + turned(k, shape.to) / 8192.0;
    }
    for (int v = 0; v < int(mesh.positions.size()); v += 3) {
      for (int k = 0; k < 3; k++) {
        t.positions.push_back(t.start[size_t(k)] + turned(k, &mesh.positions[v]));
        t.normals.push_back(turned(k, &mesh.normals[v]));
      }
    }
  }
  return tubes;
}

} // namespace generated_tests
