/* Rooms that stay open in the cut view (docs/plans/2026-12-20-cut-view-open-rooms.md), as a script makes them: a face
 * of the room, `ubertopo.complex.setOccupancy` behind it, and the cut again; undone, saved and loaded. */
#include "parts.h"

#include "coredcc/api/library_io.h"
#include "coredcc/api/resolve.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/lib/library.h"

#include "litestl/util/alloc.h"

#include <cmath>
#include <cstdlib>

namespace cutview {

namespace {

/* A block of 6 × 4 × 4 with two rooms, in triangles so that a corner can be moved, all faces looking out of their own box: by its faces alone, the cut fills both. */
bool addHouse(Host &h)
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
  return checkOk(forgedcc::addSolid(h, "House", xyz, loops, sizes, 0, 0, 0), "the house");
}

/* The cut face's area at the middle, and whether the picture shows the cut in the middle of the first room. */
double areaOf(Host &h, const char *what, bool *roomFilled)
{
  RenderSettings s = dataSettings(120, 80);
  s.view = "front";
  CHECK(s.cutAt("front", 2.0).ok());
  const RenderResult r = draw(h, s, what);
  printWarnings(what, r);
  CHECK(r.warningCount() == 0 && r.cutAreas().size() == 1);
  if (r.cutAreas().size() != 1) {
    return -1.0;
  }
  /* The house is framed in the middle: the first room's middle is 1 unit left of it. */
  const forgedcc::render::RenderCamera c = cameraOf(r);
  *roomFilled = r.isCut(60 - int(std::lround(80.0 / c.orthoHeight)), 40);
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

} // namespace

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
