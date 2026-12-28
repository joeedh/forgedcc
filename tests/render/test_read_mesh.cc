/* Meshes read through coredcc's RenderGeometry (docs/plans/2026-12-21-render-geometry-source.md): render/extract/read_mesh.h
 * and complex_facts.h, on UberTopo's own shapes.
 *
 *   forgedcc_read_mesh_tests <case>
 *
 * Cases: shapes, blocks, unreadable, edits. No GPU. Exits 0 on success, 1 on a failure. */
#include "doc_solids.h"
#include "mesh_block.h"
#include "uv_layouts.h"

#include "forgedcc/render/cut/cut.h"
#include "forgedcc/render/extract/complex_facts.h"
#include "forgedcc/render/extract/extract.h"
#include "forgedcc/render/extract/read_mesh.h"

#include "support/terrain_sheet.h"
#include "support/tess_cache_fixtures.h"
#include "ubertopo/dcc/complex_api.h"
#include "ubertopo/topo/regions.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

using namespace forgedcc;
using namespace forgedcc::render;
using namespace uvtest;
using coredcc::BlockHandle;
using coredcc::Status;
using litestl::util::string;
using litestl::util::Vector;
namespace docsolids = rtest::docsolids;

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

BlockHandle complexNamed(Host &h, const char *name)
{
  BlockHandle found;
  h.context().library()->forEach([&](BlockHandle b, const coredcc::Datablock &d) {
    found = d.type() == dcc::complex_type<double>() && strcmp(d.name().c_str(), name) == 0 ? b : found;
  });
  return found;
}

BlockHandle addComplex(Host &h, const char *name, topo::Complex<double> &&k)
{
  coredcc::Result<BlockHandle> b = dcc::create_complex_block<double>(*h.context().library(), name, std::move(k));
  return checkOk(b.status(), name) ? *b : BlockHandle();
}

/* What a shape's mesh is to have. */
struct Expected {
  uint32_t skipped = 0;
  uint32_t unset = 0, inner = 0; /* of the set "main" */
  bool found = false;            /* whether it has that set */
  bool lost = false;
};

/* Reads @p data with the sets "main" and "none" and checks the mesh against the complex itself: every vertex on a corner of
 * its face when the face is straight, flat faces with one normal that their triangles wind with, and the faces' own sides. */
RenderMesh readAndCheck(Host &h, BlockHandle data, const char *what, const Expected &e)
{
  RenderMesh m;
  if (!CHECK(bool(data))) {
    return m;
  }
  coredcc::Context &ctx = h.context();
  const coredcc::Library &lib = *ctx.library();
  const string sets[2] = {string("main"), string("none")};
  extract::MeshFacts facts;
  m.id = 1;
  if (!checkOk(extract::readMesh(ctx, data, sets, string(), 0.0f, &m, &facts), what)) {
    return m;
  }
  const extract::FaceFacts &f = facts.faces;
  const topo::Complex<double> &k = dcc::complex_block<double>(lib, data)->complex();
  int tilted = 0, wrongSide = 0, uneven = 0;
  for (uint32_t t = 0; t < m.triangleCount(); t++) {
    const uint32_t v[3] = {m.indices[int(t * 3)], m.indices[int(t * 3 + 1)], m.indices[int(t * 3 + 2)]};
    const float3 a = m.position(v[0]), u = m.position(v[1]) - a, w = m.position(v[2]) - a;
    const float3 cross(u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]);
    const bool surfaced = !(k.faces.get<".f.surface">()[uint32_t(m.faces[int(v[0])])] == litestl::attr::PoolRef());
    for (int i = 0; i < 3; i++) {
      wrongSide += cross.dot(m.normal(v[i])) < 0.0f ? 1 : 0;
      uneven += m.faces[int(v[i])] == m.faces[int(v[0])] ? 0 : 1;
      tilted += !surfaced && !(m.normal(v[i]) == m.normal(v[0])) ? 1 : 0;
    }
  }
  int wrongSpaces = 0;
  for (uint32_t v = 0; m.spaces.size() > 0 && !k.regions_dirty && v < m.vertexCount(); v++) {
    const topo::FaceRef face(uint32_t(m.faces[int(v)]));
    wrongSpaces += m.sides[int(v * 2)] != k.region(face, topo::BACK).i || m.sides[int(v * 2 + 1)] != k.region(face, topo::FRONT).i;
  }
  printf("%s: %u vertices, %u faces, %u skipped, %u unset, %u inner, %zu spaces%s\n", what, m.vertexCount(), f.drawn,
         facts.skipped, f.uvs[0].unset, f.uvs[0].inner, m.spaces.size(), m.spacesLost ? " lost" : "");
  CHECK(m.validate().ok());
  CHECK(facts.complex && f.drawn == k.faces.live_count() - e.skipped && facts.skipped == e.skipped && f.unnumbered == 0);
  CHECK(f.uvs[0].unset == e.unset && f.uvs[0].inner == e.inner && facts.uvFound[0] == (e.found || m.vertexCount() == 0));
  CHECK(facts.uvFound[1] == (m.vertexCount() == 0) && m.uvSets.size() == 2 && m.uvSets[1].uvs.size() == m.vertexCount() * 2);
  CHECK(wrongSide == 0 && uneven == 0 && tilted == 0 && wrongSpaces == 0 && m.spacesLost == e.lost);
  return m;
}

bool runCommand(Host &h, const std::string &text)
{
  return checkOk(coredcc::invoke(h.context(), text.c_str()).status(), text.c_str());
}

/* Cuts @p source, whose normals vary inside a face, through its middle: what is left is a valid mesh, on the kept side, with
 * normals between the ones it had. */
void checkCut(const RenderMesh &source)
{
  RenderWorld world;
  world.meshes.append(source);
  world.meshes.last().id = 1;
  world.meshes.last().version = 1;
  world.objects.append(RenderObject());
  world.objects.last().id = 1;
  world.objects.last().mesh = 1;
  const float3 &low = source.bounds.min, &high = source.bounds.max;
  const double middle = 0.5 * (double(low[0]) + double(high[0])) + 1e-3 * (double(high[0]) - double(low[0]));
  const auto plane = cut::planeThrough(double3(middle, 0.0, 0.0), double3(1.0, 0.0, 0.0));
  cut::WorldCut cutter;
  cut::CutResult result;
  if (!checkOk(plane.status(), "the plane") || !checkOk(cutter.cut(world, *plane, &result), "cutting it")) {
    return;
  }
  const RenderMesh *left = result.objects.size() == 1 ? cutter.find(result.objects[0].mesh) : nullptr;
  if (!CHECK(left != nullptr && result.objects[0].state == cut::CutState::Cut)) {
    return;
  }
  checkOk(left->validate(), "the mesh left by the cut");
  int onPlane = 0, tilted = 0;
  double lowest = 1.0, had = 1.0;
  for (uint32_t v = 0; v < source.vertexCount(); v++) {
    had = std::min(had, double(source.normal(v)[2]));
  }
  for (uint32_t v = 0; v < left->vertexCount(); v++) {
    const bool on = std::fabs(double(left->position(v)[0]) - middle) < 1e-4 * double(high[0] - low[0]);
    onPlane += on ? 1 : 0;
    tilted += on && left->normal(v)[2] < 0.99999f ? 1 : 0;
    lowest = std::min(lowest, double(left->normal(v)[2]));
  }
  printf("cut: %u vertices, %d on the plane, %d of them with a tilted normal\n", left->vertexCount(), onPlane, tilted);
  CHECK(left->bounds.max[0] < middle + 1e-3 && onPlane > 0 && tilted > 0 && lowest > had - 1e-3);
}

/* UberTopo's shapes, and forgedcc's. */
void testShapes()
{
  Host h;
  const auto uvs = [&](const char *name) {
    CHECK(writeLayout(*blockNamed(h, name), "main", [](const topo::Complex<double> &, topo::CoedgeRef c) {
      return float2(float(c.i) * 0.25f + 0.125f, -float(c.i));
    }));
  };
  CHECK(checkOk(docsolids::addPrism(h, "part", docsolids::designPart()), "the part"));
  uvs("part");
  readAndCheck(h, complexNamed(h, "part"), "the design's part", {.found = true});
  CHECK(checkOk(docsolids::addPrism(h, "round", docsolids::cylinder(256, 1.0, 1.0)), "the cylinder"));
  readAndCheck(h, complexNamed(h, "round"), "a cylinder", {});
  CHECK(checkOk(docsolids::addPrism(h, "open", docsolids::lShape(3)), "the open L"));
  uvs("open");
  readAndCheck(h, complexNamed(h, "open"), "an open L", {.found = true});
  /* 1.4 km from its own origin: positions are rounded to 0.1 mm there. */
  docsolids::Solid far = docsolids::designPart();
  for (double &v : far.xyz) {
    v = v * 0.001 + 1400.0;
  }
  CHECK(checkOk(docsolids::addPrism(h, "far", far), "the far part"));
  readAndCheck(h, complexNamed(h, "far"), "a part far from its origin", {});
  for (int model = 0; model < 2; model++) {
    topo::Complex<double> k;
    CHECK(ubertopo::test::build_model(k, model));
    const char *name = model == 0 ? "rooms" : "quads";
    const BlockHandle b = addComplex(h, name, std::move(k));
    uvs(name);
    readAndCheck(h, b, model == 0 ? "rooms with windows" : "a terrain of quads", {.found = true});
  }
  {
    ubertopo::test::Fixture<double> fx;
    ubertopo::test::Strip s;
    CHECK(ubertopo::test::build_strip(fx, &s));
    const BlockHandle b = addComplex(h, "strip", std::move(fx.k));
    uvs("strip");
    readAndCheck(h, b, "a box and a strip with an arc", {.inner = 1, .found = true});
  }
  {
    ubertopo::test::TerrainSheet ts;
    CHECK(ubertopo::test::build_terrain(ts));
    const BlockHandle b = addComplex(h, "terrain", std::move(ts.k()));
    uvs("terrain");
    const RenderMesh m = readAndCheck(h, b, "a curved terrain", {.inner = 16, .found = true});
    int turns = 0;
    for (uint32_t v = 1; v < m.vertexCount(); v++) {
      turns += m.faces[int(v)] == m.faces[int(v - 1)] && !(m.normal(v) == m.normal(v - 1)) ? 1 : 0;
    }
    printf("%d of its vertices have another normal than the one before in their face\n", turns);
    CHECK(turns > int(m.vertexCount()) / 2);
    checkCut(m);
  }
  {
    /* A pentagram, which has no triangles, and a prism beside it. */
    topo::Builder<double> g;
    auto id = [](uint64_t n) { return ubertopo::ident::PersistentId{0x7265u, n}; };
    const double star[5][2] = {{0, 100}, {59, -81}, {-95, 31}, {95, 31}, {-59, -81}};
    std::vector<uint32_t> keys;
    for (uint64_t i = 0; i < 5; i++) {
      keys.push_back(g.vertex(id(1 + i), {star[i][0], star[i][1], 50.0}));
    }
    const uint32_t five[1] = {5}, three[1] = {3};
    g.face(id(50), keys, five);
    const uint32_t t[3] = {g.vertex(id(10), {200, 0, 0}), g.vertex(id(11), {210, 0, 0}), g.vertex(id(12), {200, 10, 0})};
    g.face(id(51), t, three);
    topo::Complex<double> k;
    topo::BuildReport br;
    CHECK(g.build(k, br));
    readAndCheck(h, addComplex(h, "star", std::move(k)), "a face without triangles", {.skipped = 1});
  }
  readAndCheck(h, addComplex(h, "empty", topo::Complex<double>()), "nothing", {});

  /* A face killed, then a room marked open, then a corner moved, which leaves the regions out of date. */
  Block &rooms = *blockNamed(h, "rooms");
  topo::FaceRef first;
  rooms.complex().faces.for_each_live([&](uint32_t f) { first = first.i == topo::NONE ? topo::FaceRef(f) : first; });
  const BlockHandle at = complexNamed(h, "rooms");
  const double version = extract::geometryVersion(*h.context().library(), at).value_or(-1.0);
  const coredcc::StableRef face = extract::faceRef(*h.context().library(), at, version, first.i + 1);
  CHECK(!face.isNull());
  runCommand(h, std::string("ubertopo.complex.setOccupancy(face='") + coredcc::formatRef(h.context().runtime(), face).c_str() +
                    "' side='BACK' value='EMPTY')");
  CHECK(readAndCheck(h, at, "a room marked empty", {.found = true}).spaces.size() > 0);
  CHECK(dcc::test_access::mutable_editor(rooms)->kill_face(first) == topo::EditCode::Ok);
  readAndCheck(h, at, "a face killed", {.found = true});
  CHECK(dcc::test_access::mutable_editor(rooms)->undo() == topo::EditCode::Ok);
  CHECK(readAndCheck(h, at, "undone", {.found = true}).spaces.size() > 0);
}

struct Doc {
  Host host;
  extract::Extractor extractor;
  RenderWorld world;
  extract::ExtractCounts counts;

  bool extract()
  {
    const bool ok = checkOk(extractor.extract(host.context(), &world, &counts), "extracting") &&
                    checkOk(world.validate(), "the world");
    for (const string &w : counts.warnings) {
      printf("warning: %s\n", w.c_str());
    }
    return ok;
  }
  const RenderMesh *meshOf(BlockHandle data) const
  {
    return world.findMesh(data.computeHash());
  }
};

/* A block that isn't a complex: drawn, without face numbers, and with its normals made exactly unit length, both the ones it
 * gives and the ones coredcc computes. */
void testBlocks()
{
  Doc d;
  BlockHandle given, computed;
  if (!checkOk(meshblock::addKit(d.host), "the kit")) {
    return;
  }
  meshblock::Mesh *a = meshblock::addMesh(d.host, "Given", &given), *b = meshblock::addMesh(d.host, "Computed", &computed);
  if (!CHECK(a != nullptr && b != nullptr)) {
    return;
  }
  /* 1.00007 long: near enough for coredcc, not for RenderMesh::validate(). The second's cross product has that length. */
  meshblock::triangle(a, 1.0f, 1.0f);
  a->normals = {0, 0, 1.00007f, 0, 0, 1.00007f, 0, 0, 1.00007f};
  meshblock::triangle(b, 1.0f, 1.00007f);
  if (!d.extract()) {
    return;
  }
  CHECK(d.counts.objects == 2 && d.counts.objectsSkipped == 0 && d.counts.warnings.size() == 0);
  for (const BlockHandle h : {given, computed}) {
    const RenderMesh *m = d.meshOf(h);
    if (CHECK(m != nullptr && m->vertexCount() == 3 && m->faces.size() == 3)) {
      CHECK(m->faces[0] == -1.0f && m->spaces.size() == 0 && !m->spacesLost && std::fabs(m->normal(1)[2] - 1.0f) < 1e-6f);
      CHECK(d.extractor.faceRef(*d.host.context().library(), h, 0).isNull());
      /* Each reader of a complex's facts refuses it; UberTopo's complex_block checks the type (it once cast it unchecked). */
      const coredcc::Library &lib = *d.host.context().library();
      CHECK(extract::faceRef(lib, h, a->current, 0).isNull() && extract::faceRef(lib, h, b->current, 0).isNull());
      extract::FaceFacts facts;
      litestl::util::Vector<litestl::util::string> names;
      RenderMesh spaces;
      spaces.faces = {0.0f};
      extract::readSpaces(lib, h, &spaces);
      CHECK(!extract::readFaceFacts(lib, h, {}, &facts) && !extract::readUvNames(lib, h, &names) && spaces.sides.size() == 0);
    }
  }
  CHECK(d.extract() && d.counts.meshesBuilt == 0 && a->fills == 1);
  a->current = 2.0;
  CHECK(d.extract() && d.counts.meshesBuilt == 1 && a->fills == 2 && b->fills == 1);

  /* What the GPU has buffers for: 256 MiB. */
  const uint64_t most = extract::kMaxBufferBytes / 12;
  CHECK(extract::fitsBuffers(most, most * 3).ok());
  const Status vertices = extract::fitsBuffers(most + 1, 3), triangles = extract::fitsBuffers(3, (most + 1) * 3);
  printf("too large: %s\n", vertices.message());
  CHECK(!vertices.ok() && !triangles.ok());
}

/* A block that fails, used by two objects: they are left out with one warning in every extract, the block is asked once, a
 * complex after them is drawn, and they are back once it is mended. */
void testUnreadable()
{
  Doc d;
  BlockHandle data;
  if (!checkOk(meshblock::addKit(d.host), "the kit")) {
    return;
  }
  meshblock::Mesh *m = meshblock::addMesh(d.host, "Broken", &data);
  if (!CHECK(m != nullptr) || !checkOk(meshblock::addObject(d.host, "Twin", data), "the twin") ||
      !checkOk(addBox(d.host, "box", 1.0), "the box"))
  {
    return;
  }
  meshblock::triangle(m, 1.0f, 1.0f);
  const auto expect = [&](bool drawn, uint32_t built, int fills, const char *what) {
    printf("%s\n", what);
    if (d.extract()) {
      CHECK(d.counts.objects == (drawn ? 3u : 1u) && d.counts.objectsSkipped == (drawn ? 0u : 2u));
      CHECK(d.world.objects.size() == d.counts.objects && d.world.meshes.size() == (drawn ? 2u : 1u));
      CHECK(d.counts.meshesBuilt == built && m->fills == fills && d.extractor.unreadable().size() == (drawn ? 0u : 2u));
      CHECK(d.counts.warnings.size() == (drawn ? 0u : 1u));
      if (!drawn && d.counts.warnings.size() == 1) {
        const char *w = d.counts.warnings[0].c_str();
        CHECK(strstr(w, "'Broken', 'Twin' weren't drawn") != nullptr && strstr(w, "torn in half") != nullptr);
      }
    }
  };
  m->refuses = "the mesh is torn in half";
  expect(false, 1, 1, "broken from the start");
  expect(false, 0, 1, "again");
  m->refuses.clear();
  m->current = 2.0;
  expect(true, 1, 2, "mended");
  const uint64_t version = d.meshOf(data) != nullptr ? d.meshOf(data)->version : 0;
  m->refuses = "the mesh is torn in half";
  m->current = 3.0;
  expect(false, 0, 3, "broken again");
  m->refuses.clear();
  m->current = 4.0;
  expect(true, 1, 4, "mended again");
  CHECK(d.meshOf(data) != nullptr && d.meshOf(data)->version > version);

  /* A position past a float's range fails in a complex. */
  docsolids::Solid s = docsolids::lShape();
  for (double &v : s.xyz) {
    v *= 1e39;
  }
  const Status huge = docsolids::addPrism(d.host, "huge", s);
  printf("a huge solid: %s\n", huge.ok() ? "made" : huge.message());
  if (huge.ok()) {
    CHECK(d.extract() && d.counts.objects == 3 && d.counts.objectsSkipped == 1 && d.counts.warnings.size() == 1);
  }

  /* An error that was there before isn't the block's: the extract fails with it, and nothing is remembered. */
  m->current = 5.0;
  d.host.context().runtime().setStickyError(Status::error(coredcc::StatusCode::Internal, "left by something else"));
  const Status stopped = d.extractor.extract(d.host.context(), &d.world, &d.counts);
  printf("with an error pending: %s\n", stopped.ok() ? "ok" : stopped.message());
  d.host.context().runtime().takeStickyError().ignore();
  CHECK(d.extract() && d.world.objects.size() == 3);
}

/* Steps of one drag, with an extract after each, then undo and redo; and a face's path, null once the mesh is out of date. */
void testEdits()
{
  Doc d;
  docsolids::Solid tent;
  for (double v : {0.0, 0.0, 0.0, 2.0, 0.0, 0.0, 0.0, 2.0, 0.0, 0.0, 0.0, 2.0}) {
    tent.xyz.append(v);
  }
  for (uint32_t v : {0u, 2u, 1u, 0u, 1u, 3u, 1u, 2u, 3u, 2u, 0u, 3u}) {
    tent.loops.append(v);
  }
  for (int f = 0; f < 4; f++) {
    tent.sizes.append(3);
  }
  if (!checkOk(docsolids::addPrism(d.host, "tent", tent), "the tent") || !d.extract()) {
    return;
  }
  coredcc::Context &ctx = d.host.context();
  const BlockHandle data = complexNamed(d.host, "tent");
  const auto top = [&](float height, const char *what) {
    printf("%s\n", what);
    CHECK(d.extract() && d.counts.meshesBuilt == 1 && d.meshOf(data)->bounds.max[2] == height);
  };
  CHECK(!d.extractor.faceRef(*ctx.library(), data, 1).isNull());
  for (int step = 1; step <= 3; step++) {
    checkOk(coredcc::setValueUndo(ctx, "complexes[\"tent\"].verts[3].co", coredcc::PropValue::ofVec3(0.0, 0.0, 2.0 + step), 77),
            "a step of the drag");
    CHECK(d.extractor.faceRef(*ctx.library(), data, 1).isNull());
    top(2.0f + float(step), "a step of the drag");
    CHECK(!d.extractor.faceRef(*ctx.library(), data, 1).isNull());
  }
  CHECK(checkOk(ctx.executor()->undo(ctx), "undo"));
  top(2.0f, "undone");
  CHECK(checkOk(ctx.executor()->redo(ctx), "redo"));
  top(5.0f, "done again");
}

} // namespace

int main(int argc, char **argv)
{
  const struct {
    const char *name;
    void (*run)();
  } cases[] = {{"shapes", testShapes}, {"blocks", testBlocks}, {"unreadable", testUnreadable}, {"edits", testEdits}};
  bool found = false;
  for (const auto &c : cases) {
    if (argc > 1 && strcmp(argv[1], c.name) == 0) {
      found = true;
      c.run();
    }
  }
  CHECK(found);
  failures += ubertopo::test::failures();
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
