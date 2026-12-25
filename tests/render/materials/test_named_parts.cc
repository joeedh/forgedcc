/* The extractor and materials by name (docs/materials.md, docs/plans/2026-12-24-object-materials.md section 6): a mesh whose
 * triangles have names is in parts, and each object that uses it has a material for each.
 *
 *   forgedcc_named_parts_tests <case>
 *
 * Cases: parts, rule, plain, shared, edits, unused, assigned, limits, failing, uvs, lines. No GPU. Exits 0 on success, 1 on a
 * failure. */
#include "../mesh_block.h"

#include "forgedcc/render/extract/extract.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/resolve.h"
#include "coredcc/command/block_commands.h"
#include "coredcc/command/block_edits.h"
#include "coredcc/command/executor.h"
#include "coredcc/graph/def.h"
#include "coredcc/graph/provider.h"

#include <cmath>
#include <cstring>
#include <functional>

using namespace forgedcc;
using namespace forgedcc::render;
using coredcc::BlockHandle;
using coredcc::NodeId;
using coredcc::PropValue;
using coredcc::Status;

namespace {

constexpr uint32_t kNone = coredcc::kGeometryNoMaterial;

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

void checkText(const std::string &got, const std::string &want, const char *what, int line)
{
  if (got != want) {
    printf("FAILED (line %d): %s: '%s', not '%s'\n", line, what, got.c_str(), want.c_str());
    failures++;
  }
}

/* A document with test meshes. Its materials are told apart by their colors, which are in `colors`. */
struct Doc {
  Host host;
  extract::Extractor extractor;
  RenderWorld world;
  extract::ExtractCounts counts;
  std::vector<std::string> colors;

  Doc()
  {
    checkOk(meshblock::addKit(host), "the kit");
  }
  coredcc::Context &ctx()
  {
    return host.context();
  }
  bool extract()
  {
    const bool ok = checkOk(extractor.extract(ctx(), &world, &counts), "extracting") && checkOk(world.validate(), "the world");
    for (const litestl::util::string &w : counts.warnings) {
      printf("warning: %s\n", w.c_str());
    }
    return ok;
  }
  BlockHandle named(const char *type, const char *name)
  {
    BlockHandle found;
    ctx().library()->forEach([&](BlockHandle b, const coredcc::Datablock &d) {
      found = d.type() == coredcc::TypeId::of(type) && strcmp(d.name().c_str(), name) == 0 ? b : found;
    });
    return found;
  }
  BlockHandle object(const char *name)
  {
    return named(coredcc::kObjectType, name);
  }
  PropValue to(BlockHandle b)
  {
    return b ? coredcc::detail::pointerTo(*ctx().library(), b) : PropValue();
  }
  bool run(const char *id, std::initializer_list<std::pair<const char *, PropValue>> inputs)
  {
    const coredcc::CommandDef *def = ctx().runtime().ext<coredcc::CommandRegistry>().find(id);
    coredcc::PropertyBag in = def->newInputs();
    for (const auto &[name, v] : inputs) {
      checkOk(in.set(name, v), name);
    }
    return checkOk(ctx().executor()->run(ctx(), *def, std::move(in)).status(), id);
  }
  /* A material of a color of its own; the newest, when several have the name. */
  BlockHandle material(const char *name)
  {
    colors.push_back(name);
    char call[160];
    snprintf(call, sizeof(call), "render.material.new(name='%s' baseColor=(%g, 0.25, 0.0))", name, double(colors.size()) / 64.0);
    checkOk(coredcc::invoke(ctx(), call).status(), name);
    return named(renderkit::kMaterialType, name);
  }
  void assign(BlockHandle target, BlockHandle m, const char *name = "")
  {
    run(renderkit::kAssignMaterialCommand, {{"target", to(target)}, {"material", to(m)}, {"name", PropValue::ofString(name)}});
  }

  std::string nameOf(const RenderMaterial &m) const
  {
    if (m.baseColor[1] != 0.25f) {
      return "-";
    }
    const int at = int(std::lround(double(m.baseColor[0]) * 64.0)) - 1;
    return at >= 0 && at < int(colors.size()) ? colors[size_t(at)] : "?";
  }
  const RenderObject *drawn(const char *name)
  {
    const uint64_t source = object(name).computeHash();
    for (const RenderObject &o : world.objects) {
      if (o.source == source) {
        return &o;
      }
    }
    return nullptr;
  }
  const RenderMesh *mesh(const char *name)
  {
    const RenderObject *o = drawn(name);
    for (const RenderMesh &m : world.meshes) {
      if (o != nullptr && m.id == o->mesh) {
        return &m;
      }
    }
    return nullptr;
  }
  /* What the object is drawn with: "Red" for one draw, or "Red: Red Blue -" with a material for each part. */
  std::string look(const char *name)
  {
    const RenderObject *o = drawn(name);
    if (o == nullptr) {
      return "not drawn";
    }
    std::string text = nameOf(o->material);
    for (int i = 0; o->partMaterials >= 0 && i < int(mesh(name)->parts.size()); i++) {
      text += (i == 0 ? ": " : " ") + nameOf(world.partMaterials[o->partMaterials + i]);
    }
    return text;
  }
  /* All warnings, a line each. */
  std::string said() const
  {
    std::string text;
    for (const litestl::util::string &w : counts.warnings) {
      text += std::string(text.empty() ? "" : "\n") + w.c_str();
    }
    return text;
  }
};
#define LOOK(d, name, want) checkText((d).look(name), want, name, __LINE__)
#define SAID(d, want) checkText((d).said(), want, "the warnings", __LINE__)

std::string partsText(const RenderMesh &m)
{
  std::string text;
  for (const MeshPart &p : m.parts) {
    text += (text.empty() ? "" : " ") + std::to_string(p.firstIndex) + "+" + std::to_string(p.indexCount);
  }
  return text;
}

/* Triangles by number, with one part for each name; what covers the largest area is the object's material. */
void testParts()
{
  Doc d;
  BlockHandle data;
  meshblock::Mesh *m = meshblock::addMesh(d.host, "House", &data);
  /* Numbers 1 and 2 are both called glass, 3 is empty, 4 has no triangle. */
  meshblock::triangles(m, {2, 4, 1, 3, 5, 1.5f}, {2, 0, kNone, 1, 0, 3}, {"brick", "glass", "glass", "", "door"});
  d.material("brick");
  d.material("glass");
  if (!d.extract()) {
    return;
  }
  const RenderMesh &r = *d.mesh("House");
  checkText(partsText(r), "0+6 6+6 12+6", "the parts", __LINE__);
  /* The triangles are where their parts are: by the x of their first corners. */
  std::string xs;
  for (uint32_t t = 0; t < r.triangleCount(); t++) {
    xs += std::to_string(int(r.position(r.indices[int(t * 3)])[0] * 2)) + " ";
  }
  checkText(xs, "4 20 14 0 30 12 ", "the triangles", __LINE__);
  LOOK(d, "House", "brick: brick glass -");
  CHECK(d.world.partMaterials.size() == 3);
  SAID(d, "");
  /* The largest part isn't the first one. */
  meshblock::triangles(m, {2, 4, 1}, {0, 1, 1}, {"brick", "glass"});
  m->current = 2.0;
  CHECK(d.extract() && d.counts.meshesBuilt == 1);
  LOOK(d, "House", "glass: brick glass");
  /* Nor is it the largest one, but the material that covers the most: both ends are drawn with brick. */
  meshblock::triangles(m, {2, 3, 2}, {0, 1, 2}, {"brick", "glass", "gable"});
  m->current = 3.0;
  d.assign(d.object("House"), d.named(renderkit::kMaterialType, "brick"), "gable");
  CHECK(d.extract());
  LOOK(d, "House", "brick: brick glass brick");
  /* One material for all parts is one draw. */
  d.assign(d.object("House"), d.named(renderkit::kMaterialType, "brick"), "glass");
  CHECK(d.extract() && d.counts.meshesBuilt == 0 && d.world.partMaterials.size() == 0);
  LOOK(d, "House", "brick");
}

/* Each row of the rule, from the last to the first: every step gives the part a material that beats the one before. */
void testRule()
{
  Doc d;
  BlockHandle data;
  meshblock::Mesh *m = meshblock::addMesh(d.host, "House", &data);
  meshblock::triangles(m, {4, 1}, {0, kNone}, {"wall"});
  const BlockHandle house = d.object("House");
  const BlockHandle dataSingle = d.material("DataSingle"), single = d.material("Single"), dataPair = d.material("DataPair"),
                    pair = d.material("Pair");
  auto look = [&](const char *want, const char *warnings) {
    CHECK(d.extract());
    LOOK(d, "House", want);
    SAID(d, warnings);
  };
  look("-", "No material for 'wall', which 'House' uses, so it is drawn grey. Make a material called 'wall', or assign one with "
            "name='wall'.");
  d.assign(data, dataSingle);
  look("DataSingle", "");
  d.assign(house, single);
  look("Single", "");
  const BlockHandle first = d.material("wall");
  look("wall: wall Single", "");
  /* Two with the name: none is taken, and the single material is drawn instead. */
  const BlockHandle second = d.material("wall");
  look("Single", "2 materials are called 'wall', so none is taken by its name. Assign one, or rename the others.");
  d.assign(data, dataPair, "wall");
  look("DataPair: DataPair Single", "");
  d.assign(house, pair, "wall");
  look("Pair: Pair Single", "");
  /* And back: without the pairs and one of the two, the name counts again. */
  d.assign(house, BlockHandle(), "wall");
  d.assign(data, BlockHandle(), "wall");
  d.run(coredcc::kDeleteBlockCommand, {{"block", d.to(second)}});
  look("wall: wall Single", "");
  d.assign(house, BlockHandle());
  look("wall: wall DataSingle", "");
  d.assign(data, BlockHandle());
  look("wall: wall -", "");
  (void)first;
}

/* Without names nothing is different: one draw, its triangles in the order they came, and a material called as nothing says. */
void testPlain()
{
  Doc d;
  BlockHandle data;
  meshblock::Mesh *m = meshblock::addMesh(d.host, "Plain", &data);
  meshblock::triangles(m, {1, 2, 3}, {}, {});
  d.material("wall");
  const BlockHandle red = d.material("Red");
  d.assign(data, red);
  auto look = [&](const char *want) {
    CHECK(d.extract());
    LOOK(d, "Plain", want);
    SAID(d, "");
    const RenderMesh &r = *d.mesh("Plain");
    bool same = r.indices.size() == m->indices.size();
    for (size_t i = 0; same && i < m->indices.size(); i++) {
      same = r.indices[int(i)] == m->indices[i];
    }
    CHECK(same && r.parts.size() == 0 && d.world.partMaterials.size() == 0);
  };
  look("Red");
  /* Numbers without names, and only empty ones, say nothing either; the triangles then go by number. */
  m->materials = {0, 0, 1};
  m->current = 2.0;
  look("Red");
  m->names = {"", ""};
  m->current = 3.0;
  look("Red");
  /* One name for all of it is one draw too. */
  m->names = {"wall", "wall"};
  m->current = 4.0;
  look("wall");
}

/* Objects with one mesh, each with its own slot or none. */
void testShared()
{
  Doc d;
  BlockHandle data;
  meshblock::Mesh *m = meshblock::addMesh(d.host, "A", &data);
  meshblock::triangles(m, {4, 1}, {0, 1}, {"wall", "door"});
  for (const char *name : {"B", "C", "D"}) {
    checkOk(meshblock::addObject(d.host, name, data), name);
  }
  d.material("wall");
  d.material("door");
  const BlockHandle red = d.material("Red"), blue = d.material("Blue");
  d.assign(d.object("B"), red, "door");
  d.assign(d.object("C"), blue, "wall");
  CHECK(d.extract() && d.counts.meshesBuilt == 1 && m->fills == 1);
  LOOK(d, "A", "wall: wall door");
  LOOK(d, "B", "wall: wall Red");
  LOOK(d, "C", "Blue: Blue door");
  LOOK(d, "D", "wall: wall door");
  /* The two without a slot share their materials' place in the world. */
  CHECK(d.drawn("A")->partMaterials == d.drawn("D")->partMaterials && d.world.partMaterials.size() == 6);
  SAID(d, "");
  /* What several objects lack is one line. */
  d.run(coredcc::kDeleteBlockCommand, {{"block", d.to(d.named(renderkit::kMaterialType, "door"))}});
  CHECK(d.extract());
  SAID(d, "No material for 'door', which 'A' and 2 more objects use, so it is drawn grey. Make a material called 'door', or "
          "assign one with name='door'.");
}

/* An edit of a slot, and a material renamed, deleted and undone, change what is drawn without reading the mesh again. */
void testEdits()
{
  Doc d;
  BlockHandle data;
  meshblock::Mesh *m = meshblock::addMesh(d.host, "House", &data);
  meshblock::triangles(m, {4, 1}, {0, 1}, {"wall", "door"});
  const BlockHandle wall = d.material("wall");
  d.material("door");
  const BlockHandle red = d.material("Red");
  auto look = [&](const char *want, uint32_t built = 0) {
    CHECK(d.extract() && d.counts.meshesBuilt == built);
    LOOK(d, "House", want);
  };
  auto undo = [&] { checkOk(d.ctx().executor()->undo(d.ctx()), "undo"); };
  auto redo = [&] { checkOk(d.ctx().executor()->redo(d.ctx()), "redo"); };
  look("wall: wall door", 1);
  d.assign(d.object("House"), red, "door");
  look("wall: wall Red");
  undo();
  look("wall: wall door");
  redo();
  look("wall: wall Red");
  undo();
  d.run(coredcc::kRenameBlockCommand, {{"block", d.to(wall)}, {"name", PropValue::ofString("other")}});
  look("-: - door");
  undo();
  look("wall: wall door");
  d.run(coredcc::kDeleteBlockCommand, {{"block", d.to(wall)}});
  look("-: - door");
  undo();
  look("wall: wall door");
  /* The names are asked for once a version. */
  const int asked = m->named;
  look("wall: wall door");
  CHECK(m->named == asked && m->fills == 1);
  /* A new version of the mesh, with other names. */
  meshblock::triangles(m, {4, 1}, {0, 1}, {"door", "wall"});
  m->current = 2.0;
  look("door: door wall", 1);
}

/* A name that no triangle has changes nothing: no warning, no program, no material in the world. */
void testUnused()
{
  Doc d;
  BlockHandle data;
  meshblock::Mesh *m = meshblock::addMesh(d.host, "House", &data);
  meshblock::triangles(m, {4, 1}, {0, 2}, {"wall", "trim", "door", "sill"});
  d.material("wall");
  d.material("door");
  const BlockHandle sill = d.material("sill");
  d.run(renderkit::kNewNetworkCommand, {{"material", d.to(sill)}});
  CHECK(d.extract());
  LOOK(d, "House", "wall: wall door");
  SAID(d, "");
  CHECK(d.world.shaders.size() == 0 && d.counts.networksCompiled == 0 && d.world.partMaterials.size() == 2);
  /* An assignment for such a name waits for its triangles, and isn't a mistake. */
  d.assign(d.object("House"), sill, "trim");
  CHECK(d.extract());
  SAID(d, "");
  meshblock::triangles(m, {4, 1, 1}, {0, 2, 1}, {"wall", "trim", "door", "sill"});
  m->current = 2.0;
  CHECK(d.extract() && d.world.shaders.size() == 1 && d.counts.networksCompiled == 1);
  CHECK(d.world.partMaterials.size() == 3 && d.world.partMaterials[0].shader < 0 && d.world.partMaterials[1].shader == 0 &&
        d.world.partMaterials[2].shader < 0);
}

/* Assignments that do nothing. */
void testAssigned()
{
  Doc d;
  BlockHandle data, plain;
  meshblock::Mesh *m = meshblock::addMesh(d.host, "House", &data);
  meshblock::triangles(m, {4, 1}, {0, 1}, {"brick", "glass"});
  const BlockHandle house = d.object("House");
  d.material("brick");
  d.material("glass");
  const BlockHandle red = d.material("Red");
  auto said = [&](const char *want) {
    CHECK(d.extract());
    SAID(d, want);
  };
  d.assign(house, red, "brik");
  said("'House' has a material for 'brik', but its mesh has no such name. It has 'brick', 'glass'.");
  d.assign(house, BlockHandle(), "brik");
  d.assign(data, red, "brik");
  said("The mesh of 'House' has a material for 'brik', but no such name. It has 'brick', 'glass'.");
  d.assign(data, BlockHandle(), "brik");
  said("");
  const char *whole = "'Red', assigned to 'House', isn't drawn: every part of its mesh has a material of its own. Assign it with a "
                      "name to change a part.";
  d.assign(house, red);
  said(whole);
  LOOK(d, "House", "brick: brick glass");
  /* On the mesh it is what most objects' default looks like, and says nothing; nor when a part is drawn with it. */
  d.assign(house, BlockHandle());
  d.assign(data, red);
  said("");
  d.assign(house, red);
  d.assign(house, red, "glass");
  said("");
  /* A mesh without names. */
  meshblock::Mesh *p = meshblock::addMesh(d.host, "Plain", &plain);
  meshblock::triangles(p, {1}, {}, {});
  d.assign(d.object("Plain"), red, "brick");
  said("'Plain' has a material for 'brick', but its mesh has no such name. It names no parts.");
  LOOK(d, "Plain", "-");
}

/* The most parts a mesh can have, and one more, which is drawn as one with the single material. */
void testLimits()
{
  Doc d;
  BlockHandle data;
  meshblock::Mesh *m = meshblock::addMesh(d.host, "Many", &data);
  const auto parts = [&](int count) {
    std::vector<float> legs(size_t(count), 0.5f);
    std::vector<uint32_t> numbers;
    std::vector<std::string> names;
    for (int i = 0; i < count; i++) {
      numbers.push_back(uint32_t(i));
      names.push_back("part" + std::to_string(i));
    }
    meshblock::triangles(m, legs, numbers, names);
    m->current += 1.0;
  };
  d.assign(d.object("Many"), d.material("Red"));
  d.material("part7");
  parts(kMaxMeshParts);
  CHECK(d.extract() && d.mesh("Many")->parts.size() == size_t(kMaxMeshParts));
  CHECK(d.world.partMaterials.size() == size_t(kMaxMeshParts) && d.nameOf(d.world.partMaterials[7]) == "part7");
  SAID(d, "");
  parts(kMaxMeshParts + 1);
  CHECK(d.extract() && d.mesh("Many")->parts.size() == 0 && d.world.partMaterials.size() == 0);
  LOOK(d, "Many", "Red");
  SAID(d, "'Many' has a mesh of 257 parts with materials, and at most 256 can be drawn, so it is drawn with its single material.");
}

/* Names that can't be had, and names that aren't the ones of the version: the objects aren't drawn, the others are. */
void testFailing()
{
  Doc d;
  BlockHandle data, other;
  meshblock::Mesh *m = meshblock::addMesh(d.host, "House", &data);
  meshblock::triangles(m, {4, 1}, {0, 1}, {"wall", "door"});
  meshblock::Mesh *o = meshblock::addMesh(d.host, "Other", &other);
  meshblock::triangles(o, {1}, {0}, {"wall"});
  checkOk(meshblock::addObject(d.host, "Twin", data), "Twin");
  d.material("wall");
  d.material("door");
  m->tooManyNames = true;
  CHECK(d.extract() && d.world.objects.size() == 1 && d.counts.objectsSkipped == 2 && m->fills == 0);
  LOOK(d, "House", "not drawn");
  LOOK(d, "Other", "wall");
  /* Asked once and said once, for both objects that share the mesh. */
  CHECK(d.counts.warnings.size() == 1 && m->named == 1 && !d.ctx().runtime().hasStickyError());
  CHECK(d.said().find("Objects 'House', 'Twin' weren't drawn: their renderGeometry.materialNames failed: ") == 0);
  CHECK(d.extractor.unreadable().size() == 2);
  o->tooManyNames = true;
  o->current = 2.0;
  CHECK(d.extract() && d.world.objects.size() == 0 && d.counts.objectsSkipped == 3 && d.counts.warnings.size() == 2);
  CHECK(m->named == 2 && d.said().find("Object 'Other' wasn't drawn: its renderGeometry.materialNames failed: ") != std::string::npos);
  o->tooManyNames = false;
  m->tooManyNames = false;
  CHECK(d.extract() && d.world.objects.size() == 3);
  LOOK(d, "House", "wall: wall door");
  SAID(d, "");
  /* The mesh is read again for a UV set that a material asks for, and its names are others by then. */
  m->names = {"wall", "window"};
  const BlockHandle uv = d.material("Uv");
  d.run(renderkit::kNewNetworkCommand, {{"material", d.to(uv)}});
  coredcc::GraphDef *net = coredcc::graphDefOf(*d.ctx().library(), renderkit::materialNetwork(*d.ctx().library(), uv));
  NodeId last;
  net->forEachNode([&](const coredcc::GraphNode &n) {
    last = strcmp(n.typeName().c_str(), renderkit::kShaderPrincipledNode) == 0 ? n.id() : last;
  });
  const NodeId map = *net->addNode(renderkit::kShaderUvMapNode);
  checkOk(net->setParam(map, "set", PropValue::ofString("Map")), "set");
  checkOk(net->link({map, "uv"}, {last, "emission"}).status(), "the link");
  d.assign(d.object("House"), uv, "door");
  CHECK(d.extract() && d.world.objects.size() == 1);
  SAID(d, "'House', 'Twin' weren't drawn, because their geometry can't be read: its material names changed while its version "
          "stayed the same.");
  m->current = 2.0;
  CHECK(d.extract() && d.world.objects.size() == 3);
}

/* The UV sets of the materials that are drawn, and only their warnings. */
void testUvs()
{
  Doc d;
  BlockHandle data;
  meshblock::Mesh *m = meshblock::addMesh(d.host, "House", &data);
  meshblock::triangles(m, {4, 1}, {0, 1}, {"wall", "door", "trim"});
  const auto reads = [&](const char *name, const char *set) {
    const BlockHandle uv = d.material(name);
    d.run(renderkit::kNewNetworkCommand, {{"material", d.to(uv)}});
    coredcc::GraphDef *net = coredcc::graphDefOf(*d.ctx().library(), renderkit::materialNetwork(*d.ctx().library(), uv));
    NodeId last;
    net->forEachNode([&](const coredcc::GraphNode &n) {
      last = strcmp(n.typeName().c_str(), renderkit::kShaderPrincipledNode) == 0 ? n.id() : last;
    });
    const NodeId map = *net->addNode(renderkit::kShaderUvMapNode);
    checkOk(net->setParam(map, "set", PropValue::ofString(set)), "set");
    checkOk(net->link({map, "uv"}, {last, "emission"}).status(), "the link");
  };
  reads("door", "Doors");
  reads("trim", "Trims");
  CHECK(d.extract() && d.world.shaders.size() == 1 && d.mesh("House")->findUvSet("Doors") != nullptr);
  CHECK(d.counts.warnings.size() == 2 && d.said().find("'Doors'") != std::string::npos && d.said().find("'Trims'") == std::string::npos);
  CHECK(d.said().find("No material for 'wall'") != std::string::npos);
  /* Nothing is read or compiled again while nothing changes. */
  const int fills = m->fills;
  CHECK(d.extract() && d.counts.meshesBuilt == 0 && m->fills == fills && d.counts.networksKept == 1 && d.counts.networksCompiled == 0);
  /* The triangle of the door becomes trim. */
  m->materials = {0, 2};
  m->current = 2.0;
  CHECK(d.extract() && d.mesh("House")->findUvSet("Trims") != nullptr && d.world.shaders.size() == 1);
  CHECK(d.said().find("'Trims'") != std::string::npos && d.said().find("'Doors'") == std::string::npos);
}

/* At most 8 lines of a kind, and 8 names in a line. */
void testLines()
{
  Doc d;
  BlockHandle data;
  meshblock::Mesh *m = meshblock::addMesh(d.host, "Many", &data);
  std::vector<uint32_t> numbers;
  std::vector<std::string> names;
  for (int i = 0; i < 11; i++) {
    numbers.push_back(uint32_t(i));
    names.push_back("p" + std::to_string(i));
  }
  meshblock::triangles(m, std::vector<float>(11, 1.0f), numbers, names);
  CHECK(d.extract() && d.counts.warnings.size() == 9);
  CHECK(d.said().find("No material for 'p7'") != std::string::npos && d.said().find("No material for 'p8'") == std::string::npos);
  checkText(d.counts.warnings.size() == 9 ? d.counts.warnings[8].c_str() : "", "The same goes for 3 more names of parts without a material.",
            "the last line", __LINE__);
  const BlockHandle red = d.material("Red");
  d.assign(d.object("Many"), red);
  d.assign(d.object("Many"), red, "q");
  CHECK(d.extract());
  SAID(d, "'Many' has a material for 'q', but its mesh has no such name. It has 'p0', 'p1', 'p2', 'p3', 'p4', 'p5', 'p6', 'p7' "
          "and 3 more.");
}

} // namespace

int main(int argc, char **argv)
{
  const std::string which = argc > 1 ? argv[1] : "";
  const std::pair<const char *, void (*)()> cases[] = {
      {"parts", testParts},       {"rule", testRule},       {"plain", testPlain},     {"shared", testShared},
      {"edits", testEdits},       {"unused", testUnused},   {"assigned", testAssigned}, {"limits", testLimits},
      {"failing", testFailing},   {"uvs", testUvs},         {"lines", testLines}};
  bool ran = false;
  for (const auto &[name, run] : cases) {
    if (which == name) {
      run();
      ran = true;
    }
  }
  if (!ran) {
    printf("usage: forgedcc_named_parts_tests parts|rule|plain|shared|edits|unused|assigned|limits|failing|uvs|lines\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
