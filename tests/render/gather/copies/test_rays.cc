#include "cases.h"

#include "../reference.h"
#include "forgedcc/render/gather/chunks.h"
#include "forgedcc/render/gather/sampling.h"
#include "forgedcc/render/testing/meshes.h"

#include <cmath>

namespace forgedcc::render::gather {

using namespace copies;

namespace {

/* How many rays of the same place and direction met something else in the two scenes. */
struct Differing {
  int64_t hits = 0, copies = 0, one = 0, place = 0, side = 0, normal = 0, smooth = 0, material = 0, camera = 0, blocked = 0,
          open = 0, boxes = 0, empty = 0, filled = 0;

  void add(const Differing &d)
  {
    const auto from = &d.hits;
    for (int i = 0; i < int(sizeof(Differing) / sizeof(int64_t)); i++) {
      (&hits)[i] += from[i];
    }
  }
};

bool sameSurface(const Surface &a, const Surface &b)
{
  return (a.reflects - b.reflects).length() == 0.0f && (a.glows - b.glows).length() == 0.0f;
}

/* One ray from @p p, in the scene of objects and in that of copies. Distances may differ by @p close. */
void follow(const Scene &flat, const Scene &shared, const double3 &p, const double3 &dir, double size, double close,
            Random &random, Differing *sum)
{
  const double3 pf = p - flat.centre(), ps = p - shared.centre();
  const double3 to = dir * (random.next() * 0.3 * size);
  sum->blocked += flat.blocked(pf, to) != shared.blocked(ps, to);
  sum->open += flat.open(pf, dir) != shared.open(ps, dir);
  const SurfaceHit cf = flat.closestFront(pf, dir, 0.0, size), cs = shared.closestFront(ps, dir, 0.0, size);
  sum->camera += (cf.triangle < 0) != (cs.triangle < 0) || std::fabs(cf.t - cs.t) > close || cs.back;
  const SurfaceHit x = flat.closest(pf, dir), y = shared.closest(ps, dir);
  sum->hits += x.triangle >= 0;
  sum->copies += y.copy >= 0;
  if ((x.triangle < 0) != (y.triangle < 0)) {
    sum->one++;
    return;
  }
  if (x.triangle < 0) {
    return;
  }
  if (std::fabs(x.t - y.t) > close) {
    sum->place++;
    return;
  }
  sum->side += x.back != y.back;
  sum->normal += (flat.normal(x) - shared.normal(y)).length() > 1e-3;
  sum->smooth += (flat.smoothNormal(x) - shared.smoothNormal(y)).length() > 1e-2;
  sum->material += !sameSurface(flat.surface(x), shared.surface(y));
}

/* A box at @p p that the scene of copies calls empty has to be empty in that of objects. */
void askBox(const Scene &flat, const Scene &shared, const double3 &p, const double3 &extent, Random &random,
            Differing *sum)
{
  Bounds3d bf, bs;
  bf.add(p - flat.centre());
  bf.add(p + extent - flat.centre());
  bs.add(p - shared.centre());
  bs.add(p + extent - shared.centre());
  const bool said = shared.empty(bs), right = flat.empty(bf);
  sum->boxes += right;
  sum->filled += right && !said;
  if (!said) {
    return;
  }
  for (int r = 0; r < 10; r++) {
    double3 from, to;
    for (int k = 0; k < 3; k++) {
      from[k] = bf.min[k] + extent[k] * random.next();
      to[k] = bf.min[k] + extent[k] * random.next();
    }
    if (flat.blocked(from, to - from)) {
      sum->empty++;
      return;
    }
  }
}

Differing differing(const char *what, const RenderWorld &flat, const RenderWorld &shared, int count)
{
  const Traced a(flat), b(shared);
  const Bounds3d box = flat.bounds();
  const double size = (box.max - box.min).length(), close = 20.0 * a.scene().offset();
  constexpr int kParts = 200;
  litestl::util::Vector<Differing> parts;
  parts.resize(kParts);
  inChunks(count, count / kParts, 8, [&](int first, int last) {
    Differing &sum = parts[first / (count / kParts)];
    for (int i = first; i < last; i++) {
      Random random(uint64_t(i) + 99);
      double3 p;
      for (int k = 0; k < 3; k++) {
        p[k] = box.min[k] + (box.max[k] - box.min[k]) * random.next();
      }
      const double3 dir = aroundNormal(double3(0, 0, i % 2 == 0 ? 1 : -1), random.next(), random.next());
      follow(a.scene(), b.scene(), p, dir, size, close, random, &sum);
      if (i % 10 == 0) {
        double3 extent;
        for (int k = 0; k < 3; k++) {
          extent[k] = 0.05 * (box.max[k] - box.min[k]) * random.next();
        }
        askBox(a.scene(), b.scene(), p, extent, random, &sum);
      }
    }
  });
  Differing t;
  for (const Differing &p : parts) {
    t.add(p);
  }
  printf("%s: %lld hits, %lld on copies. Differing: hit in one only %lld, place %lld, side %lld, normal %lld, smooth normal "
         "%lld, material %lld, camera %lld, blocked %lld, open %lld. Of %lld empty boxes %lld were called filled, and %lld "
         "that weren't were called empty\n",
         what, (long long)t.hits, (long long)t.copies, (long long)t.one, (long long)t.place, (long long)t.side,
         (long long)t.normal, (long long)t.smooth, (long long)t.material, (long long)t.camera, (long long)t.blocked,
         (long long)t.open, (long long)t.boxes, (long long)t.filled, (long long)t.empty);
  return t;
}

void judge(const Differing &d, int most)
{
  CHECK(d.copies > d.hits / 20 && d.boxes > 100);
  CHECK(d.one <= most);
  CHECK(d.place <= most);
  CHECK(d.side <= most);
  CHECK(d.normal <= most);
  CHECK(d.smooth <= most);
  CHECK(d.material <= most);
  CHECK(d.camera <= most);
  CHECK(d.blocked <= most);
  CHECK(d.open <= most);
  CHECK(d.empty == 0);
  CHECK(d.filled <= d.boxes / 20);
}

/* The mixed scene with everything in it, the ground too, moved by @p parent. */
void compare(const char *what, const Mixed &mixed, const Mat4d &parent, int count)
{
  Mixed m = mixed;
  m.ground.objects[0].world = parent;
  m.ground.camera.world = parent * m.ground.camera.world;
  judge(differing(what, worldOf(m, false, parent), worldOf(m, true, parent), count), 10);
}

} // namespace

/* The sharpest test: a million rays, and at most 10 of them may differ in anything. */
void testRays()
{
  const Mixed m = mixed(5.0f);
  compare("mixed", m, Mat4d(), 1000000);
}

/* Objects with copies that are themselves moved in odd ways, and one that has a mesh too. */
void testParents()
{
  const Mixed m = mixed(5.0f);
  const Mat4d turned = Mat4d::rotation(double3(1, 2, 3), 1.0);
  constexpr int kRays = 200000;
  compare("a mirrored parent", m, Mat4d::scaling(double3(-1, 1, 1)), kRays);
  compare("mirrored along all axes", m, Mat4d::scaling(double3(-1, -1, -1)), kRays);
  compare("a sheared parent", m,
          turned * Mat4d::scaling(double3(2, 1, 0.5)) * Mat4d::rotation(double3(3, 1, 1), 0.7), kRays);
  compare("a million times larger", m, Mat4d::scaling(double3(1e6, 1e6, 1e6)), kRays);
  compare("a million times smaller", m, Mat4d::scaling(double3(1e-6, 1e-6, 1e-6)), kRays);
  compare("10,000 km away", m, Mat4d::translation(double3(1e7, 1e7, 0)), kRays);

  RenderWorld both = worldOf(m, true), flat = worldOf(m, false);
  for (RenderObject &o : both.objects) {
    if (o.id == 10) {
      o.mesh = 101;
      o.material = material(float3(0.1f, 0.2f, 0.9f), 0.0f, 0.5f);
      RenderObject alone = o;
      alone.id = 99999;
      alone.placements = 0;
      alone.placementMaterials = -1;
      flat.objects.append(alone);
    }
  }
  judge(differing("an object with a mesh and copies", flat, both, kRays), 10);
}

/* A board less than the scene's rounded size of an offset above the ground, 1,100 m across: a ray from the ground must
 * start below the board. */
void testThin()
{
  for (const double gap : {0.6, 0.9, 1.5}) {
    RenderWorld w;
    w.meshes.append(testing::makePlane(1, 389.0f, 389.0f));
    w.objects.append(rtest::object(1, 1, Mat4d(), float3(0.5f, 0.5f, 0.5f), 0.0f, 0.9f));
    CopyModel boards;
    boards.addMesh(testing::makeBox(2, float3(2.0f, 2.0f, 0.05f)), {material(float3(0.9f, 0.1f, 0.1f), 0.0f, 0.9f)});
    boards.add(0, Mat4d::translation(double3(0, 0, 0.05 + gap * 1e-3)));
    addCopies(&w, boards, 2, Mat4d());
    const Traced traced(w);
    const Scene &s = traced.scene();
    const SurfaceHit up = s.closest(double3(0.3, 0.2, s.offset()) - s.centre(), double3(0, 0, 1));
    printf("a board %.1f mm above the ground: a ray that starts %.2f mm above it meets the board's %s\n", gap,
           1000.0 * s.offset(), up.back ? "inside" : "underside");
    CHECK(up.triangle >= 0 && up.copy == 0 && !up.back);
  }
}

} // namespace forgedcc::render::gather
