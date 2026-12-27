/* The extractor and lists of copies (docs/plans/2026-12-25-draw-instances.md, stage 2): coredcc's RenderInstances as the render
 * world's placements.
 *
 *   forgedcc_instances_tests <case>
 *
 * Cases: rule, parts, shared, uvs, changes, own, empty, bad, failing, limits, worlds, listed. No GPU. Exits 0 on success, 1 on a
 * failure. */
#include "../extract_doc.h"
#include "copies_block.h"

#include "forgedcc/host/materials.h"
#include "forgedcc/render/extract/instances.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/scene/active_attributes.h"

#include <limits>
#include <memory>

using namespace extractdoc;
using copiesblock::Copies;
using copiesblock::kBoth;
using copiesblock::kPlaced;
using copiesblock::triangles;

namespace {

struct CopiesDoc : Doc {
  CopiesDoc()
  {
    checkOk(copiesblock::addKit(host), "the kit of copies");
  }
  Copies *add(const char *name, BlockHandle *data, const char *type = kPlaced)
  {
    return copiesblock::addCopies(host, type, name, data);
  }
  void hide(const char *name, bool hidden)
  {
    checkOk(coredcc::writeFlags(ctx(), object(name), hidden ? coredcc::ObjectFlags::Hidden : coredcc::ObjectFlags(0)), name);
  }
  const RenderPlacements *placements(const char *name)
  {
    const RenderObject *o = drawn(name);
    for (const RenderPlacements &p : world.placements) {
      if (o != nullptr && p.id == o->placements) {
        return &p;
      }
    }
    return nullptr;
  }
  const RenderMesh *meshAt(uint64_t id)
  {
    for (const RenderMesh &m : world.meshes) {
      if (m.id == id) {
        return &m;
      }
    }
    return nullptr;
  }
  /* The copies' materials, for each group its copies and what its parts are drawn with: "2: wall door | 1: Red". */
  std::string copies(const char *name)
  {
    const RenderObject *o = drawn(name);
    const RenderPlacements *p = placements(name);
    if (o == nullptr || p == nullptr) {
      return o == nullptr ? "not drawn" : "none";
    }
    std::string text;
    for (int g = 0; g < int(p->groups.size()); g++) {
      uint32_t count = 0;
      for (const RenderPlacements::Clump &c : p->clumps) {
        count += c.group == uint32_t(g) ? c.count : 0;
      }
      text += (g == 0 ? "" : " | ") + std::to_string(count) + ":";
      const int parts = std::max(1, int(meshAt(p->groups[g].mesh)->parts.size()));
      for (int k = 0; k < parts; k++) {
        const bool one = o->placementMaterials < 0;
        text += " " + nameOf(one ? o->material : world.partMaterials[o->placementMaterials + int(p->groups[g].firstMaterial) + k]);
      }
    }
    return text;
  }
};
#define COPIES(d, name, want) checkText((d).copies(name), want, name, __LINE__)

/* Every step of the rule, from the last to the first, for a part whose name the prototype gives. */
void testRule()
{
  CopiesDoc d;
  BlockHandle data;
  Copies *c = d.add("Line", &data);
  c->shapes[1] = triangles({0});
  const uint32_t pole = c->prototype(1, {"wood"});
  c->addAt(pole, 0);
  c->addAt(pole, 2);
  const BlockHandle line = d.object("Line");
  const BlockHandle dataSingle = d.material("DataSingle"), single = d.material("Single"), dataPair = d.material("DataPair"),
                    pair = d.material("Pair");
  const auto look = [&](const char *want, const char *warnings) {
    CHECK(d.extract());
    COPIES(d, "Line", want);
    SAID(d, warnings);
    CHECK(d.world.partMaterials.size() == 0 && d.world.objects[0].mesh == 0);
  };
  look("2: -", "No material for 'wood', which 'Line' uses, so it is drawn grey. Make a material called 'wood', or assign one with "
               "name='wood'.");
  d.assign(data, dataSingle);
  look("2: DataSingle", "");
  d.assign(line, single);
  look("2: Single", "");
  d.material("wood");
  look("2: wood", "'Single', assigned to 'Line', isn't drawn: every part of its mesh has a material of its own. Assign it with a "
                  "name to change a part.");
  d.assign(line, BlockHandle());
  const BlockHandle second = d.material("wood");
  look("2: DataSingle", "2 materials are called 'wood', so none is taken by its name. Assign one, or rename the others.");
  d.assign(data, dataPair, "wood");
  look("2: DataPair", "");
  d.assign(line, pair, "wood");
  look("2: Pair", "");
  d.run(coredcc::kDeleteBlockCommand, {{"block", d.to(second)}});
  look("2: Pair", "");
  d.assign(line, pair, "iron");
  look("2: Pair", "'Line' has a material for 'iron', but its mesh has no such name. It has 'wood'.");
  CHECK(c->reads == 1 && c->fills == 1);
}

/* Parts by number, a copy's own material, and prototypes that share a mesh. */
void testParts()
{
  CopiesDoc d;
  BlockHandle data;
  Copies *c = d.add("Line", &data);
  /* The number 1 is none, and 3 is past the end. */
  c->shapes[1] = triangles({2, 0, 1, 3, 0, coredcc::kGeometryNoMaterial});
  c->shapes[2] = triangles({0});
  const uint32_t pole = c->prototype(1, {"wood", "", "iron"}), painted = c->prototype(1, {"iron", "iron", "wood"}),
                 cap = c->prototype(2), named = c->prototype(2, {"wood"});
  c->prototype(77, {"never"}); /* without copies, so its mesh is never asked for */
  c->addAt(pole, 0);
  c->addAt(cap, 1);
  c->addAt(pole, 2, 0, "red");
  c->addAt(painted, 3);
  c->addAt(cap, 4, 0, "red");
  c->addAt(named, 5);
  c->addAt(pole, 6);
  d.material("wood");
  d.material("iron");
  d.material("red");
  CHECK(d.extract());
  COPIES(d, "Line", "2: wood - iron - - | 1: - | 1: red red red red red | 1: iron iron wood - - | 1: red | 1: wood");
  SAID(d, "");
  CHECK(c->fills == 2 && d.counts.meshesBuilt == 2 && d.world.meshes.size() == 2 && d.counts.listsBuilt == 1);
  const RenderPlacements &p = *d.placements("Line");
  CHECK(p.groups[0].mesh == p.groups[3].mesh && p.groups[0].key != p.groups[3].key);
  d.assign(d.object("Line"), d.material("Rest"));
  CHECK(d.extract() && d.counts.listsBuilt == 0 && d.counts.meshesBuilt == 0);
  COPIES(d, "Line", "2: wood Rest iron Rest Rest | 1: Rest | 1: red red red red red | 1: iron iron wood Rest Rest | 1: red | 1: wood");
  SAID(d, "");
}

/* Two blocks of a type share the mesh of a key, and one of another type doesn't. Objects with one block share its list. */
void testShared()
{
  CopiesDoc d;
  BlockHandle a, b, other;
  Copies *blocks[3] = {d.add("A", &a), d.add("B", &b), d.add("Other", &other, kBoth)};
  for (Copies *c : blocks) {
    c->shapes[1] = triangles({0});
    c->addAt(c->prototype(1, {c == blocks[0] ? "wall" : "door"}), 0);
  }
  checkOk(meshblock::addObject(d.host, "A2", a), "A2");
  checkOk(meshblock::addObject(d.host, "A3", a), "A3");
  d.material("wall");
  d.material("door");
  d.assign(d.object("A3"), d.material("Red"), "wall");
  CHECK(d.extract() && d.world.placements.size() == 3);
  COPIES(d, "A", "1: wall");
  COPIES(d, "A2", "1: wall");
  COPIES(d, "A3", "1: Red");
  COPIES(d, "B", "1: door");
  COPIES(d, "Other", "1: door");
  CHECK(d.drawn("A")->placements == d.drawn("A3")->placements);
  const uint64_t mesh = d.placements("A")->groups[0].mesh;
  CHECK(mesh == d.placements("B")->groups[0].mesh && mesh != d.placements("Other")->groups[0].mesh);
  CHECK((mesh & extract::kPrototypeMeshBit) != 0);
  CHECK(blocks[0]->reads == 1 && blocks[0]->fills + blocks[1]->fills == 1 && blocks[2]->fills == 1);
  /* The mesh stays while one of the two has it. */
  d.run(coredcc::kDeleteBlockCommand, {{"block", d.to(d.object("B"))}});
  CHECK(d.extract() && d.world.placements.size() == 2 && d.meshAt(mesh) != nullptr);
  for (const char *name : {"A", "A2", "A3"}) {
    d.hide(name, true);
  }
  /* Of Other, its own mesh is left, which is empty, and its prototype's. */
  CHECK(d.extract() && d.world.placements.size() == 1 && d.meshAt(mesh) == nullptr && d.world.meshes.size() == 2);
}

/* The sets that materials ask for: of two blocks with other active sets, of two objects with one block, and one that isn't there. */
void testUvs()
{
  CopiesDoc d;
  BlockHandle a, b;
  Copies *blocks[2] = {d.add("A", &a), d.add("B", &b)};
  for (Copies *c : blocks) {
    c->shapes[1] = triangles({0});
    c->shapes[1].uvs = {{"one", 1.0f}, {"two", 2.0f}, {"three", 3.0f}};
    const uint32_t p = c->prototype(1, {"wall"});
    c->addAt(p, 0);
    c->addAt(p, 4);
  }
  const auto setActive = [&](BlockHandle block, const char *set) {
    d.run(coredcc::kSetActiveAttributeCommand, {{"block", d.to(block)}, {"set", PropValue::ofString(set)}});
  };
  const auto uvOf = [&](const char *object, const char *set) {
    const RenderUvSet *found = d.meshAt(d.placements(object)->groups[0].mesh)->findUvSet(set);
    return found == nullptr ? 0.0f : found->uvs[0];
  };
  setActive(a, "one");
  setActive(b, "two");
  CHECK(d.extract() && d.world.meshes.size() == 1);
  const uint64_t plain = d.placements("A")->version;
  d.reads("wall", "");
  CHECK(d.extract() && d.world.meshes.size() == 2 && d.counts.meshesBuilt == 2 && d.counts.listsBuilt == 0);
  CHECK(uvOf("A", "") == 1.0f && uvOf("B", "") == 2.0f);
  CHECK(d.placements("A")->version == plain && d.placements("A")->meshVersion > plain);
  SAID(d, "");
  /* The active set moves no version of the block's. */
  setActive(a, "two");
  CHECK(d.extract() && d.world.meshes.size() == 1 && d.counts.meshesBuilt == 0 && uvOf("A", "") == 2.0f);
  /* Another object asks for another set of the same block: the mesh has both. */
  checkOk(meshblock::addObject(d.host, "A2", a), "A2");
  d.assign(d.object("A2"), d.reads("Third", "three"), "wall");
  CHECK(d.extract() && d.counts.meshesBuilt == 1 && uvOf("A", "") == 2.0f && uvOf("A2", "three") == 3.0f);
  CHECK(d.placements("A") == d.placements("A2"));
  /* Nobody asks any more: nothing is read again. */
  d.hide("A2", true);
  CHECK(d.extract() && d.counts.meshesBuilt == 0 && uvOf("A", "three") == 3.0f);
  SAID(d, "");
  d.hide("A2", false);
  d.assign(d.object("A2"), d.reads("Fourth", "four"), "wall");
  CHECK(d.extract());
  SAID(d, "'A2' has copies of a mesh without the UV set 'four', so images placed by it show one color.");
  setActive(b, "");
  CHECK(d.extract());
  CHECK(d.said().find("'B' has no active UV set, so images placed by it on its copies show one color.") != std::string::npos);
  setActive(b, "five");
  CHECK(d.extract());
  CHECK(d.said().find("'B' has copies of a mesh without the UV set 'five', which is its active set") != std::string::npos);
  CHECK(blocks[0]->reads == 1 && blocks[1]->reads == 1);
}

/* An unchanged list is neither read nor made again, and a changed one keeps the meshes it still has. */
void testChanges()
{
  CopiesDoc d;
  BlockHandle data;
  Copies *c = d.add("Line", &data);
  for (uint64_t key : {1, 2, 3}) {
    c->shapes[key] = triangles({0});
    c->prototype(key, {"wood"});
  }
  c->list.origin = coredcc::double3(1000.0, 0.0, 0.0);
  c->addAt(0, 0);
  c->addAt(1, 3);
  d.material("wood");
  CHECK(d.extract());
  const RenderPlacements first = *d.placements("Line");
  CHECK(first.copyCount() == 2 && first.clumps.size() == 2 && first.clumps[0].centre[0] == 1000.5);
  for (int i = 0; i < 3; i++) {
    CHECK(d.extract() && d.counts.meshesBuilt == 0 && d.counts.listsBuilt == 0);
  }
  CHECK(d.placements("Line")->version == first.version && d.placements("Line")->meshVersion == first.meshVersion);
  CHECK(c->reads == 1 && c->fills == 2);
  /* A copy moves, one more comes, of a mesh that is new. */
  c->list.transforms[3] = 1.0f;
  c->addAt(2, 6);
  c->changed();
  CHECK(d.extract() && d.counts.meshesBuilt == 1 && d.counts.listsBuilt == 1 && c->reads == 2 && c->fills == 3);
  const RenderPlacements second = *d.placements("Line");
  CHECK(second.version > first.version && second.id == first.id && second.copyCount() == 3);
  CHECK(second.groups[0].key == first.groups[0].key && second.groups[0].mesh == first.groups[0].mesh);
  COPIES(d, "Line", "1: wood | 1: wood | 1: wood");
  /* One mesh is used no more. */
  c->list.prototype[1] = 0;
  c->changed();
  CHECK(d.extract() && d.world.meshes.size() == 2 && d.meshAt(first.groups[1].mesh) == nullptr);
  /* Hidden, changed and shown: another version, never one that was there. */
  const uint64_t last = d.placements("Line")->version;
  d.hide("Line", true);
  CHECK(d.extract() && d.world.placements.size() == 0 && d.world.meshes.size() == 0 && d.world.objects.size() == 0);
  d.hide("Line", false);
  CHECK(d.extract() && d.placements("Line")->version > last && d.world.meshes.size() == 2);
  /* An empty list is an object that shows nothing. */
  c->list = coredcc::InstanceList();
  c->changed();
  CHECK(d.extract() && d.counts.objects == 1 && d.placements("Line")->copyCount() == 0 && d.world.meshes.size() == 0);
  SAID(d, "");
}

/* A block with a mesh of its own and copies. */
void testOwn()
{
  CopiesDoc d;
  BlockHandle data;
  Copies *c = d.add("House", &data, kBoth);
  c->own = triangles({0, 1});
  c->ownNames = {"wall", "roof"};
  c->shapes[1] = triangles({0, 1});
  c->addAt(c->prototype(1, {"tree", "wall"}), 5);
  for (const char *name : {"wall", "roof", "tree"}) {
    d.material(name);
  }
  CHECK(d.extract() && d.counts.objects == 1);
  LOOK(d, "House", "wall: wall roof");
  COPIES(d, "House", "1: tree wall");
  SAID(d, "");
  /* A pair for either is no mistake, and a single material that neither uses is one. */
  d.assign(d.object("House"), d.material("Red"), "tree");
  d.assign(d.object("House"), d.material("Unused"));
  d.assign(d.object("House"), d.named(renderkit::kMaterialType, "Red"), "gate");
  CHECK(d.extract());
  COPIES(d, "House", "1: Red wall");
  SAID(d, "'House' has a material for 'gate', but its mesh has no such name. It has 'wall', 'roof', 'tree'.\n"
          "'Unused', assigned to 'House', isn't drawn: every part of its mesh has a material of its own. Assign it with a name to "
          "change a part.");
  /* Each has a version of its own. */
  c->changed();
  CHECK(d.extract() && c->ownFills == 1 && c->reads == 2);
  c->ownVersion = 2.0;
  CHECK(d.extract() && c->ownFills == 2 && c->reads == 2 && c->fills == 1);
  /* The numbers of the copies' faces aren't those of the block's own. */
  const RenderMesh &own = *d.mesh("House"), &copied = *d.meshAt(d.placements("House")->groups[0].mesh);
  CHECK(own.faces[0] == 0.0f && own.faces[3] == 1.0f);
  CHECK(copied.faces[0] == kMaxFaceNumber && copied.faces[3] == kMaxFaceNumber - 1.0f);
  CHECK(d.extractor.dataOf(d.drawn("House")->id) == data);
  /* A list that is wrong leaves the mesh. */
  c->refuses = "no list today";
  c->changed();
  CHECK(d.extract() && d.drawn("House") != nullptr && d.drawn("House")->placements == 0 && d.world.placements.size() == 0);
  CHECK(d.said().find("The copies of 'House' weren't drawn, because their list can't be used: no list today.") != std::string::npos);
  CHECK(d.extractor.unreadable().size() == 0);
}

/* A list without copies, of a block that has a mesh too: an ordinary object, until the list gets one. */
void testEmpty()
{
  CopiesDoc d;
  BlockHandle data;
  Copies *c = d.add("House", &data, kBoth);
  c->own = triangles({0});
  c->ownNames = {"wall"};
  c->shapes[1] = triangles({0});
  d.material("wall");
  d.material("tree");
  const auto ordinary = [&d] {
    CHECK(d.extract() && d.counts.objects == 1);
    LOOK(d, "House", "wall");
    CHECK(d.drawn("House")->placements == 0 && !hasCopies(d.world) && d.world.meshes.size() == 1);
    SAID(d, "");
  };
  ordinary();
  c->addAt(c->prototype(1, {"tree"}), 5);
  c->changed();
  CHECK(d.extract() && hasCopies(d.world) && d.counts.meshesBuilt == 1);
  COPIES(d, "House", "1: tree");
  CHECK(!d.placements("House")->attached); /* only UberTopo's wires and bodies are */
  SAID(d, "");
  c->list = coredcc::InstanceList();
  c->changed();
  ordinary();
}

/* Lists that can't be used: the objects aren't drawn, the others are, and nothing is asked again until the version changes. */
void testBad()
{
  CopiesDoc d;
  BlockHandle data, other;
  Copies *c = d.add("Bad", &data), *good = d.add("Good", &other);
  checkOk(meshblock::addObject(d.host, "Twin", data), "Twin");
  d.material("wood");
  for (Copies *each : {c, good}) {
    each->shapes[1] = triangles({0});
    const uint32_t p = each->prototype(1, {"wood"});
    each->addAt(p, 0);
    each->addAt(p, 1);
  }
  const auto refused = [&](const char *why) {
    c->changed();
    const int reads = c->reads;
    for (int i = 0; i < 2; i++) {
      CHECK(d.extract() && d.counts.objects == 1 && d.counts.objectsSkipped == 2 && d.world.placements.size() == 1);
      CHECK(d.extractor.unreadable().size() == 2 && d.counts.warnings.size() == 1);
      if (d.said().find("The copies of 'Bad', 'Twin' weren't drawn, because their list can't be used:") == std::string::npos ||
          d.said().find(why) == std::string::npos)
      {
        checkText(d.said(), why, "the warning", __LINE__);
      }
    }
    CHECK(c->reads == reads + 1);
  };
  CHECK(d.extract() && d.counts.objects == 3);
  c->list.keys[1] = c->list.keys[0];
  refused("the instance at 1 has the key of the one at 0");
  c->list.keys[1] = coredcc::Hash128{8, 8};
  c->list.transforms[5] = std::numeric_limits<float>::quiet_NaN();
  refused("the instance at 0 has a transform that isn't finite");
  c->list.transforms[5] = 1.0f;
  c->list.prototype[1] = 4;
  refused("the instance at 1 has the prototype 4, with 1 prototypes");
  c->list.prototype[1] = 0;
  c->refuses = "the graph failed";
  refused("the graph failed");
  c->refuses.clear();
  /* Each number is one, but the box of the copy isn't. */
  const coredcc::InstanceList right = c->list;
  c->shapes[2] = triangles({0, 0, 0});
  c->add(c->prototype(2, {"wood"}), {3e38f, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0});
  refused("too large for a float");
  c->list = right;
  c->changed();
  CHECK(d.extract() && d.counts.objects == 3 && d.counts.warnings.size() == 0);
  COPIES(d, "Bad", "2: wood");
}

/* A mesh that can't be read: its copies are left out, and only theirs. */
void testFailing()
{
  CopiesDoc d;
  BlockHandle data;
  Copies *c = d.add("Line", &data);
  c->shapes[1] = triangles({0});
  c->shapes[2].refuses = "no triangles today";
  c->shapes[3] = copiesblock::Shape(); /* empty, which is no fault */
  const uint32_t pole = c->prototype(1, {"wood"}), cap = c->prototype(2, {"iron"}), nothing = c->prototype(3, {"air"});
  c->addAt(pole, 0);
  c->addAt(cap, 1);
  c->addAt(cap, 2);
  c->addAt(nothing, 3);
  d.material("wood");
  const char *const told = "2 copies of 'Line' weren't drawn, because a mesh can't be read: no triangles today.";
  for (int i = 0; i < 2; i++) {
    CHECK(d.extract() && d.placements("Line")->copyCount() == 1);
    COPIES(d, "Line", "1: wood");
    SAID(d, told); /* and nothing of iron */
  }
  CHECK(c->fills == 3);
  /* Another list with the mesh asks again. */
  c->changed();
  c->shapes[2].refuses = "still none";
  CHECK(d.extract() && c->fills == 4);
  c->shapes[2] = triangles({0});
  c->changed();
  CHECK(d.extract() && c->fills == 5);
  COPIES(d, "Line", "1: wood | 2: -");
  /* When nothing is left of an object, it isn't drawn. */
  c->shapes[4].refuses = "none at all";
  c->list = coredcc::InstanceList();
  c->addAt(c->prototype(4), 0);
  c->changed();
  CHECK(d.extract() && d.counts.objects == 0 && d.counts.objectsSkipped == 1 && d.extractor.unreadable().size() == 1);
  SAID(d, "1 copy of 'Line' wasn't drawn, because a mesh can't be read: none at all.");
}

/* The most copies in a scene, and the most parts of a mesh. */
void testLimits()
{
  CopiesDoc d;
  BlockHandle a, b, few;
  Copies *big[2] = {d.add("A", &a), d.add("B", &b)}, *small = d.add("Few", &few);
  constexpr int kHalf = int(kMaxCopies / 2);
  for (Copies *c : big) {
    c->shapes[1] = triangles({0});
    c->prototype(1);
    c->list.transforms.reserve_exact(size_t(kHalf) * 12);
    for (int i = 0; i < kHalf; i++) {
      c->addAt(0, float(i % 1024), float(i / 1024));
    }
  }
  small->shapes[1] = triangles({0});
  small->addAt(small->prototype(1), 0);
  checkOk(meshblock::addObject(d.host, "A2", a), "A2"); /* counts once with A */
  CHECK(d.extract() && d.counts.objects == 3 && d.world.placements.size() == 2);
  SAID(d, "'Few' isn't drawn: with it the scene would have 1048577 copies, and the most is 1048576. Use fewer copies, or let objects "
          "share a list of them.");
  CHECK(small->fills == 0 && d.extractor.unreadable().size() == 1);
  d.hide("B", true);
  CHECK(d.extract() && d.counts.objects == 3 && d.drawn("Few") != nullptr);
  SAID(d, "");

  std::vector<uint32_t> numbers;
  std::vector<const char *> names;
  for (int i = 0; i <= kMaxMeshParts; i++) {
    numbers.push_back(uint32_t(i));
    names.push_back("wood");
  }
  small->list = coredcc::InstanceList();
  small->shapes[2] = triangles(numbers);
  const uint32_t many = small->prototype(2, names);
  small->addAt(many, 0);
  small->addAt(many, 1, 0, "red");
  small->changed();
  d.material("wood");
  d.material("red");
  d.assign(d.object("Few"), d.material("Rest"));
  CHECK(d.extract());
  COPIES(d, "Few", "1: Rest | 1: red");
  SAID(d, "'Few' has a mesh of 257 parts with materials, and at most 256 can be drawn, so it is drawn with its single material.");
}

/* A world that isn't as the extractor left it, and one that another extractor filled. */
void testWorlds()
{
  CopiesDoc d;
  BlockHandle data;
  Copies *c = d.add("Line", &data);
  c->shapes[1] = triangles({0});
  c->addAt(c->prototype(1, {"wood"}), 0);
  d.material("wood");
  CHECK(d.extract());
  const uint64_t mesh = d.placements("Line")->groups[0].mesh;
  d.world = RenderWorld();
  CHECK(d.extract() && d.placements("Line")->groups[0].mesh != mesh);
  COPIES(d, "Line", "1: wood");
  /* Two on the stack are too much for it. */
  const auto other = std::make_unique<extract::Extractor>();
  checkOk(other->extract(d.ctx(), &d.world, &d.counts), "another extractor");
  checkOk(d.world.validate(), "its world");
  CHECK(d.world.meshes.size() == 1 && d.world.placements.size() == 1);
  COPIES(d, "Line", "1: wood");
  CHECK(c->reads == 2);
}

/* What scripts are told: how many copies an object has, and what its list's names mean. */
void testListed()
{
  CopiesDoc d;
  BlockHandle a, b, plain;
  Copies *c = d.add("Line", &a), *house = d.add("House", &b, kBoth);
  c->addAt(c->prototype(1, {"wood"}), 0);
  c->addAt(0, 1, 0, "red");
  house->ownNames = {"wall", "wood"};
  house->prototype(1, {"wood", "leaf"});
  meshblock::triangle(meshblock::addMesh(d.host, "Plain", &plain), 1, 1);
  checkOk(meshblock::addObject(d.host, "Line 2", a), "Line 2");
  d.material("wood");
  litestl::util::Vector<litestl::util::string> objects;
  for (const char *name : {"Line", "House", "Plain", "Line 2"}) {
    objects.append(coredcc::formatRef(d.ctx().runtime(), *d.to(d.object(name)).tryPointer()).c_str());
  }
  const ObjectMaterials found = objectMaterials(d.host, objects);
  if (!checkOk(found.status, "asking")) {
    return;
  }
  const auto text = [&](int i) {
    std::string all = std::to_string(int(found.instances(i))) + ":";
    for (int n = 0; n < int(found.names(i).size()); n++) {
      all += std::string(" ") + found.names(i)[n].c_str() + "=" + found.from(i)[n].c_str();
    }
    return all + found.error(i).c_str();
  };
  checkText(text(0), "2: wood=name red=none", "Line", __LINE__);
  checkText(text(1), "0: wall=none wood=name leaf=none", "House", __LINE__);
  checkText(text(2), "-1:", "Plain", __LINE__);
  checkText(text(3), text(0), "Line 2", __LINE__);
  CHECK(c->reads == 1 && c->fills == 0);
  c->refuses = "no list";
  const ObjectMaterials failed = objectMaterials(d.host, objects);
  CHECK(failed.status.ok() && failed.instances(0) == -1.0 && failed.error(0) == litestl::util::string("no list"));
}

} // namespace

int main(int argc, char **argv)
{
  const std::string which = argc > 1 ? argv[1] : "";
  const std::pair<const char *, void (*)()> cases[] = {
      {"rule", testRule},       {"parts", testParts}, {"shared", testShared},   {"uvs", testUvs},
      {"changes", testChanges}, {"own", testOwn},     {"empty", testEmpty},   {"bad", testBad},         {"failing", testFailing},
      {"limits", testLimits},   {"worlds", testWorlds}, {"listed", testListed}};
  bool ran = false;
  for (const auto &[name, run] : cases) {
    if (which == name) {
      run();
      ran = true;
    }
  }
  if (!ran) {
    printf("usage: forgedcc_instances_tests rule|parts|shared|uvs|changes|own|empty|bad|failing|limits|worlds|listed\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
