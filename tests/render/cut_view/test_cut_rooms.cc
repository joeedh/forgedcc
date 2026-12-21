/* Rooms that stay open in the cut view (docs/plans/2026-12-20-cut-view-open-rooms.md), as a script makes them: a face
 * of the room, `ubertopo.complex.setOccupancy` behind it, and the cut again; undone, saved and loaded. Then by a point in
 * the room, `ubertopo.complex.setOccupancyAt` ("Marking by a point"). */
#include "parts.h"

#include "coredcc/api/library_io.h"
#include "coredcc/api/resolve.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/lib/library.h"

#include "litestl/util/alloc.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace cutview {

namespace {

/* A block of 6 × 4 × 4 with two rooms, in triangles so that a corner can be moved, all faces looking out of their own box: by its faces alone, the cut fills both. */
bool addHouse(Host &h, double x = 0.0, double y = 0.0, double z = 0.0)
{
  litestl::util::Vector<double> xyz;
  litestl::util::Vector<uint32_t> loops, sizes;
  const Box boxes[3] = {{{0, 0, 0}, {6, 4, 4}}, {{1, 1, 1}, {3, 3, 3}}, {{4, 1, 1}, {5, 3, 3}}};
  const uint32_t sides[6][4] = {{0, 2, 3, 1}, {0, 1, 5, 4}, {1, 3, 7, 5}, {3, 2, 6, 7}, {2, 0, 4, 6}, {4, 5, 7, 6}};
  for (uint32_t b = 0; b < 3; b++) {
    for (int i = 0; i < 8; i++) {
      for (int k = 0; k < 3; k++) {
        xyz.append((i >> k) & 1 ? boxes[b].hi[k] : boxes[b].lo[k]);
      }
    }
    for (const auto &side : sides) {
      for (int v : {0, 1, 2, 0, 2, 3}) {
        loops.append(b * 8 + side[v]);
      }
      sizes.append(3);
      sizes.append(3);
    }
  }
  return checkOk(forgedcc::addSolid(h, "House", xyz, loops, sizes, x, y, z), "the house");
}

/* The cut face's area at the middle (y = 2 in the house), and whether the picture shows the cut in the middle of the first
 * room, and of the second if @p secondFilled is given. */
double areaOf(Host &h, const char *what, bool *roomFilled, bool *secondFilled = nullptr, double cutY = 2.0)
{
  RenderSettings s = dataSettings(120, 80);
  s.view = "front";
  CHECK(s.cutAt("front", cutY).ok());
  const RenderResult r = draw(h, s, what);
  printWarnings(what, r);
  CHECK(r.warningCount() == 0 && r.cutAreas().size() == 1);
  if (r.cutAreas().size() != 1) {
    return -1.0;
  }
  /* The house is framed in the middle: the first room's middle is 1 unit left of it. */
  const forgedcc::render::RenderCamera c = cameraOf(r);
  *roomFilled = r.isCut(60 - int(std::lround(80.0 / c.orthoHeight)), 40);
  if (secondFilled != nullptr) {
    *secondFilled = r.isCut(60 + int(std::lround(1.5 * 80.0 / c.orthoHeight)), 40);
  }
  const double area = atof(r.cutAreas()[0].c_str());
  printf("%s: %g, the first room is %s\n", what, area, *roomFilled ? "filled" : "open");
  return area;
}

bool near(double a, double b)
{
  return std::fabs(a - b) < 1e-3;
}

bool run(Host &h, const std::string &invocation)
{
  return checkOk(coredcc::invoke(h.context(), invocation).status(), invocation.c_str());
}

/* Marks the space holding (x, y, z) in the world. */
coredcc::Result<coredcc::PropertyBag> markAt(Host &h, double x, double y, double z, const char *value)
{
  char text[256];
  snprintf(text, sizeof(text),
           "ubertopo.complex.setOccupancyAt(object='scene.objects[\"House\"]' point=(%.17g, %.17g, %.17g) value='%s')", x, y,
           z, value);
  return coredcc::invoke(h.context(), text);
}

/* The mark on the side of the face that @p marked answers with: occupancyFront or occupancyBack, read through its path. */
int64_t markOf(Host &h, const coredcc::PropertyBag &marked)
{
  const coredcc::PropValue *face = marked.get("face"), *side = marked.get("side");
  if (!CHECK(face != nullptr && side != nullptr && face->asPointer().key.size() == 2)) {
    return -1;
  }
  const std::string path = std::string("complexes[\"House\"].faces[\"") + face->asPointer().key[1].text.c_str() + "\"]." +
                           (side->asEnum() == 0 ? "occupancyFront" : "occupancyBack");
  const coredcc::Result<coredcc::PropValue> v = coredcc::getValue(h.context(), path.c_str());
  printf("marked: %s\n", path.c_str());
  return checkOk(v.status(), path.c_str()) ? v->asEnum() : -1;
}

/* A refusal whose message holds @p says, which changes nothing. */
void refused(Host &h, double x, double y, double z, const char *says)
{
  const coredcc::Result<coredcc::PropertyBag> r = markAt(h, x, y, z, "EMPTY");
  const char *message = r.ok() ? "" : r.status().message();
  printf("(%g, %g, %g) refused: %s\n", x, y, z, message);
  CHECK(!r.ok() && strstr(message, says) != nullptr);
}

constexpr int64_t kEmpty = 2; /* topo::Occupancy::Empty */

} // namespace

void testRoomsByPoint()
{
  bool first = false, second = false;
  {
    Host h;
    if (!addHouse(h)) {
      return;
    }
    CHECK(near(areaOf(h, "no marks", &first, &second), 24.0) && first && second);
    /* Refused, each before anything changes: outside, on a face at an edge and inside a triangle, not finite. */
    refused(h, -1.0, 2.0, 2.0, "outside every space");
    refused(h, 1.0, 2.0, 2.0, "lies on a face");
    refused(h, 1.0, 1.5, 2.5, "lies on a face");
    refused(h, std::numeric_limits<double>::infinity(), 2.0, 2.0, "isn't finite");
    CHECK(near(areaOf(h, "after the refusals", &first, &second), 24.0) && first && second);

    /* Its middle marks the first room, behind its -x face (every face looks out of its own box). */
    coredcc::Result<coredcc::PropertyBag> one = markAt(h, 2.0, 2.0, 2.0, "EMPTY");
    if (checkOk(one.status(), "marking the first room")) {
      CHECK(markOf(h, *one) == kEmpty && one->get("side")->asEnum() == 1);
    }
    CHECK(near(areaOf(h, "the first room by a point", &first, &second), 20.0) && !first && second);
    coredcc::Result<coredcc::PropertyBag> two = markAt(h, 4.5, 2.0, 2.0, "EMPTY");
    CHECK(checkOk(two.status(), "marking the second room") && markOf(h, *two) == kEmpty);
    CHECK(near(areaOf(h, "the second room too", &first, &second), 18.0) && !first && !second);

    coredcc::Context &ctx = h.context();
    CHECK(checkOk(ctx.executor()->undo(ctx), "undo"));
    CHECK(near(areaOf(h, "one undone", &first, &second), 20.0) && !first && second);
    CHECK(checkOk(ctx.executor()->undo(ctx), "undo"));
    CHECK(near(areaOf(h, "both undone", &first, &second), 24.0) && first && second);
    CHECK(checkOk(ctx.executor()->redo(ctx), "redo") && checkOk(ctx.executor()->redo(ctx), "redo"));
    CHECK(near(areaOf(h, "done again", &first, &second), 18.0) && !first && !second);

    coredcc::Result<litestl::util::Vector<uint8_t>> bytes = coredcc::saveLibrary(*ctx.library());
    Host *loaded = forgedcc::newEmptyDocument();
    if (checkOk(bytes.status(), "saving") &&
        checkOk(coredcc::loadLibrary(loaded->context(), std::span<const uint8_t>(bytes->data(), size_t(bytes->size())))
                    .status(),
                "loading") &&
        checkOk(forgedcc::useFirstScene(*loaded), "its scene"))
    {
      CHECK(near(areaOf(*loaded, "loaded", &first, &second), 18.0) && !first && !second);
    }
    litestl::alloc::Delete(loaded);
  }
  {
    /* Placed away from the origin: the point is in the world, through the object's matrix. */
    Host h;
    if (addHouse(h, 10.0, -3.0, 1.0)) {
      CHECK(checkOk(markAt(h, 12.0, -1.0, 3.0, "EMPTY").status(), "marking the moved house's first room"));
      CHECK(near(areaOf(h, "the moved house", &first, &second, -1.0), 20.0) && !first && second);
    }
  }
  {
    /* A corner moved, so UberTopo's regions are out of date. */
    Host h;
    if (!addHouse(h)) {
      return;
    }
    coredcc::Context &ctx = h.context();
    const char *corner = "complexes[\"House\"].verts[0].co";
    const coredcc::Result<coredcc::PropValue> was = coredcc::getValue(ctx, corner);
    if (checkOk(was.status(), corner) &&
        checkOk(coredcc::setValueUndo(
                    ctx, corner,
                    coredcc::PropValue::ofVec3(was->component(0) - 0.01, was->component(1), was->component(2) - 0.01)),
                "moving a corner"))
    {
      CHECK(checkOk(markAt(h, 4.5, 2.0, 2.0, "EMPTY").status(), "marking after the move"));
      const double area = areaOf(h, "the second room, a corner moved", &first, &second);
      CHECK(area > 21.9 && area < 22.1 && first && !second);
    }
  }
}

void testRooms()
{
  Host h;
  if (!addHouse(h)) {
    return;
  }
  bool filled = false;
  CHECK(near(areaOf(h, "no marks", &filled), 24.0) && filled);

  /* From inside the wall in front of the first room. Its faces look out of the room, as those of every room that the
   * faces alone fill: from inside the room they aren't drawn, and the second room's are seen through them. */
  RenderSettings in = dataSettings(32, 32);
  in.faces = true;
  in.lookFrom(2.0, 0.5, 2.0, 2.0, 1.0, 2.0);
  const RenderResult seen = draw(h, in, "from inside the wall");
  const std::string face = seen.faceAt(16, 16).c_str();
  printf("the face: %s\n", face.c_str());
  if (!CHECK(face.find(".faces[") != std::string::npos)) {
    return;
  }
  const std::string mark = "ubertopo.complex.setOccupancy(face='" + face + "'";
  CHECK(run(h, mark + " side='BACK' value='EMPTY')"));
  CHECK(near(areaOf(h, "the room is empty", &filled), 20.0) && !filled);
  CHECK(run(h, mark + " side='FRONT' value='SOLID')"));
  CHECK(near(areaOf(h, "the walls are solid", &filled), 20.0) && !filled);
  coredcc::Context &ctx = h.context();
  CHECK(checkOk(ctx.executor()->undo(ctx), "undo") && checkOk(ctx.executor()->undo(ctx), "undo"));
  CHECK(near(areaOf(h, "undone", &filled), 24.0) && filled);
  CHECK(checkOk(ctx.executor()->redo(ctx), "redo"));
  CHECK(near(areaOf(h, "done again", &filled), 20.0) && !filled);

  /* Moving a corner leaves UberTopo's regions out of date; the marks still count. */
  const char *corner = "complexes[\"House\"].verts[0].co";
  const coredcc::Result<coredcc::PropValue> was = coredcc::getValue(ctx, corner);
  if (checkOk(was.status(), corner)) {
    const coredcc::PropValue to =
        coredcc::PropValue::ofVec3(was->component(0) - 0.01, was->component(1), was->component(2) - 0.01);
    CHECK(checkOk(coredcc::setValueUndo(ctx, corner, to), "moving a corner"));
    const double moved = areaOf(h, "a corner moved", &filled);
    CHECK(moved > 19.9 && moved < 20.1 && !near(moved, 20.0) && !filled);
    CHECK(checkOk(ctx.executor()->undo(ctx), "undo") && near(areaOf(h, "moved back", &filled), 20.0) && !filled);
  }

  coredcc::Result<litestl::util::Vector<uint8_t>> bytes = coredcc::saveLibrary(*ctx.library());
  if (!checkOk(bytes.status(), "saving")) {
    return;
  }
  Host *loaded = forgedcc::newEmptyDocument();
  if (checkOk(coredcc::loadLibrary(loaded->context(), std::span<const uint8_t>(bytes->data(), size_t(bytes->size()))).status(),
              "loading") &&
      checkOk(forgedcc::useFirstScene(*loaded), "its scene"))
  {
    CHECK(near(areaOf(*loaded, "loaded", &filled), 20.0) && !filled);
  }
  litestl::alloc::Delete(loaded);
}

} // namespace cutview
