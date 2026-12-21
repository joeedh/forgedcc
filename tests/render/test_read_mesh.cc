/* Meshes read through coredcc's RenderGeometry (docs/plans/2026-12-21-render-geometry-source.md): render/extract/read_mesh.h
 * and complex_facts.h, on UberTopo's own shapes.
 *
 *   forgedcc_read_mesh_tests <case>
 *
 * Cases: compare. No GPU. Exits 0 on success, 1 on a failure. */
#include "doc_solids.h"
#include "uv_layouts.h"

#include "forgedcc/render/extract/extract.h"
#include "forgedcc/render/extract/read_mesh.h"

#include "support/terrain_sheet.h"
#include "support/tess_cache_fixtures.h"
#include "ubertopo/dcc/complex_api.h"
#include "ubertopo/topo/regions.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/command/executor.h"

#include "litestl/util/alloc.h"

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

template <class T> bool same(const Vector<T> &a, const Vector<T> &b)
{
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin());
}

/* The old reader and the new one on one block. The old one gives a curved face one normal, so there only the side that the
 * normals point to is compared. */
void compare(Host &h, BlockHandle data, const char *what)
{
  if (!CHECK(bool(data))) {
    return;
  }
  coredcc::Context &ctx = h.context();
  const coredcc::Library &lib = *ctx.library();
  const string sets[2] = {string("main"), string("none")};
  extract::GeometrySource *old = extract::newComplexSource();
  RenderMesh a, b;
  extract::GeometrySource::BuildCounts was;
  extract::MeshFacts now;
  const bool read = checkOk(old->build(lib, data, sets, &a, &was), "the old reader") &&
                    checkOk(extract::readMesh(ctx, data, sets, &b, &now), "the new reader");
  if (read) {
    CHECK(a.vertexCount() == 0 || (b.id = 1, b.validate().ok()));
    const bool shape = same(a.positions, b.positions) && same(a.indices, b.indices) && same(a.faces, b.faces);
    const bool spaces = same(a.sides, b.sides) && same(a.spaces, b.spaces) && a.spacesLost == b.spacesLost;
    const bool uvs = b.uvSets.size() == 2 && same(a.uvSets[0].uvs, b.uvSets[0].uvs) && same(a.uvSets[1].uvs, b.uvSets[1].uvs);
    const topo::Complex<double> &k = dcc::complex_block<double>(lib, data)->complex();
    double worst = 0.0;
    uint32_t curved = 0, behind = 0;
    for (uint32_t v = 0; shape && v < a.vertexCount(); v++) {
      if (k.faces.get<".f.surface">()[uint32_t(a.faces[v])] == litestl::attr::PoolRef()) {
        const float3 d = a.normal(v) - b.normal(v);
        worst = std::max(worst, std::sqrt(double(d.dot(d))));
      }
      else {
        curved++;
        behind += a.normal(v).dot(b.normal(v)) > 0.0f ? 0 : 1;
      }
    }
    const extract::FaceFacts &f = now.faces;
    const bool counts = was.skipped == now.skipped && was.faces == f.drawn && was.unnumbered == f.unnumbered &&
                        was.uvs[0].unset == f.uvs[0].unset && was.uvs[0].inner == f.uvs[0].inner &&
                        was.uvs[1].unset == f.uvs[1].unset && was.uvs[1].inner == f.uvs[1].inner;
    const bool names = a.vertexCount() == 0 || (was.uvs[0].found == now.uvFound[0] && was.uvs[1].found == now.uvFound[1] &&
                                                same(was.uvNames, now.uvNames));
    printf("%s: %u vertices, %u faces, %u skipped, %zu spaces%s; normals within %.2g, %u of curved faces\n", what,
           a.vertexCount(), f.drawn, now.skipped, a.spaces.size(), a.spacesLost ? " lost" : "", worst, curved);
    CHECK(shape);
    CHECK(spaces);
    CHECK(uvs);
    CHECK(counts);
    CHECK(names);
    CHECK(worst < 1e-6 && behind == 0);
  }
  litestl::alloc::Delete(old);
}

bool runCommand(Host &h, const std::string &text)
{
  return checkOk(coredcc::invoke(h.context(), text.c_str()).status(), text.c_str());
}

void testCompare()
{
  Host h;
  const auto uvs = [&](const char *name) {
    CHECK(writeLayout(*blockNamed(h, name), "main", [](const topo::Complex<double> &, topo::CoedgeRef c) {
      return float2(float(c.i) * 0.25f + 0.125f, -float(c.i));
    }));
  };
  CHECK(checkOk(docsolids::addPrism(h, "part", docsolids::designPart()), "the part"));
  uvs("part");
  compare(h, complexNamed(h, "part"), "the design's part");
  CHECK(checkOk(docsolids::addPrism(h, "round", docsolids::cylinder(256, 1.0, 1.0)), "the cylinder"));
  compare(h, complexNamed(h, "round"), "a cylinder");
  CHECK(checkOk(docsolids::addPrism(h, "open", docsolids::lShape(3)), "the open L"));
  uvs("open");
  compare(h, complexNamed(h, "open"), "an open L");
  /* 1.4 km from its own origin: positions are rounded to 0.1 mm there. */
  docsolids::Solid far = docsolids::designPart();
  for (double &v : far.xyz) {
    v = v * 0.001 + 1400.0;
  }
  CHECK(checkOk(docsolids::addPrism(h, "far", far), "the far part"));
  compare(h, complexNamed(h, "far"), "a part far from its origin");
  for (int model = 0; model < 2; model++) {
    topo::Complex<double> k;
    CHECK(ubertopo::test::build_model(k, model));
    const char *name = model == 0 ? "rooms" : "quads";
    const BlockHandle b = addComplex(h, name, std::move(k));
    uvs(name);
    compare(h, b, model == 0 ? "rooms with windows" : "a terrain of quads");
  }
  {
    ubertopo::test::Fixture<double> fx;
    ubertopo::test::Strip s;
    CHECK(ubertopo::test::build_strip(fx, &s));
    const BlockHandle b = addComplex(h, "strip", std::move(fx.k));
    uvs("strip");
    compare(h, b, "a box and a strip with an arc");
  }
  {
    ubertopo::test::TerrainSheet ts;
    CHECK(ubertopo::test::build_terrain(ts));
    const BlockHandle b = addComplex(h, "terrain", std::move(ts.k()));
    uvs("terrain");
    compare(h, b, "a curved terrain");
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
    compare(h, addComplex(h, "star", std::move(k)), "a face without triangles");
  }
  compare(h, addComplex(h, "empty", topo::Complex<double>()), "nothing");

  /* A face killed, then a room marked open, then a corner moved, which leaves the regions out of date. */
  Block &rooms = *blockNamed(h, "rooms");
  topo::FaceRef first;
  rooms.complex().faces.for_each_live([&](uint32_t f) { first = first.i == topo::NONE ? topo::FaceRef(f) : first; });
  const BlockHandle at = complexNamed(h, "rooms");
  const double version = extract::geometryVersion(*h.context().library(), at);
  const coredcc::StableRef face = extract::faceRef(*h.context().library(), at, version, first.i + 1);
  CHECK(!face.isNull());
  runCommand(h, std::string("ubertopo.complex.setOccupancy(face='") + coredcc::formatRef(h.context().runtime(), face).c_str() +
                    "' side='BACK' value='EMPTY')");
  compare(h, at, "a room marked empty");
  CHECK(dcc::test_access::mutable_editor(rooms)->kill_face(first) == topo::EditCode::Ok);
  compare(h, at, "a face killed");
  CHECK(dcc::test_access::mutable_editor(rooms)->undo() == topo::EditCode::Ok);
  compare(h, at, "undone");
}

} // namespace

int main(int argc, char **argv)
{
  const struct {
    const char *name;
    void (*run)();
  } cases[] = {{"compare", testCompare}};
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
