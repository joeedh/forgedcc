/* Repeated detailed bodies of a generated object as copies of one mesh, against the same document with all bodies in the
 * object's own mesh (docs/renderer/copies.md, "Bodies of a generated block"). tests/node/bodies.test.ts does it with a row of
 * posts made by script. */
#include "document.h"

#include "forgedcc/host/generated.h"
#include "forgedcc/host/render/compare.h"
#include "forgedcc/render/extract/extract.h"

#include "ubertopo/dcc/proc/generated_faces.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace generated_tests {

namespace {

/* The first pole's insulators, close enough to have some hundred pixels each. */
RenderSettings closeToPole()
{
  RenderSettings s = sized(320, 240);
  s.faces = s.normals = true;
  s.lookFrom(-1.2, -2.4, 9.8, 0.2, -0.5, 8.9);
  return s;
}

struct Drawn {
  RenderResult mesh, copies;
};
/* With the bodies in the mesh, and as copies. */
Drawn bothWays(Document &d, const RenderSettings &s, const char *what)
{
  Drawn r;
  checkOk(listGeneratedBodies(d.ctx(), false), "bodies in the mesh");
  r.mesh = draw(d, s, what);
  checkOk(listGeneratedBodies(d.ctx(), true), "bodies as copies");
  r.copies = draw(d, s, "  as copies");
  return r;
}

/* The numbers that lines of cutAreas() or overlaps() start with, sorted, as the lines go by the objects' ids. */
std::vector<double> amounts(const litestl::util::Vector<litestl::util::string> &lines)
{
  std::vector<double> out;
  for (const litestl::util::string &line : lines) {
    out.push_back(atof(line.c_str()));
  }
  std::sort(out.begin(), out.end());
  return out;
}
bool sameAmounts(const std::vector<double> &a, const std::vector<double> &b)
{
  bool same = a.size() == b.size();
  for (size_t i = 0; same && i < a.size(); i++) {
    same = std::fabs(a[i] - b[i]) <= 2e-5 * a[i];
  }
  return same;
}

/* Pictures of the same things: each pixel has the same object and face, and nearly every one the same color. */
void checkSame(const Drawn &r, const char *what)
{
  int faces = 0, colors = 0, ids = 0, bodies = 0, wires = 0, wrong = 0;
  const RenderResult &a = r.mesh, &b = r.copies;
  for (int y = 0; y < b.height; y++) {
    for (int x = 0; x < b.width; x++) {
      const int i = y * b.width + x;
      ids += a.idPixels[i] != b.idPixels[i];
      colors += a.displayPixels[i] != b.displayPixels[i];
      const std::string face = b.faceAt(x, y).c_str();
      faces += face != a.faceAt(x, y).c_str();
      const uint32_t copy = b.instancePixels[i];
      if (copy == 0 || b.isCut(x, y)) {
        continue;
      }
      /* A body has faces with names, and a wire has none. */
      const bool body = b.instanceIsBody[int(copy - 1)] != 0;
      bodies += body, wires += !body;
      wrong += body == face.empty();
    }
  }
  const RenderDifference d = compareRenders(a, b);
  printf("%s: %d pixels of bodies and %d of wires, %d wrong; %d ids, %d faces and %d colors differ; compared: %d changed\n", what,
         bodies, wires, wrong, ids, faces, colors, d.changedPixels);
  CHECK(bodies > 200 && wires > 100 && wrong == 0 && ids == 0 && faces == 0);
  CHECK(colors < 40 && d.status.ok() && d.same);
}

/* @p r with another key for each body, or for each wire. */
RenderResult otherKeys(const RenderResult &r, bool bodies)
{
  RenderResult out = r;
  for (int i = 0; i < int(out.instanceKeys.size()); i++) {
    if ((out.instanceIsBody[i] != 0) == bodies) {
      out.instanceKeys[i] = litestl::util::string((std::string("0") + out.instanceKeys[i].c_str()).c_str());
    }
  }
  return out;
}

/* In the render world, only the bodies are shaded in the object's space (RenderPlacements::Group::objectSpace). Wires keep
 * the pattern of their own mesh. */
void checkSpaces(Document &d)
{
  render::RenderWorld world;
  render::extract::Extractor extractor;
  render::extract::ExtractCounts counts;
  if (!checkOk(extractor.extract(d.ctx(), &world, &counts), "extracting")) {
    return;
  }
  int bodies = 0, wires = 0;
  for (const render::RenderPlacements &p : world.placements) {
    const dcc::Generated *block = dcc::generated_of(*d.ctx().library(), extractor.copyBlock(p.id));
    if (!CHECK(block != nullptr)) {
      continue;
    }
    for (const render::RenderPlacements::Clump &c : p.clumps) {
      const bool objectSpace = p.groups[int(c.group)].objectSpace;
      (objectSpace ? bodies : wires) += int(c.count);
      for (uint32_t row = c.first; row < c.first + c.count; row++) {
        const auto kind = dcc::generated_copy(*block, int32_t(p.places[int(row)])).kind;
        CHECK(kind == (objectSpace ? dcc::GeneratedCopy::Kind::Body : dcc::GeneratedCopy::Kind::Wire));
      }
    }
  }
  printf("%d copies have the object's space and %d their mesh's\n", bodies, wires);
  CHECK(bodies == 27 && wires == 32);
}

} // namespace

void testBodies()
{
  Document d;
  if (!d.loadKept("power-line-1") || !d.addMaterials()) {
    return;
  }
  RenderSettings s = closeToPole();
  const Drawn whole = bothWays(d, s, "the first pole");
  const PlacedMesh *m = d.mesh("Line");
  CHECK(m != nullptr && m->copies.size() == 27 && m->wires == 32);
  checkSame(whole, "whole");
  checkSpaces(d);

  /* Which body a pixel shows is told by its face, and which wire by its key. */
  CHECK(compareRenders(whole.copies, otherKeys(whole.copies, true)).same);
  CHECK(!compareRenders(whole.copies, otherKeys(whole.copies, false)).same);

  /* Through the insulators. */
  checkOk(s.cutAt("top", 8.9), "the cut");
  const Drawn cut = bothWays(d, s, "cut");
  checkSame(cut, "cut");
  int filled = 0;
  for (int i = 0; i < int(cut.copies.instancePixels.size()); i++) {
    const uint32_t copy = cut.copies.instancePixels[i];
    filled += copy != 0 && cut.copies.instanceIsBody[int(copy - 1)] != 0 && cut.copies.isCut(i % s.width, i / s.width);
  }
  const std::vector<double> areas = amounts(cut.copies.cutAreas()), shared = amounts(cut.copies.overlaps());
  printf("%d pixels of cut bodies, %d areas and %d overlaps\n", filled, int(areas.size()), int(shared.size()));
  CHECK(filled > 50 && areas.size() == 2);
  CHECK(sameAmounts(areas, amounts(cut.mesh.cutAreas())) && sameAmounts(shared, amounts(cut.mesh.overlaps())));
}

} // namespace generated_tests
