/* The cut view's times (docs/plans/2026-12-19-cut-view.md, "Cost"). Run by hand, with nothing else running:
 *
 *   forgedcc_cut_times */
#include "complex_mesh.h"

#include "forgedcc/render/cut/arrange.h"
#include "forgedcc/render/cut/closed.h"
#include "forgedcc/render/cut/section.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>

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

} // namespace

int main()
{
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
      (void)cut::fillSection(section, closed, plane, false, &face);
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
