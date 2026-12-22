/* The extractor's UV sets (C4b stage 4a, docs/plans/2026-12-20-c4b-image-textures.md §6): a mesh gets the sets that its
 * objects' materials read, a UV a corner.
 *
 *   forgedcc_extract_uvs_tests <case>
 *
 * Cases: corners, shapes, missing, shared, edits, refused, active. No GPU. Exits 0 on success, 1 on a failure. */
#include "uv_layouts.h"

#include "forgedcc/render/extract/extract.h"

#include "renderkit/renderkit.h"

#include "support/curve_fixture.h"
#include "ubertopo/dcc/complex_api.h"
#include "ubertopo/dcc/complex_layouts.h"
#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/regions.h"

#include "coredcc/api/resolve.h"
#include "coredcc/command/executor.h"
#include "coredcc/graph/def.h"
#include "coredcc/graph/provider.h"
#include "coredcc/scene/active_attributes.h"
#include "coredcc/scene/commands.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

using namespace forgedcc;
using namespace forgedcc::render;
using namespace uvtest;
using coredcc::BlockHandle;
using coredcc::GraphDef;
using coredcc::NodeId;
using coredcc::PropValue;
using coredcc::Status;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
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

struct Doc {
  Host host;
  extract::Extractor extractor;
  RenderWorld world;
  extract::ExtractCounts counts;

  bool extract()
  {
    const bool ok = checkOk(extractor.extract(host.context(), &world, &counts), "extracting") &&
                    checkOk(world.validate(), "the world");
    for (const litestl::util::string &w : counts.warnings) {
      printf("warning: %s\n", w.c_str());
    }
    return ok;
  }

  int warnings(const char *text) const
  {
    int n = 0;
    for (const litestl::util::string &w : counts.warnings) {
      n += strstr(w.c_str(), text) != nullptr ? 1 : 0;
    }
    return n;
  }

  BlockHandle named(const char *type, const char *name)
  {
    BlockHandle found;
    host.context().library()->forEach([&](BlockHandle b, const coredcc::Datablock &d) {
      found = d.type() == coredcc::TypeId::of(type) && strcmp(d.name().c_str(), name) == 0 ? b : found;
    });
    return found;
  }

  bool runWith(const char *id, std::initializer_list<std::pair<const char *, PropValue>> inputs)
  {
    coredcc::Context &ctx = host.context();
    const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(id);
    coredcc::PropertyBag in = def->newInputs();
    for (const auto &[name, v] : inputs) {
      CHECK(in.set(name, v).ok());
    }
    return checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), id);
  }

  PropValue to(BlockHandle b)
  {
    return coredcc::detail::pointerTo(*host.context().library(), b);
  }

  /* A material @p name for @p object whose emission reads each of @p sets. Its UV Map nodes go into @p nodes. */
  GraphDef *uvMaterial(const char *object, const char *name, std::vector<const char *> sets,
                       std::vector<NodeId> *nodes = nullptr)
  {
    coredcc::Context &ctx = host.context();
    checkOk(coredcc::invoke(ctx, (std::string("render.material.new(name='") + name + "')").c_str()).status(), name);
    const BlockHandle m = named(renderkit::kMaterialType, name);
    runWith(renderkit::kAssignMaterialCommand, {{"target", to(named(coredcc::kObjectType, object))}, {"material", to(m)}});
    runWith(renderkit::kNewNetworkCommand, {{"material", to(m)}});
    GraphDef *net = coredcc::graphDefOf(*ctx.library(), renderkit::materialNetwork(*ctx.library(), m));
    NodeId last;
    net->forEachNode([&](const coredcc::GraphNode &n) {
      last = strcmp(n.typeName().c_str(), renderkit::kShaderPrincipledNode) == 0 ? n.id() : last;
    });
    const char *input = "emission";
    for (size_t i = 0; i < sets.size(); i++) {
      const NodeId map = *net->addNode(renderkit::kShaderUvMapNode);
      checkOk(net->setParam(map, "set", PropValue::ofString(sets[i])), "set");
      if (nodes != nullptr) {
        nodes->push_back(map);
      }
      if (i + 1 < sets.size()) { /* the sum of this one and the rest */
        const NodeId sum = *net->addNode(renderkit::kShaderVectorMathNode);
        checkOk(net->link({sum, "vector"}, {last, input}).status(), "a sum");
        checkOk(net->link({map, "uv"}, {sum, "a"}).status(), "a UV Map");
        last = sum;
        input = "b";
      }
      else {
        checkOk(net->link({map, "uv"}, {last, input}).status(), "the last UV Map");
      }
    }
    return net;
  }
};

/* Another value at every coedge. */
float2 distinct(uint32_t c)
{
  return float2(float(c) * 0.25f + 0.125f, -float(c));
}

/* Each vertex of @p m's set @p name against what @p expected gives for the coedge of its face that starts there. */
void checkCorners(const RenderMesh &m, const topo::Complex<double> &k, const char *name,
                  const std::function<float2(topo::FaceRef, topo::CoedgeRef)> &expected)
{
  const RenderUvSet *s = m.findUvSet(name);
  CHECK(s != nullptr && s->uvs.size() == size_t(m.vertexCount()) * 2);
  if (s == nullptr) {
    return;
  }
  int right = 0;
  for (uint32_t v = 0; v < m.vertexCount(); v++) {
    const topo::FaceRef f(uint32_t(m.faces[int(v)]));
    k.for_each_loop(f, [&](topo::LoopRef l) {
      k.for_each_coedge(l, [&](topo::CoedgeRef c) {
        const auto p = ubertopo::geom::to_double3<double>(k.pos(k.start_vert(c)));
        if (float3(float(p[0]), float(p[1]), float(p[2])) == m.position(v)) {
          const float2 e = expected(f, c);
          right += s->uvs[int(v * 2)] == e[0] && s->uvs[int(v * 2 + 1)] == e[1] ? 1 : 0;
        }
      });
    });
  }
  printf("%s: %d of %u corners\n", name, right, m.vertexCount());
  CHECK(right == int(m.vertexCount()));
}

/* A name with a dot; a value a coedge, so that a seam runs along every edge: one vertex, a UV for each of its faces. */
void testCorners()
{
  Doc d;
  if (!checkOk(addBoxAt(d.host, "box", 2.0, 0.0, 0.0, 0.0), "the box")) {
    return;
  }
  Block &b = *blockNamed(d.host, "box");
  CHECK(writeLayout(b, "UVMap.001", [](const topo::Complex<double> &, topo::CoedgeRef c) { return distinct(c.i); }));
  /* Nobody asks: the mesh carries none. */
  if (!d.extract()) {
    return;
  }
  CHECK(d.world.meshes[0].uvSets.size() == 0);
  d.uvMaterial("box", "M", {"UVMap.001"});
  if (!d.extract() || d.world.shaders.size() != 1) {
    CHECK(false);
    return;
  }
  CHECK(d.counts.warnings.size() == 0 && d.counts.meshesBuilt == 1 && d.world.shaders[0].uvSets.size() == 1);
  checkCorners(d.world.meshes[0], b.complex(), "UVMap.001",
               [](topo::FaceRef, topo::CoedgeRef c) { return distinct(c.i); });
  /* A corner without a UV, and one that isn't a number a UV can be: their faces are 0, 0 all over, the others keep
   * theirs. */
  topo::FaceRef faces[2];
  topo::CoedgeRef bad[2];
  for (uint32_t i = 0; i < 2; i++) {
    faces[i] = topo::FaceRef(i * 3);
    b.complex().for_each_loop(faces[i], [&](topo::LoopRef l) {
      b.complex().for_each_coedge(l, [&](topo::CoedgeRef c) { bad[i] = c; });
    });
  }
  CHECK(writeLayout(b, "UVMap.001", [&](const topo::Complex<double> &, topo::CoedgeRef c) {
    return c.i == bad[0].i ? uv::unset_uv()
                           : (c.i == bad[1].i ? float2(1.0f, std::numeric_limits<float>::infinity()) : distinct(c.i));
  }));
  if (!d.extract()) {
    return;
  }
  checkCorners(d.world.meshes[0], b.complex(), "UVMap.001", [&](topo::FaceRef f, topo::CoedgeRef c) {
    return f == faces[0] || f == faces[1] ? float2(0.0f, 0.0f) : distinct(c.i);
  });
  CHECK(d.counts.warnings.size() == 1 && d.warnings("2 of 6 faces of 'box' have no UVs in the set 'UVMap.001'") == 1);
}

/* A sheet with a hole beside one with a curved edge: the first has UVs on both loops, the second none yet. */
void testShapes()
{
  Doc d;
  topo::Builder<double> b;
  auto id = [](uint64_t n) { return ubertopo::ident::PersistentId{0x75760000u, n}; };
  const double at[12][2] = {{0, 0}, {4, 0}, {4, 4}, {0, 4}, {1, 1}, {1, 2}, {2, 2}, {2, 1}, {6, 0}, {9, 0}, {9, 4}, {6, 4}};
  std::vector<uint32_t> keys;
  for (int i = 0; i < 12; i++) {
    keys.push_back(b.vertex(id(uint64_t(1 + i)), {at[i][0], at[i][1], 0.0}));
  }
  const uint32_t holed[2] = {4, 4}, plain[1] = {4};
  b.face(id(50), std::span<const uint32_t>(keys.data(), 8), holed);
  b.face(id(51), std::span<const uint32_t>(keys.data() + 8, 4), plain);
  topo::Complex<double> k;
  topo::BuildReport br;
  topo::RegionReport rr;
  if (!b.build(k, br)) {
    CHECK(false);
    return;
  }
  {
    topo::Editor<double> ed(k, nullptr);
    ed.options().validate = topo::ValidateMode::None;
    topo::VertRef v[2];
    k.verts.for_each_live([&](uint32_t i) {
      for (int n = 0; n < 2; n++) {
        v[n] = k.vert_id(topo::VertRef(i)) == id(uint64_t(9 + n)) ? topo::VertRef(i) : v[n];
      }
    });
    const topo::EdgeRef e = ed.find_edge(v[0], v[1]);
    const auto vs = k.edge_verts(e);
    litestl::attr::PoolRef arc;
    double s = 0.0;
    CHECK(ubertopo::test::arc_carrier(ed, vs[0], vs[1], vs[0] == v[0] ? 0.4 : -0.4, &arc, &s) == topo::EditCode::Ok);
    CHECK(ed.set_edge_curve(e, arc, 0, s) == topo::EditCode::Ok);
  }
  CHECK(topo::build_regions(k, rr));
  coredcc::Result<BlockHandle> block = dcc::create_complex_block<double>(*d.host.context().library(), "sheets", std::move(k));
  if (!checkOk(block.status(), "the block") ||
      !d.runWith(dcc::kComplexNewObjectCommand, {{"name", PropValue::ofString("sheets")}, {"data", d.to(*block)}}))
  {
    return;
  }
  Block &sheets = *blockNamed(d.host, "sheets");
  CHECK(writeLayout(sheets, "A", [](const topo::Complex<double> &, topo::CoedgeRef c) { return distinct(c.i); }));
  d.uvMaterial("sheets", "M", {"A"});
  if (!d.extract()) {
    return;
  }
  const RenderMesh &m = d.world.meshes[0];
  const RenderUvSet *s = m.findUvSet("A");
  const topo::Complex<double> &held = sheets.complex();
  int holedCorners = 0, holedRight = 0, curved = 0, curvedZero = 0;
  for (uint32_t v = 0; s != nullptr && v < m.vertexCount(); v++) {
    const topo::FaceRef f(uint32_t(m.faces[int(v)]));
    const float2 got(s->uvs[int(v * 2)], s->uvs[int(v * 2 + 1)]);
    if (!(held.face_id(f) == id(50))) {
      curved++;
      curvedZero += got[0] == 0.0f && got[1] == 0.0f ? 1 : 0;
      continue;
    }
    holedCorners++;
    held.for_each_loop(f, [&](topo::LoopRef l) {
      held.for_each_coedge(l, [&](topo::CoedgeRef c) {
        const auto p = ubertopo::geom::to_double3<double>(held.pos(held.start_vert(c)));
        holedRight += float(p[0]) == m.position(v)[0] && float(p[1]) == m.position(v)[1] && got == distinct(c.i) ? 1 : 0;
      });
    });
  }
  printf("holed: %d of %d corners; curved: %d points, %d without a UV\n", holedRight, holedCorners, curved, curvedZero);
  CHECK(holedCorners == 8 && holedRight == 8 && curved > 4 && curvedZero == curved);
  CHECK(d.counts.warnings.size() == 1 && d.warnings("1 of 2 faces of 'sheets' are curved or have points inside") == 1);
}

/* A set the model lacks: 0, 0, and a warning that lists its own, said again when nothing is built. */
void testMissing()
{
  Doc d;
  if (!checkOk(addBoxAt(d.host, "box", 2.0, 0.0, 0.0, 0.0), "the box")) {
    return;
  }
  d.uvMaterial("box", "M", {"Nope"});
  if (!d.extract()) {
    return;
  }
  CHECK(d.counts.warnings.size() == 1 && d.warnings("'box' has no UV set 'Nope'") == 1 && d.warnings("It has none.") == 1);
  Block &b = *blockNamed(d.host, "box");
  for (int i = 0; i < 10; i++) {
    const std::string name = "S" + std::to_string(i);
    CHECK(writeLayout(b, name.c_str(), [](const topo::Complex<double> &, topo::CoedgeRef c) { return distinct(c.i); }));
  }
  for (int again = 0; again < 2; again++) {
    if (!d.extract()) {
      return;
    }
    CHECK(d.counts.meshesBuilt == (again == 0 ? 1u : 0u));
    CHECK(d.counts.warnings.size() == 1 && d.warnings("It has 'S0', 'S1'") == 1 && d.warnings("'S7' and more.") == 1);
  }
  for (float f : d.world.meshes[0].uvSets[0].uvs) {
    CHECK(f == 0.0f);
  }
}

/* Two objects with one mesh and a material each; then a set asked for without an edit, and going back to one. */
void testShared()
{
  Doc d;
  if (!checkOk(addBoxAt(d.host, "box", 2.0, 0.0, 0.0, 0.0), "the box") ||
      !d.runWith(dcc::kComplexNewObjectCommand,
                 {{"name", PropValue::ofString("twin")},
                  {"data", d.to([&] {
                     BlockHandle found;
                     d.host.context().library()->forEach([&](BlockHandle h, const coredcc::Datablock &b) {
                       found = b.type() == dcc::complex_type<double>() ? h : found;
                     });
                     return found;
                   }())}}))
  {
    return;
  }
  Block &b = *blockNamed(d.host, "box");
  const char *names[3] = {"A", "B", "C"};
  for (int i = 0; i < 3; i++) {
    CHECK(writeLayout(b, names[i], [i](const topo::Complex<double> &, topo::CoedgeRef c) {
      return distinct(c.i + 1000u * uint32_t(i));
    }));
  }
  std::vector<NodeId> one;
  GraphDef *first = d.uvMaterial("box", "One", {"A"}, &one);
  d.uvMaterial("twin", "Two", {"B"});
  if (!d.extract()) {
    return;
  }
  CHECK(d.world.meshes.size() == 1 && d.world.objects.size() == 2 && d.counts.meshesBuilt == 1);
  CHECK(d.world.meshes[0].uvSets.size() == 2 && d.counts.warnings.size() == 0);
  /* The names aren't in the text, so the two materials share a program. */
  CHECK(d.world.shaders.size() == 2 && d.world.shaders[0].source == d.world.shaders[1].source);
  const uint64_t version = d.world.meshes[0].version;
  const auto ask = [&](const char *set, uint32_t built) {
    checkOk(first->setParam(one[0], "set", PropValue::ofString(set)), "another set");
    if (d.extract()) {
      CHECK(d.counts.meshesBuilt == built && d.counts.warnings.size() == 0);
      checkCorners(d.world.meshes[0], b.complex(), set, [&](topo::FaceRef, topo::CoedgeRef c) {
        return distinct(c.i + 1000u * uint32_t(set[0] - 'A'));
      });
    }
  };
  ask("C", 1);
  CHECK(d.world.meshes[0].version > version && d.world.meshes[0].uvSets.size() == 3);
  ask("A", 0);
  ask("C", 0);
  ask("B", 0);
  /* A build for an edit drops what nobody asks for. */
  CHECK(writeLayout(b, "B", [](const topo::Complex<double> &, topo::CoedgeRef c) { return distinct(c.i + 1000u); }));
  CHECK(d.extract() && d.world.meshes[0].uvSets.size() == 1);
}

/* A UV edit, its undo and its redo each reach the mesh. */
void testEdits()
{
  Doc d;
  if (!checkOk(addBoxAt(d.host, "box", 2.0, 0.0, 0.0, 0.0), "the box")) {
    return;
  }
  Block &b = *blockNamed(d.host, "box");
  const auto write = [&](uint32_t add) {
    CHECK(writeLayout(b, "A", [add](const topo::Complex<double> &, topo::CoedgeRef c) { return distinct(c.i + add); }));
  };
  const auto expect = [&](uint32_t add, const char *what) {
    printf("%s\n", what);
    if (d.extract()) {
      CHECK(d.counts.meshesBuilt == 1);
      checkCorners(d.world.meshes[0], b.complex(), "A",
                   [add](topo::FaceRef, topo::CoedgeRef c) { return distinct(c.i + add); });
    }
  };
  d.uvMaterial("box", "M", {"A"});
  write(0);
  expect(0, "made");
  write(500);
  expect(500, "edited");
  CHECK(dcc::test_access::mutable_editor(b)->undo() == topo::EditCode::Ok);
  expect(0, "undone");
  CHECK(dcc::test_access::mutable_editor(b)->redo() == topo::EditCode::Ok);
  expect(500, "redone");
}

/* What can't be drawn, with a message that says what to do; and a set read by two nodes counts once. */
void testRefused()
{
  Doc d;
  if (!checkOk(addBoxAt(d.host, "box", 2.0, 0.0, 0.0, 0.0), "the box")) {
    return;
  }
  std::vector<NodeId> maps;
  GraphDef *net = d.uvMaterial("box", "M", {"A", "B", "C", "D", "E"}, &maps);
  CHECK(d.extract() && d.world.shaders.size() == 0 && d.warnings("reads more than 4 UV sets") == 1);
  checkOk(net->setParam(maps[4], "set", PropValue::ofString("A")), "the fifth reads A");
  CHECK(d.extract() && d.world.shaders.size() == 1 && d.world.shaders[0].uvSets.size() == 4);
  /* The active set counts on its own, even where it is one of the four. */
  checkOk(net->setParam(maps[4], "set", PropValue::ofString("")), "no name");
  CHECK(d.extract() && d.world.shaders.size() == 0 && d.warnings("reads more than 4 UV sets") == 1);
}

/* The active set, "": it follows the block's name without a version, kept or asked for, and is read once with a set
 * of the same name. */
void testActive()
{
  Doc d;
  if (!checkOk(addBoxAt(d.host, "box", 2.0, 0.0, 0.0, 0.0), "the box")) {
    return;
  }
  Block &b = *blockNamed(d.host, "box");
  BlockHandle data;
  d.host.context().library()->forEach([&](BlockHandle h, const coredcc::Datablock &x) {
    data = x.type() == dcc::complex_type<double>() ? h : data;
  });
  const char *names[3] = {"A", "B", "C"};
  for (int i = 0; i < 3; i++) {
    CHECK(writeLayout(b, names[i], [i](const topo::Complex<double> &, topo::CoedgeRef c) {
      return distinct(c.i + 1000u * uint32_t(i));
    }));
  }
  const auto of = [](char set) {
    return [set](topo::FaceRef, topo::CoedgeRef c) { return distinct(c.i + 1000u * uint32_t(set - 'A')); };
  };
  const auto activate = [&](const char *set) {
    return d.runWith(coredcc::kSetActiveAttributeCommand, {{"block", d.to(data)}, {"set", PropValue::ofString(set)}});
  };
  std::vector<NodeId> maps;
  GraphDef *net = d.uvMaterial("box", "M", {""}, &maps);
  /* None active: one color, and the names it has. */
  CHECK(d.extract() && d.world.shaders.size() == 1 && d.world.shaders[0].uvSets.size() == 1 &&
        d.world.shaders[0].uvSets[0].size() == 0);
  CHECK(d.counts.warnings.size() == 1 && d.warnings("'box' has no active UV set") == 1 && d.warnings("It has 'A'") == 1);
  for (float f : d.world.meshes[0].findUvSet("")->uvs) {
    CHECK(f == 0.0f);
  }
  /* B: read again with no edit, and nothing compiled. */
  const auto drawsAs = [&](char set, uint32_t built, const char *what) {
    printf("%s\n", what);
    if (d.extract()) {
      CHECK(d.counts.meshesBuilt == built && d.counts.warnings.size() == 0 && d.counts.networksCompiled == 0);
      checkCorners(d.world.meshes[0], b.complex(), "", of(set));
    }
  };
  CHECK(activate("B"));
  drawsAs('B', 1, "B active");
  drawsAs('B', 0, "unchanged");
  CHECK(checkOk(d.host.context().executor()->undo(d.host.context()), "undo"));
  CHECK(d.extract() && d.warnings("no active UV set") == 1 && d.counts.meshesBuilt == 1);
  CHECK(checkOk(d.host.context().executor()->redo(d.host.context()), "redo"));
  drawsAs('B', 1, "redone");
  /* Asked for by name too: one attribute fills both, and the warnings come once. */
  checkOk(net->setParam(maps[0], "set", PropValue::ofString("B")), "by name");
  CHECK(d.extract() && d.world.meshes[0].findUvSet("") != nullptr); /* "" kept */
  CHECK(activate("C")); /* while kept and not asked for */
  CHECK(d.extract() && d.counts.meshesBuilt == 1);
  checkCorners(d.world.meshes[0], b.complex(), "", of('C'));
  checkCorners(d.world.meshes[0], b.complex(), "B", of('B'));
  CHECK(activate("B"));
  checkOk(net->setParam(maps[0], "set", PropValue::ofString("")), "back to the active set");
  if (d.extract()) {
    checkCorners(d.world.meshes[0], b.complex(), "", of('B'));
    checkCorners(d.world.meshes[0], b.complex(), "B", of('B'));
  }
  /* A rename of the active layout: the name follows, in one step. */
  CHECK(d.runWith(dcc::kComplexRenameLayoutCommand,
                  {{"block", d.to(data)}, {"layout", PropValue::ofString("B")}, {"name", PropValue::ofString("Bee")}}));
  CHECK(coredcc::activeAttribute(*d.host.context().library(), data, coredcc::GeometryRole::Uv) == "Bee");
  CHECK(d.extract() && d.counts.meshesBuilt == 1 && d.counts.warnings.size() == 0);
  checkCorners(d.world.meshes[0], b.complex(), "", of('B'));
  /* An active name the block lacks, and the active set's faces without UVs. */
  CHECK(activate("Gone"));
  CHECK(d.extract() && d.counts.warnings.size() == 1 && d.warnings("'box' has no UV set 'Gone', which is its active set") == 1);
  CHECK(activate("C"));
  CHECK(writeLayout(b, "C", [](const topo::Complex<double> &k, topo::CoedgeRef c) {
    return k.face_of(c).i == 0 ? uv::unset_uv() : distinct(c.i + 2000u);
  }));
  CHECK(d.extract() && d.counts.warnings.size() == 1 &&
        d.warnings("1 of 6 faces of 'box' have no UVs in its active UV set ('C')") == 1);
}

} // namespace

int main(int argc, char **argv)
{
  struct Case {
    const char *name;
    void (*fn)();
  };
  const Case cases[] = {{"corners", testCorners}, {"shapes", testShapes}, {"missing", testMissing},
                        {"shared", testShared},   {"edits", testEdits},   {"refused", testRefused},
                        {"active", testActive}};
  for (const Case &c : cases) {
    if (argc > 1 && strcmp(c.name, argv[1]) == 0) {
      c.fn();
      printf("%s: %d failures\n", c.name, failures);
      return failures == 0 ? 0 : 1;
    }
  }
  printf("no such case\n");
  return 1;
}
