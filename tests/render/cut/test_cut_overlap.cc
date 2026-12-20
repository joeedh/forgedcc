/* Overlaps between the cut faces of objects (docs/plans/2026-12-19-cut-view.md, "Overlaps" and "Tests"). No GPU.
 *
 *   forgedcc_cut_overlap_tests known|random|touching|long|copies */
#include "cut_cases.h"

#include <algorithm>
#include <cmath>

using namespace cuttest;
using forgedcc::render::cut::Overlap;

namespace {

const CutPlane kMiddle = planeAt({0, 0, 0.5}, {0, 0, 1});

/* Two that overlap: the faces cover each object's area once, with the overlap in the first one's shared face. */
void known()
{
  Scene s;
  s.add(boxMesh({0, 0, 0}, {4, 4, 1}));
  s.add(boxMesh({3, 1, 0}, {3.5, 9, 1}));
  Cut c(s.world, kMiddle);
  CHECK(c.r.overlaps.size() == 1 && c.r.shared.size() == 1);
  CHECK(c.r.overlaps[0].first == 0 && c.r.overlaps[0].second == 1 && c.r.shared[0].object == 0);
  CHECK_NEAR(c.r.overlaps[0].area, 1.5, 1.5e-6);
  CHECK_NEAR(c.r.objects[0].area, 16.0, 1.6e-5);
  CHECK_NEAR(c.r.objects[1].area, 4.0, 4e-6);
  CHECK_NEAR(c.ownArea(s.world, 0), 14.5, 1.5e-5);
  CHECK_NEAR(c.ownArea(s.world, 1), 2.5, 2.5e-6);
  CHECK_NEAR(c.sharedArea(s.world, 0), 1.5, 1.5e-6);

  /* Three over one spot, the same ones out of order, and one wholly inside the others. */
  Scene t;
  t.add(boxMesh({1.5, 1.5, 0}, {5, 3, 1}));
  t.add(boxMesh({0, 0, 0}, {4, 4, 1}));
  t.add(boxMesh({1, 1, 0}, {2, 2, 1}));
  const Cut d(t.world, kMiddle);
  CHECK(d.r.overlaps.size() == 3 && d.r.shared.size() == 2);
  const double expected[3] = {3.75, 0.25, 1.0}; /* 0 and 1, 0 and 2, 1 and 2 */
  for (int i = 0; i < int(d.r.overlaps.size()); i++) {
    CHECK_NEAR(d.r.overlaps[i].area, expected[i], 1e-6 * expected[i]);
  }
  CHECK(d.r.objects[2].face == 0);
  CHECK_NEAR(d.r.objects[2].area, 1.0, 1e-6);
  CHECK_NEAR(d.sharedArea(t.world, 0), 3.75, 4e-6);
  CHECK_NEAR(d.sharedArea(t.world, 1), 0.75, 1e-6);
  CHECK_NEAR(d.ownArea(t.world, 0), 1.5, 2e-6);
  CHECK_NEAR(d.ownArea(t.world, 1), 16 - 3.75 - 0.75, 2e-5);

  /* Mirrored, with a wall between two cells and a cavity in one: the cavity stays empty in the faces made again. */
  Solids cells;
  cells.box({0, 0, 0}, {4, 4, 1});
  cells.box({4, 0, 0}, {8, 4, 1});
  cells.box({1, 1, 0.125}, {3, 3, 0.875}, true);
  for (double x : {1.0, -1.0}) {
    Scene m;
    m.add(cells.mesh(), Mat4d::scaling({x, 1, 1}));
    m.add(boxMesh({x * 8 - 0.5, 1, 0}, {x * 8 + 0.5, 2, 1}));
    const Cut e(m.world, kMiddle);
    CHECK(e.r.overlaps.size() == 1);
    CHECK_NEAR(e.r.objects[0].area, 28.0, 2.8e-5);
    CHECK_NEAR(e.ownArea(m.world, 0), 27.5, 2.8e-5);
    CHECK_NEAR(e.sharedArea(m.world, 0), 0.5, 1e-6);
  }

  /* A lid on a box: cut across both, two faces; cut where they touch, the box is filled and the lid gone. */
  Scene l;
  l.add(boxMesh({0, 0, 0}, {2, 2, 1}));
  l.add(boxMesh({-0.1, -0.1, 1}, {2.1, 2.1, 1.1}));
  const Cut across(l.world, planeAt({1, 1, 1}, {0, 1, 0}));
  CHECK(across.r.overlaps.size() == 0 && across.r.shared.size() == 0);
  CHECK_NEAR(across.r.objects[0].area, 2.0, 1e-6);
  CHECK_NEAR(across.r.objects[1].area, 0.22, 1e-6);
  const Cut between(l.world, planeAt({1, 1, 1}, {0, 0, 1}));
  CHECK(between.r.objects[1].state == CutState::LeftOut);
  CHECK_NEAR(between.r.objects[0].area, 4.0, 1e-5);
}

/* Turned boxes as separate objects, against their exact sections. */
void random()
{
  Random r(40);
  for (int n : {2, 3, 10, 40}) {
    for (int k = 0; k < (n == 40 ? 12 : 40); k++) {
      const double room = 0.6 * std::cbrt(double(n));
      const double3 at(room / 2, room / 2, room / 2);
      const CutPlane plane = planeAt(at, r.direction());
      const Cover frame(plane, at);
      Scene s;
      std::vector<std::vector<double2>> sections;
      for (int i = 0; i < n; i++) {
        const Mat4d m = Mat4d::translation({r.between(0, room), r.between(0, room), r.between(0, room)}) * r.turn() *
                        Mat4d::scaling({r.below(4) == 0 ? -1.0 : 1.0, 1, 1});
        s.add(boxMesh({0, 0, 0}, {1, 1, 1}), m);
        sections.push_back(boxSection(m, plane, frame));
      }
      const Cut c(s.world, plane);
      std::vector<std::vector<double>> found(size_t(n), std::vector<double>(size_t(n), 0.0));
      for (const Overlap &o : c.r.overlaps) {
        CHECK(o.first < o.second);
        found[size_t(o.first)][size_t(o.second)] = o.area;
      }
      for (size_t j = 0; j < size_t(n); j++) {
        CHECK_NEAR(c.r.objects[int(j)].area, sharedArea(sections[j], sections[j]), 2e-6);
        CHECK(!c.r.objects[int(j)].overlapsUnknown && !c.r.objects[int(j)].crossing);
        for (size_t i = 0; i < j; i++) {
          CHECK_NEAR(found[i][j], sharedArea(sections[i], sections[j]), 2e-6);
        }
      }
      /* Every point is covered by one face: the own face of its only object, or the shared face of the first. */
      std::vector<Cover> own, shared;
      for (int i = 0; i < n; i++) {
        own.push_back(frame);
        shared.push_back(frame);
        if (c.r.objects[i].face != 0) {
          own.back().add(*c.cut.find(c.r.objects[i].face), s.world.objects[i].world);
        }
        for (const auto &x : c.r.shared) {
          if (x.object == i) {
            shared.back().add(*c.cut.find(x.mesh), s.world.objects[i].world);
          }
        }
      }
      for (int q = 0; q < 60; q++) {
        const double2 p(r.between(-room / 2, room / 2), r.between(-room / 2, room / 2));
        int first = -1, count = 0;
        bool near = false; /* to some border: floats decide there */
        for (int i = 0; i < n; i++) {
          double least = sections[size_t(i)].size() < 3 ? -1.0 : 1.0;
          for (size_t e = 0; e < sections[size_t(i)].size(); e++) {
            const double2 a = sections[size_t(i)][e], d = sections[size_t(i)][(e + 1) % sections[size_t(i)].size()] - a;
            least = std::fmin(least, (d[0] * (p - a)[1] - d[1] * (p - a)[0]) / std::sqrt(d.dot(d) + 1e-30));
          }
          near = near || std::fabs(least) < 1e-4;
          if (least > 0.0) {
            first = first < 0 ? i : first;
            count++;
          }
        }
        for (int i = 0; i < n && !near; i++) {
          CHECK(own[size_t(i)].covers(p) == (count == 1 && i == first));
          CHECK(shared[size_t(i)].covers(p) == (count > 1 && i == first));
        }
      }
    }
  }
}

/* Parts that only touch, each made in a frame of its own and turned back, aren't overlaps, however near to the
 * contact the plane runs; parts that do overlap by a thousandth are. */
void touching()
{
  struct Place {
    const char *name;
    double size, at;
    bool farMeshes;
    double least; /* the thinnest overlap that must be found, of the size */
  };
  const Place places[] = {{"1 m at the origin", 1, 0, false, 1e-5},
                          {"1 m at 1 km", 1, 1000, false, 1e-5},
                          {"5 mm at the origin", 0.005, 0, false, 1e-5},
                          {"5 mm at 1 km", 0.005, 1000, false, 1e-5},
                          {"1 m, meshes 1 km off", 1, 0, true, 1e-2}};
  Random r(11);
  for (const Place &p : places) {
    const double size = p.size;
    const RenderMesh box = boxMesh({0, 0, 0}, {size, size, size});
    for (double degrees : {90.0, 10.0, 1.0, 0.1}) {
      int touchingFound = 0, thinMissed = 0;
      for (int n = 0; n < 60; n++) {
        const Mat4d frame = Mat4d::translation({p.at, p.at, p.at}) * r.turn();
        Mat4d made[2], back[2];
        for (int i = 0; i < 2; i++) {
          made[i] = r.turn();
          if (p.farMeshes) {
            made[i] = Mat4d::translation(i == 0 ? double3(1000, 700, -800) : double3(-900, 1000, 500)) * made[i];
          }
          CHECK(made[i].inverted(&back[i]));
        }
        const double angle = degrees * 3.14159265358979 / 180;
        const double3 normal(std::cos(angle), 0.3 * std::sin(angle), std::sin(angle));
        const CutPlane plane = planeAt(frame.point({size, size / 2, size / 2}), frame.direction(normal));
        for (double width : {0.0, p.least}) {
          Scene s;
          s.add(baked(box, made[0]), frame * back[0]);
          s.add(baked(box, made[1]), frame * Mat4d::translation({size * (1 - width), 0, 0}) * back[1]);
          const Cut c(s.world, plane);
          CHECK(!c.r.objects[0].overlapsUnknown);
          (width == 0.0 ? touchingFound : thinMissed) += (c.r.overlaps.size() > 0) == (width == 0.0);
        }
      }
      if (touchingFound + thinMissed > 0) {
        printf("%s, the plane %g degrees from the contact: %d of 60 contacts reported, %d of 60 thin overlaps missed\n",
               p.name, degrees, touchingFound, thinMissed);
      }
      CHECK(touchingFound == 0 && thinMissed == 0);
    }
  }
}

/* A long contact, a hair deep, beside a small real overlap, in one pair. */
void longContact()
{
  for (double real : {0.01, 0.001, 0.0}) {
    Solids a, b;
    a.box({0, 0, 0}, {1, 100, 1});
    a.box({0, 100, 0}, {1, 101, 1});
    b.box({1 - 2e-7, 0, 0}, {2, 100, 1});
    if (real > 0.0) {
      b.box({1 - real, 100, 0}, {2, 100 + real, 1});
    }
    Scene s;
    s.add(a.mesh());
    s.add(b.mesh());
    const Cut c(s.world, kMiddle);
    CHECK((c.r.overlaps.size() == 1) == (real > 0.0));
    if (real > 0.0 && c.r.overlaps.size() == 1) {
      CHECK_NEAR(c.r.overlaps[0].area, real * real, 3e-5);
    }
  }
}

/* Many copies of one body: the same bits, and nearly the same. Each pair shares the whole section. */
void copies()
{
  Random r(20);
  const RenderMesh body = ball(6);
  for (int n : {2, 8, 20}) {
    for (int turned = 0; turned < 2; turned++) {
      for (int k = 0; k < 10; k++) {
        const double3 at(0.05, 0.02, -0.03);
        const CutPlane plane = planeAt(at, r.direction());
        Scene s;
        for (int i = 0; i < n; i++) {
          const Mat4d made = turned ? r.turn() : Mat4d();
          Mat4d back;
          CHECK(made.inverted(&back));
          s.add(baked(body, made), back);
        }
        const Cut c(s.world, plane);
        const double area = c.r.objects[0].area;
        CHECK(area > 2.0 && int(c.r.overlaps.size()) == n * (n - 1) / 2);
        for (const Overlap &o : c.r.overlaps) {
          CHECK_NEAR(o.area, area, 3e-6);
        }
        for (const CutObject &o : c.r.objects) {
          CHECK(!o.overlapsUnknown && !o.crossing);
        }
      }
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  const Case cases[] = {
      {"known", known}, {"random", random}, {"touching", touching}, {"long", longContact}, {"copies", copies}};
  return runCase(argc, argv, cases, int(sizeof(cases) / sizeof(cases[0])));
}
