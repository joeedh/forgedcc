/* Generated objects through forgedcc::render (docs/plans/2026-12-25-generated-output.md).
 *
 *   forgedcc_generated_tests <case> warp|hardware
 *
 * The documents are UberTopo's kept ones: building-1 has the blocks House (3 storeys) and Tower (9, with a graph of its
 * own), which two objects show that are both called House; power-line-1 has the blocks Line and Poles of one graph.
 *
 * - kept: building-1 as loaded draws both objects. Drawn again unchanged, no graph runs and nothing is uploaded.
 * - same: House draws the same pixels, ids and depths as an ordinary complex made of its triangles.
 * - states: what is said of a block that hasn't run, has no graph, or whose graph fails, by a render, a sheet, the list
 *   of drawn objects and the script functions; and that hidden objects aren't mentioned.
 * - undo: 6 storeys, then undo, gives the first picture again; so does a document that was saved and loaded.
 * - wires: one warning for each object with wires.
 * - cut: a warning when the plane goes through a generated object, and none when it doesn't.
 * - two_documents: each document has its own blocks, also after the other one is gone.
 * The documents have no materials, and a render warns of each name without one. So the cases that count warnings add some.
 * Exits 0 on success, 1 on a failure, 77 when asked for hardware on a machine that has none. */
#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/generated.h"
#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"

#include "ubertopo/dcc/proc/generated_block.h"

#include "coredcc/api/library_io.h"
#include "coredcc/api/ref_text.h"
#include "coredcc/api/resolve.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/lib/io/library_io.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"

#include "litestl/util/alloc.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <span>
#include <string>
#include <vector>

using namespace forgedcc;
using coredcc::PropValue;
using coredcc::Status;
namespace dcc = ubertopo::dcc;
using ubertopo::shape::PlacedMesh;

namespace {

int failures = 0;

bool check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
  return ok;
}
#define CHECK(expr) check((expr), #expr, __LINE__)

bool checkOk(const Status &s, const char *what)
{
  if (!s.ok()) {
    printf("FAILED: %s: %s\n", what, s.toString().c_str());
    failures++;
  }
  return s.ok();
}

/* A document, and what a script would do to it. */
struct Document {
  Host *h;

  explicit Document(bool withScene = false) : h(withScene ? newDocument() : newEmptyDocument()) {}
  Document(const Document &) = delete;
  Document &operator=(const Document &) = delete;
  ~Document()
  {
    litestl::alloc::Delete(h);
  }
  coredcc::Context &ctx()
  {
    return h->context();
  }
  bool load(std::span<const uint8_t> bytes)
  {
    if (!checkOk(coredcc::loadLibrary(ctx(), bytes).status(), "loading the document")) {
      return false;
    }
    return checkOk(useFirstScene(*h), "its scene");
  }
  /* One of UberTopo's. */
  bool loadKept(const char *name)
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
  /* A material for each name that the kept documents' faces have. */
  bool addMaterials()
  {
    bool ok = true;
    for (const char *name : {"bitumen", "brick", "concrete", "glass", "porcelain", "steel", "stone", "wood"}) {
      const std::string call = std::string("render.material.new(name='") + name + "')";
      ok = checkOk(coredcc::invoke(ctx(), call.c_str()).status(), call.c_str()) && ok;
    }
    return ok;
  }
  std::string text(const std::string &path)
  {
    const coredcc::Result<PropValue> v = coredcc::getValue(ctx(), path.c_str());
    return checkOk(v.status(), path.c_str()) ? std::string(v->asString().c_str()) : std::string();
  }
  bool set(const std::string &path, const PropValue &v)
  {
    return checkOk(coredcc::setValueUndo(ctx(), path.c_str(), v), path.c_str());
  }
  /* An object or a block of the scene as pointer text. */
  std::string ref(const std::string &path)
  {
    const coredcc::Result<PropValue> v = coredcc::getValue(ctx(), path.c_str());
    return checkOk(v.status(), path.c_str()) ? coredcc::formatRef(ctx().runtime(), *v->tryPointer()).c_str() : "";
  }
  bool undo()
  {
    return checkOk(ctx().executor()->undo(ctx()), "undo");
  }
  const dcc::Generated *generated(const char *name)
  {
    const dcc::Generated *found = nullptr;
    const coredcc::Library &lib = *ctx().library();
    lib.forEachOfType(coredcc::TypeId::of(dcc::kGeneratedType), [&](coredcc::BlockHandle b) {
      found = strcmp(lib.get(b)->name().c_str(), name) == 0 ? dcc::generated_of(lib, b) : found;
    });
    return found;
  }
  /* The storeys of the building in the graph @p graph, whose group node is 101 with the input 2. */
  bool setStoreys(const char *graph, int storeys)
  {
    return set(std::string("graphs[\"") + graph + "\"].nodes[#101].sockets[#2].value", PropValue::ofInt(storeys));
  }
};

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

int coveredPixels(const RenderResult &r)
{
  return int(std::count_if(r.idPixels.begin(), r.idPixels.end(), [](uint32_t id) { return id != 0; }));
}

/* ---- kept ---- */

void testKept()
{
  Document d;
  if (!d.loadKept("building-1") || !d.addMaterials()) {
    return;
  }
  CHECK(d.text("generated[\"House\"].state") == "NotRun");
  const RenderSettings s = sized(192, 144);
  const RenderResult first = draw(d, s, "the first render");
  CHECK(first.objectsDrawn == 2 && first.meshesUploaded == 2 && first.ids().size() == 2 && first.generateMs > 0.0);
  CHECK(coveredPixels(first) > 2000 && first.warningCount() == 0);
  CHECK(d.text("generated[\"House\"].state") == "Ready" && d.text("generated[\"Tower\"].state") == "Ready");
  const RenderResult again = draw(d, s, "unchanged");
  CHECK(again.meshesUploaded == 0 && again.meshesBuilt == 0 && again.objectsWritten == 0 && samePicture(first, again));
  /* It only looks whether something changed. */
  CHECK(again.generateMs < 1.0);
  const RenderResult listed = drawnObjects(*d.h);
  CHECK(listed.status.ok() && listed.ids().size() == 2 && listed.warningCount() == 0);
}

/* ---- same ---- */

/* An ordinary complex of the triangles of @p m, with one vertex for each position. */
bool addTriangles(Document &d, const char *name, const PlacedMesh &m)
{
  std::map<std::array<float, 3>, uint32_t> known;
  litestl::util::Vector<double> xyz;
  litestl::util::Vector<uint32_t> loops, sizes;
  for (const uint32_t i : m.indices) {
    const std::array<float, 3> p = {m.positions[3 * i], m.positions[3 * i + 1], m.positions[3 * i + 2]};
    const auto [at, added] = known.try_emplace(p, uint32_t(known.size()));
    for (int k = 0; added && k < 3; k++) {
      xyz.append(double(p[size_t(k)]));
    }
    loops.append(at->second);
  }
  for (size_t t = 0; t < m.indices.size() / 3; t++) {
    sizes.append(3u);
  }
  return checkOk(addSolid(*d.h, name, xyz, loops, sizes, 0.0, 0.0, 0.0), "a complex of the building's triangles");
}

void testSame()
{
  Document d;
  if (!d.loadKept("building-1")) {
    return;
  }
  RenderSettings s = sized(320, 240);
  s.normals = true;
  s.isolate(d.ref("scene.objects[\"House\"]").c_str());
  const RenderResult generated = draw(d, s, "the generated building");
  const dcc::Generated *house = d.generated("House");
  if (!CHECK(house != nullptr && house->shown && house->shown->mesh)) {
    return;
  }
  Document other(true);
  if (!addTriangles(other, "House", *house->shown->mesh)) {
    return;
  }
  RenderSettings t = sized(320, 240);
  t.normals = true;
  checkOk(t.useCameraOf(generated), "the same camera");
  const RenderResult complex = draw(other, t, "the ordinary complex");
  int colors = 0, ids = 0;
  double depth = 0.0, normal = 0.0;
  for (size_t i = 0; i < generated.idPixels.size() && i < complex.idPixels.size(); i++) {
    colors += generated.displayPixels[i] != complex.displayPixels[i];
    ids += (generated.idPixels[i] != 0) != (complex.idPixels[i] != 0);
    if (generated.idPixels[i] != 0 && complex.idPixels[i] != 0) {
      depth = std::max(depth, std::fabs(double(generated.depthPixels[i]) - double(complex.depthPixels[i])));
      for (size_t k = 0; k < 3; k++) {
        normal = std::max(normal, std::fabs(double(generated.normalPixels[3 * i + k] - complex.normalPixels[3 * i + k])));
      }
    }
  }
  printf("%d pixels covered: %d colors and %d ids differ, depths by at most %g, normals by %g\n",
         coveredPixels(generated), colors, ids, depth, normal);
  CHECK(coveredPixels(generated) > 10000 && ids == 0 && depth < 1e-3);
  CHECK(colors <= int(generated.idPixels.size()) / 1000);
}

/* ---- states ---- */

void testStates()
{
  Document d;
  if (!d.loadKept("building-1") || !d.addMaterials()) {
    return;
  }
  /* Before the first update, for a caller that evaluates without one. */
  checkOk(coredcc::evaluateScene(d.ctx()), "evaluating");
  const auto warnings = generatedWarnings(d.ctx());
  CHECK(warnings.size() == 1 && warnings.size() > 0 &&
        strcmp(warnings[0].c_str(), "Objects 'House' and 'House' aren't drawn: the graph hasn't run yet. "
                                    "Call updateGenerated.") == 0);

  /* What a script gets: a line for each block, and nothing when nothing changed. */
  const coredcc::script::StringResult ran = updateGenerated(d.ctx());
  printf("%s\n", ran.value.c_str());
  CHECK(ran.status.ok() && strstr(ran.value.c_str(), "\"name\":\"House\"") != nullptr &&
        strstr(ran.value.c_str(), "\"state\":\"Ready\"") != nullptr);
  CHECK(strcmp(updateGenerated(d.ctx()).value.c_str(), "[]") == 0);
  CHECK(strcmp(generatedProblems(d.ctx()).value.c_str(), "[]") == 0);

  /* A building with no storeys: the message names the object, the graph and the node, each time and not only once. */
  RenderSettings s = sized(96, 72);
  const RenderResult whole = draw(d, s, "all well");
  const std::string graph = d.text("generated[\"House\"].graph.name");
  if (!CHECK(d.setStoreys(graph.c_str(), -2))) {
    return;
  }
  for (int i = 0; i < 2; i++) {
    const RenderResult r = draw(d, s, "House fails");
    CHECK(r.objectsDrawn == 1 && r.ids().size() == 1 && r.warningCount() == 1);
    CHECK(warningsWith(r, "Object 'House' isn't drawn: graph building/") == 1);
    const RenderResult listed = drawnObjects(*d.h);
    CHECK(listed.ids().size() == 1 && warningsWith(listed, "Object 'House' isn't drawn: graph building/") == 1);
  }
  CHECK(strstr(generatedProblems(d.ctx()).value.c_str(), "Object 'House' isn't drawn") != nullptr);
  const RenderResult sheet = renderSheet(*d.h, s, "front, top");
  checkOk(sheet.status, "a sheet");
  CHECK(warningsWith(sheet, "Object 'House' isn't drawn") >= 1);

  /* Framed, it has nothing to frame, and that isn't silent either. */
  RenderSettings alone = s;
  alone.isolate(d.ref("scene.objects[\"House\"]").c_str());
  const RenderResult empty = renderDocument(*d.h, alone);
  printf("House alone: %s, %d drawn, %d warnings\n", empty.status.toString().c_str(), empty.objectsDrawn,
         empty.warningCount());
  CHECK(!empty.status.ok() || warningsWith(empty, "Object 'House' isn't drawn") == 1);

  /* Hidden, nobody misses it. */
  CHECK(d.set("scene.objects[\"House\"].flags", PropValue::ofInt(int(coredcc::ObjectFlags::Hidden))));
  CHECK(draw(d, s, "House hidden").warningCount() == 0);
  CHECK(d.undo() && d.undo());
  CHECK(samePicture(draw(d, s, "undone"), whole));

  /* Two blocks without a graph: one sentence for the objects of both. */
  CHECK(d.set("generated[\"House\"].graph", PropValue()));
  const RenderResult none = draw(d, s, "House without a graph");
  CHECK(none.objectsDrawn == 1 && none.warningCount() == 1 &&
        warningsWith(none, "Object 'House' isn't drawn: the generated block has no graph, or the graph was deleted.") == 1);
  CHECK(d.set("generated[\"Tower\"].graph", PropValue()));
  const RenderResult both = draw(d, s, "both without a graph");
  CHECK(both.objectsDrawn == 0 && warningsWith(both, "Objects 'House' and 'House' aren't drawn: ") == 1);
}

/* ---- undo ---- */

void testUndo()
{
  Document d;
  if (!d.loadKept("building-1")) {
    return;
  }
  RenderSettings s = sized(192, 144);
  const RenderResult three = draw(d, s, "3 storeys");
  checkOk(s.useCameraOf(three), "the camera");
  const RenderResult fixed = draw(d, s, "3 storeys, that camera");
  const std::string graph = d.text("generated[\"House\"].graph.name");
  CHECK(d.setStoreys(graph.c_str(), 6));
  const RenderResult six = draw(d, s, "6 storeys");
  /* Only House's mesh is new. */
  CHECK(six.meshesUploaded == 1 && six.objectsDrawn == 2 && !samePicture(six, fixed));

  coredcc::SaveReport report;
  const auto file = coredcc::saveLibrary(*d.ctx().library(), &report);
  checkOk(file.status(), "saving");
  Document loaded;
  if (file.ok() && loaded.load(std::span<const uint8_t>(file->data(), file->size()))) {
    CHECK(samePicture(draw(loaded, s, "saved and loaded"), six));
  }
  CHECK(d.undo() && samePicture(draw(d, s, "undone"), fixed));
  checkOk(d.ctx().executor()->redo(d.ctx()), "redo");
  CHECK(samePicture(draw(d, s, "redone"), six));
}

/* ---- wires ---- */

void testWires()
{
  Document d;
  if (!d.loadKept("power-line-1") || !d.addMaterials()) {
    return;
  }
  const RenderResult r = draw(d, sized(192, 144), "the power line");
  CHECK(r.objectsDrawn == 2 && r.warningCount() == 1);
  CHECK(warningsWith(r, "Object 'Line' has 32 wires, which can't be drawn yet.") == 1);
}

/* ---- cut ---- */

void testCut()
{
  Document d;
  if (!d.loadKept("building-1")) {
    return;
  }
  RenderSettings s = sized(192, 144);
  s.isolate(d.ref("scene.objects[\"House\"]").c_str());
  draw(d, s, "whole");
  const dcc::Generated *house = d.generated("House");
  if (!CHECK(house != nullptr && house->shown && house->shown->mesh)) {
    return;
  }
  const PlacedMesh &m = *house->shown->mesh;
  s.view = "front";
  checkOk(s.cutAt("front", 0.5 * (m.lo[1] + m.hi[1])), "a cut through the middle");
  const RenderResult through = draw(d, s, "cut through");
  CHECK(through.cutAreaCount == 1);
  CHECK(warningsWith(through, "The cut fills 'House' as if solid") == 1);
  checkOk(s.cutAt("front", m.lo[1] - 1.0), "a cut in front of it");
  CHECK(warningsWith(draw(d, s, "cut in front of it"), "as if solid") == 0);
}

/* ---- two_documents ---- */

void testTwoDocuments()
{
  Document a;
  Document *b = new Document();
  if (!a.loadKept("building-1") || !b->loadKept("building-1")) {
    return;
  }
  const RenderSettings s = sized(192, 144);
  const RenderResult first = draw(a, s, "the first document");
  const std::string graph = b->text("generated[\"House\"].graph.name");
  CHECK(b->setStoreys(graph.c_str(), 5));
  const RenderResult second = draw(*b, s, "the second, with 5 storeys");
  CHECK(!samePicture(first, second) && a.text("generated[\"House\"].state") == "Ready");
  CHECK(samePicture(first, draw(a, s, "the first again")));
  delete b;
  CHECK(samePicture(first, draw(a, s, "the first alone")));
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const char *which = argc > 1 ? argv[1] : "";
  const bool hardware = argc > 2 && strcmp(argv[2], "hardware") == 0;
  if (hardware) {
    if (!checkOk(gpu::loadLibraries(), "loading the GPU DLLs")) {
      return 1;
    }
    gpu::Device probe;
    const Status s = probe.init(gpu::AdapterChoice::Hardware);
    if (!s.ok() || probe.adapter().type == WGPUAdapterType_CPU) {
      printf("no hardware adapter: %s\n", s.ok() ? probe.adapter().toString().c_str() : s.message());
      return 77;
    }
  }
#ifdef _WIN32
  _putenv_s("FORGEDCC_ADAPTER", hardware ? "hardware" : "warp");
#endif
  const std::pair<const char *, void (*)()> cases[] = {
      {"kept", testKept},   {"same", testSame}, {"states", testStates},
      {"undo", testUndo},   {"wires", testWires}, {"cut", testCut},
      {"two_documents", testTwoDocuments},
  };
  for (const auto &[name, run] : cases) {
    if (strcmp(which, name) == 0) {
      run();
      printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
      return failures == 0 ? 0 : 1;
    }
  }
  printf("usage: forgedcc_generated_tests kept|same|states|undo|wires|cut|two_documents warp|hardware\n");
  return 1;
}
