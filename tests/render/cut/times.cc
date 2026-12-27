/* The cut view's times (docs/plans/2026-12-19-cut-view.md, "Cost"). Run by hand, with nothing else running:
 *
 *   forgedcc_cut_times [bodies-x|bodies-y|row-x|row-y|grid|diagonal|long|terrain [count]]
 *
 * Without a name, the scenes of that plan. With one, the first cut of one large scene
 * (docs/plans/2026-12-26-faster-cut.md, "Goals"), once:
 * - `bodies-x` and `bodies-y`: one mesh with 2,000 separate tubes in a row along that axis.
 * - `row-x`, `row-y`, `grid` and `diagonal`: 16,000 boxes that overlap their neighbours, each an object. `long`: 16,000 apart,
 *   and one box through all of them.
 * - `terrain`: arranging the section of long ground with 2,000 poles in it. */
#include "complex_mesh.h"

#include "forgedcc/render/cut/arrange.h"
#include "forgedcc/render/cut/closed.h"
#include "forgedcc/render/cut/section.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <string>

using namespace cuttest;

namespace {

double medianOf(int n, const std::function<void()> &f)
{
  std::vector<double> t;
  for (int i = 0; i < n; i++) {
    const auto start = std::chrono::steady_clock::now();
    f();
    t.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
  }
  std::sort(t.begin(), t.end());
  return t[t.size() / 2];
}

/* A plate with a grid of round holes, cut through its thickness: each hole is a loop of the section. */
RenderMesh plate(int holes, int sides)
{
  ut::GridBuilder<double> g;
  std::vector<std::vector<ut::I3>> top, bottom;
  const int64_t pitch = 1000, all = holes * pitch, high = 256;
  top.push_back({{0, 0, high}, {all, 0, high}, {all, all, high}, {0, all, high}});
  for (int h = 0; h < holes * holes; h++) {
    std::vector<ut::I3> loop;
    for (int k = 0; k < sides; k++) {
      const double a = -2 * 3.14159265358979 * k / sides;
      loop.push_back({(h % holes) * pitch + pitch / 2 + std::lround(400 * std::cos(a)),
                      (h / holes) * pitch + pitch / 2 + std::lround(400 * std::sin(a)), high});
    }
    top.push_back(loop);
  }
  for (std::vector<ut::I3> loop : top) {
    for (size_t i = 0; i < loop.size(); i++) {
      const ut::I3 a = loop[i], b = loop[(i + 1) % loop.size()];
      g.face({{{a[0], a[1], 0}, {b[0], b[1], 0}, b, a}});
    }
    for (ut::I3 &p : loop) {
      p[2] = 0;
    }
    std::reverse(loop.begin(), loop.end());
    bottom.push_back(loop);
  }
  g.face(top);
  g.face(bottom);
  return meshOf(g);
}

void report(const char *what, const RenderWorld &world, const CutPlane &plane, int runs)
{
  CutResult r;
  WorldCut kept;
  if (!kept.cut(world, plane, &r).ok()) {
    printf("%s: not cut\n", what);
    return;
  }
  for (const CutObject &o : r.objects) {
    CHECK(o.area > 0.0); /* a time for filling nothing says nothing */
  }
  CutResult again;
  const double second = medianOf(runs, [&] { (void)kept.cut(world, plane, &again); });
  const double whole = medianOf(runs, [&] {
    WorldCut fresh;
    (void)fresh.cut(world, plane, &r);
  });
  /* The closed parts are kept from a cut a hair away: what a moving plane costs. */
  WorldCut moving;
  int step = 0;
  const double moved = medianOf(runs + 1, [&] {
    CutPlane p = plane;
    p.distance += 1e-5 * step++;
    (void)moving.cut(world, p, &r);
  });
  printf("%-52s first cut %8.2f ms, plane moved %8.2f, same again %7.2f, %d overlaps\n", what, whole, moved, second,
         int(r.overlaps.size()));
  fflush(stdout);
}

Scene boxes(int n, double spacing, double turn)
{
  Scene s;
  const RenderMesh unit = boxMesh({0, 0, 0}, {1, 1, 1});
  for (int i = 0; i < n; i++) {
    s.add(unit, Mat4d::translation({(i % 20) * spacing, (i / 20) * spacing, 0}) * Mat4d::rotation({0, 0, 1}, turn));
  }
  return s;
}

double msOf(const std::function<void()> &f)
{
  const auto start = std::chrono::steady_clock::now();
  f();
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

/* One mesh of @p n upright tubes with @p sides sides, 0.5 apart along x or y. */
RenderMesh tubes(int n, int sides, bool alongY)
{
  RenderMesh m;
  const uint32_t k = uint32_t(sides);
  for (int i = 0; i < n; i++) {
    const uint32_t at = uint32_t(i) * k * 2;
    for (uint32_t j = 0; j < k * 2; j++) {
      const double a = 2 * 3.14159265358979 * (j % k) / k, x = i * 0.5 + 0.1 * std::cos(a), y = 0.1 * std::sin(a);
      m.positions.append(float(alongY ? -y : x));
      m.positions.append(float(alongY ? x : y));
      m.positions.append(j < k ? 0.0f : 2.0f);
      m.normals.append(0.0f);
      m.normals.append(0.0f);
      m.normals.append(1.0f);
    }
    const auto triangle = [&](uint32_t a, uint32_t b, uint32_t c) {
      m.indices.append(at + a);
      m.indices.append(at + b);
      m.indices.append(at + c);
    };
    for (uint32_t j = 0; j < k; j++) {
      const uint32_t next = (j + 1) % k;
      triangle(j, next, k + next);
      triangle(j, k + next, k + j);
      if (j > 0 && j + 1 < k) {
        triangle(0, j + 1, j);
        triangle(k, k + j, k + j + 1);
      }
    }
  }
  m.computeBounds();
  return m;
}

/* @p n objects with the unit box as their mesh, and for `long` a box through all of them. */
Scene manyBoxes(const std::string &how, int n)
{
  Scene s;
  s.add(boxMesh({0, 0, 0}, {1, 1, 1}));
  const RenderObject one = s.world.objects[0];
  s.world.objects.clear();
  if (how == "long") {
    s.add(boxMesh({0, 0.25, 0}, {n * 1.5, 0.75, 1}));
    s.world.objects.last().id = uint32_t(n) + 1;
  }
  const int across = int(std::ceil(std::sqrt(double(n))));
  for (int i = 0; i < n; i++) {
    const double3 at = how == "row-x" ? double3(i * 0.75, 0, 0) :
                       how == "row-y" ? double3(0, i * 0.75, 0) :
                       how == "grid"  ? double3((i % across) * 0.75, (i / across) * 0.75, 0) :
                       how == "long"  ? double3(i * 1.5, 0, 0) :
                                        double3(i * 0.75, i * 0.75, 0);
    s.world.objects.append(one);
    s.world.objects.last().id = uint32_t(i) + 1;
    s.world.objects.last().world = Mat4d::translation(at);
  }
  return s;
}

/* The section of ground 3 long for each pole, with 20,000 points on top, and the poles' squares below them. */
Vector<forgedcc::render::cut::Piece> terrain(int poles)
{
  Vector<forgedcc::render::cut::Piece> pieces;
  const auto outline = [&](const std::vector<double2> &p) {
    for (size_t i = 0; i < p.size(); i++) {
      const double2 a = p[i], b = p[(i + 1) % p.size()];
      pieces.append({double2(float(a[0]), float(a[1])), double2(float(b[0]), float(b[1]))});
    }
  };
  const int points = 20000;
  const double wide = poles * 3.0;
  std::vector<double2> ground = {{0, -20}, {wide, -20}};
  for (int i = points; i >= 0; i--) {
    ground.push_back({wide * i / points, 3 * std::sin(i * 0.003)});
  }
  outline(ground);
  for (int i = 0; i < poles; i++) {
    const double x = i * 3 + 1;
    outline({{x, -6}, {x + 0.3, -6}, {x + 0.3, -5}, {x, -5}});
  }
  return pieces;
}

int large(const std::string &name, int count)
{
  namespace cut = forgedcc::render::cut;
  if (name == "terrain") {
    const Vector<cut::Piece> pieces = terrain(count > 0 ? count : 2000);
    cut::Arrangement r;
    const double ms = msOf([&] { r = cut::arrange(std::span<const cut::Piece>(pieces.data(), pieces.size())); });
    CHECK(r.ok && r.crossings == 0);
    printf("terrain: %d points arranged in %.1f ms\n", int(r.points.size()), ms);
    return failures;
  }
  const bool bodies = name == "bodies-x" || name == "bodies-y";
  if (!bodies && name != "row-x" && name != "row-y" && name != "grid" && name != "diagonal" && name != "long") {
    printf("no scene %s\n", name.c_str());
    return 1;
  }
  Scene s;
  if (bodies) {
    s.add(tubes(count > 0 ? count : 2000, 256, name == "bodies-y"));
  }
  else {
    s = manyBoxes(name, count > 0 ? count : 16000);
  }
  WorldCut kept;
  CutResult r;
  bool ok = false;
  const double ms = msOf([&] { ok = kept.cut(s.world, planeAt({0, 0, 0.7}, {0, 0, 1}), &r).ok(); });
  double area = 0.0, shared = 0.0;
  for (const CutObject &o : r.objects) {
    CHECK(!o.crossing && !o.overlapsUnknown);
    area += o.area;
  }
  for (const cut::Overlap &o : r.overlaps) {
    shared += o.area;
  }
  CHECK(ok && area > 0.0);
  printf("%s: first cut %.1f ms, area %.4f, %d overlaps of %.4f\n", name.c_str(), ms, area, int(r.overlaps.size()), shared);
  return failures;
}

} // namespace

int main(int argc, char **argv)
{
  if (argc > 1) {
    return large(argv[1], argc > 2 ? std::atoi(argv[2]) : 0) == 0 ? 0 : 1;
  }
  const CutPlane aslant = planeAt({0, 0, 0.5}, {0.005, 0.01, 1});
  report("100 boxes apart", boxes(100, 1.6, 0.1).world, aslant, 41);
  report("100 boxes that overlap their neighbours", boxes(100, 0.9, 0.1).world, aslant, 41);
  report("400 boxes that overlap their neighbours", boxes(400, 0.9, 0.1).world, aslant, 11);
  Scene many;
  for (int i = 0; i < 3000; i++) { /* meshes of their own, all cut */
    many.add(boxMesh({0, 0, 0}, {1, 1, 1}), Mat4d::translation({(i % 60) * 1.6, (i / 60) * 1.6, 0}));
  }
  report("3000 boxes apart, level", many.world, planeAt({0, 0, 0.5}, {0, 0, 1}), 5);
  const RenderMesh sphere = ball(158), holes = plate(32, 24);
  for (const RenderMesh *m : {&sphere, &holes}) {
    const bool round = m == &sphere;
    Scene s;
    s.add(*m);
    const CutPlane plane = round ? planeAt({0, 0, 0.1}, {0.1, 0.2, 1}) : planeAt({0, 0, 0.5}, {0, 0, 1});
    char name[96];
    snprintf(name, sizeof(name), "a %s of %u triangles", round ? "sphere" : "plate", m->triangleCount());
    report(name, s.world, plane, 9);
    namespace cut = forgedcc::render::cut;
    const double tolerance = cut::snapTolerance(*m);
    cut::ClosedMesh closed;
    printf("  its closed part %.2f ms\n", medianOf(9, [&] { closed = cut::closedPart(*m, tolerance); }));
    cut::Section section;
    const double trace = medianOf(9, [&] { section = cut::traceSection(closed, plane, tolerance); });
    RenderMesh clipped;
    const double clip = medianOf(9, [&] {
      clipped = RenderMesh();
      (void)cut::clipMesh(*m, plane, tolerance, &clipped);
    });
    const double fill = medianOf(5, [&] {
      RenderMesh face;
      (void)cut::fillSection(section, closed, plane, &face);
    });
    Vector<cut::Piece> pieces;
    for (const cut::Segment &g : section.segments) {
      pieces.append({double2(g.a[0], g.a[1]), double2(g.b[0], g.b[1])});
    }
    const double arrange =
        medianOf(5, [&] { (void)cut::arrange(std::span<const cut::Piece>(pieces.data(), pieces.size())); });
    printf("  %d segments: clipping %.2f ms, tracing %.2f, filling %.2f, of which arranging %.2f\n",
           int(section.segments.size()), clip, trace, fill, arrange);
  }
  {
    Scene two;
    two.add(holes);
    two.add(holes, Mat4d::translation({0.3, 0.2, 0}));
    report("two of the plates over each other", two.world, planeAt({0, 0, 0.5}, {0, 0, 1}), 3);
  }
  return failures == 0 ? 0 : 1;
}
