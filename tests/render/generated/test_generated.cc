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
 * - faces, faces_line, face_versions (test_faces.cc): the face at a pixel as a path, what it says and how long it holds.
 * - cut, cut_poles, cut_mirrored (test_cut.cc): the cut view, through rooms and through solid bodies.
 * - two_documents: each document has its own blocks, also after the other one is gone.
 * The documents have no materials, and a render warns of each name without one. So the cases that count warnings add some.
 * document.h has what the files share.
 * Exits 0 on success, 1 on a failure, 77 when asked for hardware on a machine that has none. */
#include "document.h"

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/generated.h"

#include "coredcc/command/executor.h"
#include "coredcc/lib/io/library_io.h"
#include "coredcc/lib/library.h"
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

using namespace generated_tests;

namespace {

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
  const int pixels = int(std::min(generated.idPixels.size(), complex.idPixels.size()));
  for (int i = 0; i < pixels; i++) {
    colors += generated.displayPixels[i] != complex.displayPixels[i];
    ids += (generated.idPixels[i] != 0) != (complex.idPixels[i] != 0);
    if (generated.idPixels[i] != 0 && complex.idPixels[i] != 0) {
      depth = std::max(depth, std::fabs(double(generated.depthPixels[i]) - double(complex.depthPixels[i])));
      for (int k = 0; k < 3; k++) {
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
      {"undo", testUndo},   {"wires", testWires}, {"two_documents", testTwoDocuments},
      {"faces", testFaces}, {"faces_line", testFacesOfLine}, {"face_versions", testFaceVersions},
      {"cut", testCutBuilding}, {"cut_poles", testCutPoles}, {"cut_mirrored", testCutMirrored},
  };
  for (const auto &[name, run] : cases) {
    if (strcmp(which, name) == 0) {
      run();
      printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
      return failures == 0 ? 0 : 1;
    }
  }
  printf("usage: forgedcc_generated_tests CASE warp|hardware, with one of these cases:\n ");
  for (const auto &[name, run] : cases) {
    printf(" %s", name);
  }
  printf("\n");
  return 1;
}
