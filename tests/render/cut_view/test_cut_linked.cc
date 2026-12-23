/* The cut view with several objects that share one complex (cut_view/parts.h). Those that the plane cuts alike share the cut
 * mesh and the cut face too: SceneCut::apply (host/render/cut.cc) has to lend each to the world once. */
#include "parts.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/api/resolve.h"
#include "coredcc/command/block_edits.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/lib/block_list.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace cutview {

namespace {

using coredcc::PropValue;
using litestl::util::string;

constexpr double kPi = 3.14159265358979323846;

coredcc::BlockHandle objectBlock(Host &h, const char *name)
{
  coredcc::BlockHandle found;
  h.context().library()->forEach([&](coredcc::BlockHandle b, const coredcc::Datablock &d) {
    found = d.type() == coredcc::TypeId::of(coredcc::kObjectType) && strcmp(d.name().c_str(), name) == 0 ? b : found;
  });
  return found;
}

std::string dataOf(Host &h, const char *name)
{
  const std::string path = std::string("scene.objects[\"") + name + "\"].data";
  const coredcc::Result<PropValue> v = coredcc::getValue(h.context(), path.c_str());
  return checkOk(v.status(), path.c_str()) ? coredcc::formatRef(h.context().runtime(), *v->tryPointer()).c_str() : "";
}

/* A copy of the object `from` with the same complex, as core.object.duplicate makes it, placed as @p p says and with its
 * name. @p p's solid must be that of `from`. */
bool addLinked(Host &h, const char *from, const Part &p)
{
  coredcc::Context &ctx = h.context();
  const coredcc::BlockHandle source = objectBlock(h, from);
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(coredcc::kDuplicateObjectCommand);
  coredcc::PropertyBag in = def->newInputs();
  const bool set = in.set("objects", coredcc::blockList(*ctx.library(), std::span<const coredcc::BlockHandle>(&source, 1))).ok() &&
                   in.set("linkData", PropValue::ofBool(true)).ok();
  if (!CHECK(set) || !checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), "duplicating")) {
    return false;
  }
  /* The copy is the scene's last object. */
  const coredcc::Result<PropValue> count = coredcc::getValue(ctx, "scene.objects.length");
  if (!checkOk(count.status(), "counting the objects")) {
    return false;
  }
  const std::string path = "scene.objects[" + std::to_string(count->asInt() - 1) + "].";
  const coredcc::Result<PropValue> copy = coredcc::getValue(ctx, path.substr(0, path.size() - 1).c_str());
  const coredcc::CommandDef *rename = ctx.runtime().ext<coredcc::CommandRegistry>().find(coredcc::kRenameBlockCommand);
  coredcc::PropertyBag named = rename->newInputs();
  if (!checkOk(copy.status(), "the copy") || !checkOk(named.set("block", *copy), "the copy") ||
      !checkOk(named.set("name", PropValue::ofString(p.name)), "its name") ||
      !checkOk(ctx.executor()->run(ctx, *rename, std::move(named)).status(), "naming it"))
  {
    return false;
  }
  const struct {
    const char *field;
    double3 v;
  } fields[] = {{"scale", p.scale}, {"rotationEuler", p.turn}, {"location", p.move}};
  for (const auto &f : fields) {
    const std::string at = path + "transform." + f.field;
    if (!checkOk(coredcc::setValueUndo(ctx, at.c_str(), PropValue::ofVec3(f.v[0], f.v[1], f.v[2])), at.c_str())) {
      return false;
    }
  }
  return CHECK(dataOf(h, p.name) == dataOf(h, from));
}

/* The first part as it is, and the others as linked copies of it. */
bool addAllLinked(Host &h, const std::vector<Part> &parts)
{
  bool ok = add(h, parts[0]);
  for (size_t i = 1; ok && i < parts.size(); i++) {
    ok = addLinked(h, parts[0].name, parts[i]);
  }
  return ok;
}

/* @p p with another name, moved by @p move. */
Part copyOf(const Part &p, const char *name, double3 move)
{
  Part q = p;
  q.name = name;
  q.move = move;
  return q;
}

struct Area {
  const char *name;
  double area;
};

/* @p r names exactly these objects, in this order, with these areas. */
bool areasAre(Host &h, const RenderResult &r, const std::vector<Area> &want)
{
  const auto lines = r.cutAreas();
  bool same = lines.size() == want.size();
  for (int i = 0; i < int(lines.size()); i++) {
    printf("  area: %s\n", lines[i].c_str());
    same = same && strstr(lines[i].c_str(), objectNamed(h, want[size_t(i)].name).c_str()) != nullptr &&
           std::fabs(atof(lines[i].c_str()) - want[size_t(i)].area) < 1e-6;
  }
  return same;
}

/* Two equal cuts of @p parts, each with the areas @p want and the picture that rays through the parts give. The second
 * makes and uploads nothing. */
RenderResult cutTwice(Host &h, const RenderSettings &s, const std::vector<Part> &parts, const Plane &plane,
                      const std::vector<Area> &want, const char *what)
{
  RenderSettings t = s;
  setPlane(&t, plane);
  const RenderResult a = draw(h, t, what), b = draw(h, t, what);
  for (const RenderResult *r : {&a, &b}) {
    const Compared c = compare(h, *r, parts, &plane);
    print(what, c);
    CHECK(c.wrong == 0 && c.stray == 0 && c.cut > 100);
    CHECK(areasAre(h, *r, want));
    CHECK(r->warningCount() == 0 && r->ids().size() == want.size());
  }
  CHECK(b.meshesUploaded == 0 && b.bytesUploaded == 0.0);
  CHECK(a.displayPixels.size() == b.displayPixels.size() &&
        memcmp(a.displayPixels.data(), b.displayPixels.data(), a.displayPixels.size() * 4) == 0);
  return b;
}

/* A tray of 2 by 1 by 1 with walls of 0.25. Cut at its y = 0: 2 less 1.5 by 0.75. */
Part leg()
{
  return tray("A", {-1, -0.5, 0}, {1, 0.5, 1}, 0.25);
}
constexpr double kMiddle = 0.875;
/* In its wall, at y = 0.375. */
constexpr double kWall = 2.0;
/* At its x = 0: 1 less 0.5 by 0.75. */
constexpr double kAcross = 0.625;

const Plane kFront = {{0, 0, 0}, {0, -1, 0}};

} // namespace

/* Objects that the plane cuts alike, and then at other places; uncut again afterwards; and one of them hidden. */
void testLinked()
{
  Host h;
  const Part a = leg();
  Part mirrored = copyOf(a, "C", {-3, 0, 0});
  mirrored.scale = double3(-1, 1, 1);
  const std::vector<Part> alike = {a, copyOf(a, "B", {3, 0, 0}), mirrored};
  if (!addAllLinked(h, alike)) {
    return;
  }
  RenderSettings s = dataSettings(320, 192);
  const RenderResult whole = draw(h, s, "never cut");
  cutTwice(h, s, alike, kFront, {{"A", kMiddle}, {"B", kMiddle}, {"C", kMiddle}}, "cut alike");

  /* A plane in the wall, on both sides of it: other meshes, shared in the same way. */
  cutTwice(h, s, alike, {{0, 0.375, 0}, {0, -1, 0}}, {{"A", kWall}, {"B", kWall}, {"C", kWall}}, "in the wall");
  cutTwice(h, s, alike, kFront, {{"A", kMiddle}, {"B", kMiddle}, {"C", kMiddle}}, "back again");

  /* Hidden for the render, one after the other. */
  for (const char *hidden : {"A", "B"}) {
    RenderSettings t = s;
    t.hide(string(objectNamed(h, hidden).c_str()));
    std::vector<Part> shown;
    std::vector<Area> want;
    for (const Part &p : alike) {
      if (strcmp(p.name, hidden) != 0) {
        shown.push_back(p);
        want.push_back({p.name, kMiddle});
      }
    }
    cutTwice(h, t, shown, kFront, want, (std::string("without ") + hidden).c_str());
  }

  /* The renderer refuses the frame, after the cut: the meshes are put back all the same. */
  RenderSettings refused = s;
  setPlane(&refused, kFront);
  refused.outline.on = true;
  refused.outline.width = 20;
  const RenderResult bad = forgedcc::renderDocument(h, refused);
  printf("refused: %s\n", bad.status.ok() ? "no" : bad.status.message());
  CHECK(!bad.status.ok() && strstr(bad.status.message(), "meshes") == nullptr && bad.cutMs > 0.0);
  cutTwice(h, s, alike, kFront, {{"A", kMiddle}, {"B", kMiddle}, {"C", kMiddle}}, "after a refused render");

  const RenderResult last = draw(h, s, "not cut again");
  CHECK(memcmp(last.displayPixels.data(), whole.displayPixels.data(), last.displayPixels.size() * 4) == 0);
}

/* Objects that the plane cuts at different places, moved and turned, and two of them alike. */
void testLinkedPlaces()
{
  Host h;
  const Part a = leg();
  Part turned = copyOf(a, "Turned", {0, 0, 2});
  turned.turn = double3(0, 0, 0.5 * kPi);
  const std::vector<Part> parts = {a, copyOf(a, "Moved", {3, -0.375, 0}), turned, copyOf(a, "Alike", {3, 0, 2})};
  if (!addAllLinked(h, parts)) {
    return;
  }
  cutTwice(h, dataSettings(128, 96), parts, kFront,
           {{"A", kMiddle}, {"Moved", kWall}, {"Turned", kAcross}, {"Alike", kMiddle}}, "different places");
}

/* Objects that share a complex and overlap; a third, apart, still has the face that they share with it whole. */
void testLinkedOverlap()
{
  Host h;
  const Part a = box("A", {0, 0, 0}, {1, 1, 1});
  const std::vector<Part> parts = {a, copyOf(a, "B", {0.75, 0, 0}), copyOf(a, "Apart", {3, 0, 0}),
                                   copyOf(a, "Apart too", {5, 0, 0})};
  if (!addAllLinked(h, parts)) {
    return;
  }
  const Plane plane = {{0, 0.5, 0}, {0, -1, 0}};
  const RenderResult r = cutTwice(h, dataSettings(160, 64), parts, plane,
                                  {{"A", 1}, {"B", 1}, {"Apart", 1}, {"Apart too", 1}}, "overlapping");
  const auto overlaps = r.overlaps();
  CHECK(overlaps.size() == 1 &&
        ("0.25 " + objectNamed(h, "A") + " and " + objectNamed(h, "B")) == overlaps[0].c_str());

  /* In one place: all of the face is shared. */
  Host same;
  const std::vector<Part> two = {a, copyOf(a, "B", {0, 0, 0})};
  if (!addAllLinked(same, two)) {
    return;
  }
  RenderSettings s = dataSettings(64, 64);
  setPlane(&s, plane);
  for (int i = 0; i < 2; i++) {
    const RenderResult both = draw(same, s, "in one place");
    CHECK(areasAre(same, both, {{"A", 1}, {"B", 1}}));
    CHECK(both.overlaps().size() == 1 && atof(both.overlaps()[0].c_str()) == 1.0);
  }
}

} // namespace cutview
