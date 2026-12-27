/* The cut view through generated objects (docs/plans/2026-12-25-generated-output.md, "Stage 4"). What is solid and what is a
 * room comes from the bodies, and nobody marks anything. The areas are compared with sections of the triangles. */
#include "document.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

namespace generated_tests {

namespace {

const char *const kViews[3] = {"right", "front", "top"};

struct Segment {
  double a[2], b[2];
};

/* The area that closed segments enclose. A segment's inside is on the side where a line away from it meets the others an odd
 * number of times: the normals don't tell, as the lowest floor of an extruded solid looks into it. */
double enclosed(const std::vector<Segment> &segments)
{
  double area = 0.0;
  for (const Segment &s : segments) {
    const double middle[2] = {0.5 * (s.a[0] + s.b[0]), 0.5 * (s.a[1] + s.b[1])};
    const double left[2] = {s.a[1] - s.b[1], s.b[0] - s.a[0]};
    int crossings = 0;
    for (const Segment &o : segments) {
      const double sa = left[0] * (o.a[1] - middle[1]) - left[1] * (o.a[0] - middle[0]);
      const double sb = left[0] * (o.b[1] - middle[1]) - left[1] * (o.b[0] - middle[0]);
      if (&o != &s && (sa < 0.0) != (sb < 0.0)) {
        const double t = sa / (sa - sb);
        const double at[2] = {o.a[0] + t * (o.b[0] - o.a[0]) - middle[0], o.a[1] + t * (o.b[1] - o.a[1]) - middle[1]};
        crossings += at[0] * left[0] + at[1] * left[1] > 0.0;
      }
    }
    area += (crossings % 2 != 0 ? 0.5 : -0.5) * (s.a[0] * s.b[1] - s.a[1] * s.b[0]);
  }
  return area;
}

/* Adds where the triangle with the corners @p p meets the plane where the coordinate @p axis is @p at. */
void addSection(const double (&p)[3][3], int axis, double at, std::vector<Segment> *segments)
{
  const int u = (axis + 1) % 3, v = (axis + 2) % 3;
  double cut[2][2];
  int points = 0;
  for (int k = 0; k < 3; k++) {
    const double *a = p[k], *b = p[(k + 1) % 3];
    const double da = a[axis] - at, db = b[axis] - at;
    if ((da < 0.0) != (db < 0.0)) {
      const double t = da / (da - db);
      cut[points][0] = a[u] + t * (b[u] - a[u]);
      cut[points][1] = a[v] + t * (b[v] - a[v]);
      points++;
    }
  }
  if (points == 2) {
    segments->push_back({{cut[0][0], cut[0][1]}, {cut[1][0], cut[1][1]}});
  }
}

/* The area in which the plane where the coordinate @p axis is @p at cuts each placement's body, added up. */
double sectionArea(const PlacedMesh &m, int axis, double at)
{
  std::map<int, std::vector<Segment>> bodies;
  for (int part = 0; part < int(m.parts.size()); part++) {
    std::vector<Segment> &segments = bodies[m.face(m.parts[part].face).placement];
    for (uint32_t i = m.parts[part].first_index; i < m.index_end(size_t(part)); i += 3) {
      double p[3][3];
      for (uint32_t k = 0; k < 9; k++) {
        p[k / 3][k % 3] = double(m.positions[3 * size_t(m.indices[i + k / 3]) + k % 3]);
      }
      addSection(p, axis, at, &segments);
    }
  }
  double area = 0.0;
  for (const auto &[placement, segments] : bodies) {
    area += enclosed(segments);
  }
  return area;
}

/* The same of the wires, each with the whole section of its tube. */
double wireSections(Document &d, const char *block, int axis, double at)
{
  double area = 0.0;
  for (const WireTube &t : wireTubes(d, block)) {
    std::vector<Segment> segments;
    for (size_t i = 0; i < t.indices.size(); i += 3) {
      double p[3][3];
      for (size_t k = 0; k < 9; k++) {
        p[k / 3][k % 3] = t.positions[3 * size_t(t.indices[i + k / 3]) + k % 3];
      }
      addSection(p, axis, at, &segments);
    }
    area += enclosed(segments);
  }
  return area;
}

int cutPixels(const RenderResult &r)
{
  int n = 0;
  for (int y = 0; y < r.height; y++) {
    for (int x = 0; x < r.width; x++) {
      n += r.isCut(x, y);
    }
  }
  return n;
}

/* A picture of the objects that @p s has, cut where the coordinate @p axis is @p at. */
RenderResult drawCut(Document &d, RenderSettings s, int axis, double at)
{
  char what[64];
  snprintf(what, sizeof(what), "%s, cut at %.3f", kViews[axis], at);
  s.view = kViews[axis];
  checkOk(s.cutAt(kViews[axis], at), what);
  return draw(d, s, what);
}

/* The area of the cut face of the object @p ref, or -1 if the result doesn't name it. */
double areaOf(const RenderResult &r, const std::string &ref)
{
  const auto lines = r.cutAreas();
  for (const auto &line : lines) {
    if (strstr(line.c_str(), ref.c_str()) != nullptr) {
      return atof(line.c_str());
    }
  }
  return -1.0;
}

/* The building's walls are sheets, and its storeys are rooms: wherever a plane goes through, nothing is filled. A plane that
 * goes only through the parapet cuts a sheet that is open above, and the cut says so as it does of a complex. */
void nothingFilled(Document &d)
{
  RenderSettings s = sized(192, 144);
  const std::string house = d.ref("scene.objects[\"House\"]");
  s.isolate(house.c_str());
  draw(d, s, "whole");
  const PlacedMesh *m = d.mesh("House");
  if (m == nullptr) {
    return;
  }
  for (int axis = 0; axis < 3; axis++) {
    for (const double part : {0.05, 0.25, 0.5, 0.75, 0.95}) {
      const RenderResult r = drawCut(d, s, axis, m->lo[axis] + part * (m->hi[axis] - m->lo[axis]));
      const bool parapet = axis == 2 && part == 0.95;
      CHECK(r.cutAreaCount == 1 && areaOf(r, house) == 0.0 && cutPixels(r) == 0);
      CHECK(r.warningCount() == (parapet ? 1 : 0));
      CHECK(!parapet || warningsWith(r, "'House' isn't a closed solid, so its cut face isn't filled.") == 1);
    }
  }
}

} // namespace

void testCutBuilding()
{
  Document d;
  if (!d.loadKept("building-1") || !d.addMaterials()) {
    return;
  }
  nothingFilled(d);

  /* The wall of a complex beside the building is filled as ever, in the same picture. */
  const PlacedMesh &m = *d.mesh("House");
  const double x0 = m.hi[0] + 1.0, y0 = 0.5 * (m.lo[1] + m.hi[1]) - 0.25;
  litestl::util::Vector<double> xyz;
  litestl::util::Vector<uint32_t> loops, sizes;
  for (int i = 0; i < 8; i++) {
    for (const double c : {i & 1 ? 4.0 : 0.0, i & 2 ? 0.5 : 0.0, i & 4 ? 3.0 : 0.0}) {
      xyz.append(c);
    }
  }
  for (const uint32_t v : {0, 2, 3, 1, 0, 1, 5, 4, 1, 3, 7, 5, 3, 2, 6, 7, 2, 0, 4, 6, 4, 5, 7, 6}) {
    loops.append(v);
  }
  for (int i = 0; i < 6; i++) {
    sizes.append(4u);
  }
  checkOk(addSolid(*d.h, "Garden wall", xyz, loops, sizes, x0, y0, 0.0), "a wall");
  const std::string house = d.ref("scene.objects[\"House\"]"), wall = d.ref("scene.objects[\"Garden wall\"]");
  RenderSettings s = sized(192, 144);
  s.isolate(house.c_str());
  s.isolate(wall.c_str());
  const RenderResult both = drawCut(d, s, 1, y0 + 0.25);
  CHECK(both.cutAreaCount == 2 && areaOf(both, house) == 0.0 && std::fabs(areaOf(both, wall) - 12.0) < 1e-3);
  CHECK(cutPixels(both) > 100 && warningsWith(both, "closed solid") == 0);

  /* Nothing is said when the plane doesn't reach the building either. */
  RenderSettings alone = sized(192, 144);
  alone.isolate(house.c_str());
  const RenderResult before = drawCut(d, alone, 1, m.lo[1] - 1.0);
  CHECK(before.cutAreaCount == 0 && warningsWith(before, "House") == 0);
}

/* The poles are solid: each cut face has the area of its section. So have the insulators, which stand apart, and the wires. An arm
 * crosses its pole, and what both have is filled once. */
void testCutPoles()
{
  Document d;
  if (!d.loadKept("power-line-1") || !d.addMaterials()) {
    return;
  }
  draw(d, sized(192, 144), "whole");
  const struct {
    const char *block;
    int axis;
    double at;
  } cuts[] = {{"Poles", 2, 1.0}, {"Poles", 2, 7.5}, {"Poles", 1, 0.02}, {"Poles", 0, 131.95},
              {"Line", 2, 3.0},  {"Line", 2, 8.9}};
  for (const auto &cut : cuts) {
    const std::string object = d.ref(std::string("scene.objects[\"") + cut.block + "\"]");
    RenderSettings s = sized(192, 144);
    s.isolate(object.c_str());
    const RenderResult r = drawCut(d, s, cut.axis, cut.at);
    const double wires = wireSections(d, cut.block, cut.axis, cut.at);
    const double area = areaOf(r, object), expected = sectionArea(*d.wholeMesh(cut.block), cut.axis, cut.at) + wires;
    printf("%s: %g filled, %g by the triangles, %g of it wires\n", cut.block, area, expected, wires);
    CHECK(expected > 0.01 && std::fabs(area - expected) < 1e-3 * expected);
    CHECK(r.warningCount() == 0);
  }
  const std::string line = d.ref("scene.objects[\"Line\"]");
  RenderSettings s = sized(192, 144);
  s.isolate(line.c_str());
  const double crossing = areaOf(drawCut(d, s, 2, 6.0), line) - wireSections(d, "Line", 2, 6.0);
  const double both = sectionArea(*d.wholeMesh("Line"), 2, 6.0), poles = sectionArea(*d.mesh("Poles"), 2, 6.0);
  printf("an arm across its pole: %g filled, %g by the triangles, %g of it poles\n", crossing, both, poles);
  CHECK(crossing > poles + 0.1 && crossing < both - 0.005);
}

/* A mirrored placement turns its triangles round, and its rooms stay rooms. The solid one is in procedural.test.ts. */
void testCutMirrored()
{
  Document d;
  if (!d.loadKept("building-1") || !d.addMaterials()) {
    return;
  }
  CHECK(d.set("graphs[\"building\"].nodes[#174].inputs.mirrored", PropValue::ofBool(true)));
  nothingFilled(d);
  const PlacedMesh *m = d.mesh("House");
  if (m == nullptr || !CHECK(m->placements.size() == 1)) {
    return;
  }
  const auto &f = m->placements[0].matrix.m;
  const double determinant = f[0][0] * (f[1][1] * f[2][2] - f[1][2] * f[2][1]) -
                             f[0][1] * (f[1][0] * f[2][2] - f[1][2] * f[2][0]) +
                             f[0][2] * (f[1][0] * f[2][1] - f[1][1] * f[2][0]);
  CHECK(std::fabs(determinant + 1.0) < 1e-9);
}

} // namespace generated_tests
