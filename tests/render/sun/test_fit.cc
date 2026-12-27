/* The sun's split shadow map without a GPU (docs/renderer/shadows.md, "The sun"): when it is split, what the quarters
 * cover, that their texels hold still, and the boxes that find the nearest surface (render/lights/).
 *
 *   forgedcc_sun_fit_tests covers|steady|switch|slices|groups */
#include "tile.h"

#include "forgedcc/render/lights/sun_maps.h"
#include "forgedcc/render/lights/view_slice.h"
#include "forgedcc/render/testing/meshes.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <random>
#include <string>

using namespace forgedcc::render;
using namespace sunTests;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

constexpr uint32_t kMap = 2048, kPicture = 512, kSmall = 128;
/* What the lookup leaves free at a quarter's edge, in its clip space (lighting.slang, quartersVisibility). */
constexpr double kInside = 1.0 - 5.0 / (kMap / 2);

std::mt19937 rng(7);
double between(double a, double b)
{
  return std::uniform_real_distribution<double>(a, b)(rng);
}

/* Calls @p fn(object, corners in the world) for some of the triangles that @p w draws: every @p step-th. */
void eachTriangle(const RenderWorld &w, uint32_t step, const std::function<void(const RenderObject &, const double3 *)> &fn)
{
  const MeshIndex index(w);
  for (const RenderObject &o : w.objects) {
    forEachPlaced(index, o, [&](const Placed &p) {
      for (uint32_t copy = 0; copy < p.copies(); copy++) {
        const float *rows = p.clump == nullptr ? nullptr : p.placements->rows.data() + size_t(p.clump->first + copy) * 12;
        for (uint32_t t = 0; t < p.mesh->triangleCount(); t += step) {
          double3 at[3];
          for (uint32_t k = 0; k < 3; k++) {
            const float3 q = p.mesh->position(p.mesh->indices[int(t * 3 + k)]);
            double3 local(q[0], q[1], q[2]);
            if (rows != nullptr) {
              double3 placed;
              for (int r = 0; r < 3; r++) {
                placed[r] = rows[r * 4] * local[0] + rows[r * 4 + 1] * local[1] + rows[r * 4 + 2] * local[2] + rows[r * 4 + 3];
              }
              local = placed;
            }
            at[k] = p.world.point(local);
          }
          fn(o, at);
        }
      }
    });
  }
}

double3 somewhereIn(const double3 *corner)
{
  double u = between(0, 1), v = between(0, 1);
  if (u + v > 1) {
    u = 1 - u;
    v = 1 - v;
  }
  return corner[0] + (corner[1] - corner[0]) * u + (corner[2] - corner[0]) * v;
}

/* Whether @p p, relative to the camera's origin, is in the picture. */
bool inPicture(const ViewMatrices &v, const double3 &p)
{
  double c[4];
  for (int r = 0; r < 4; r++) {
    const Mat4d &m = v.viewProjection;
    c[r] = m.at(r, 0) * p[0] + m.at(r, 1) * p[1] + m.at(r, 2) * p[2] + m.at(r, 3);
  }
  return std::fabs(c[0]) <= c[3] && std::fabs(c[1]) <= c[3] && c[2] >= 0.0 && c[2] <= c[3];
}

/* The first quarter that holds @p p as the lookup asks, or -1. */
int quarterOf(const ShadowView &s, const double3 &p)
{
  for (int i = 0; i < int(kSunQuarters); i++) {
    const double3 q = s.quarters[i].valid ? s.quarters[i].viewProjection.point(p) : double3(2, 2, 2);
    if (std::fabs(q[0]) < kInside && std::fabs(q[1]) < kInside && q[2] >= 0.0) {
      return i;
    }
  }
  return -1;
}

struct Coverage {
  int points = 0, lost = 0, late = 0, casters = 0, cut = 0;
  /* Of the casters' points over a quarter: of an object outside the view, and of one that drawCasts would leave out. */
  int outside = 0, left = 0;
  int used[kSunQuarters] = {};
};

/* Points of every surface in the picture against the quarters that hold them, and of all that casts against the depths. */
Coverage cover(const RenderWorld &w, const ViewMatrices &v, const ShadowView &s, const SunSlices &slices, uint32_t step,
               int perTriangle)
{
  Coverage c;
  /* An accumulated frame moves the picture by up to half a pixel, here a large one. */
  const ViewMatrices moved = shiftedView(v, between(0, 1) < 0.5 ? -0.5 : 0.5, between(0, 1) < 0.5 ? -0.5 : 0.5, kSmall, kSmall);
  const ViewSlice whole(v, w.camera.nearClip, w.camera.farClip);
  const MeshIndex index(w);
  std::vector<Bounds3d> bounds;
  for (const RenderObject &o : w.objects) {
    bounds.push_back(objectBounds(index, o));
  }
  eachTriangle(w, step, [&](const RenderObject &o, const double3 *corner) {
    const Bounds3d &box = bounds[size_t(&o - w.objects.data())];
    const bool inView = boundsInView(v, box);
    bool drawn[kSunQuarters];
    for (uint32_t i = 0; i < kSunQuarters; i++) {
      ViewMatrices cull = v;
      cull.viewProjection = s.quarters[i].viewProjection;
      drawn[i] = s.quarters[i].valid && boundsInView(cull, box);
    }
    for (int n = 0; n < perTriangle; n++) {
      const double3 p = somewhereIn(corner) - v.origin;
      if (inPicture(moved, p)) {
        c.points++;
        const int q = quarterOf(s, p);
        c.lost += q < 0 ? 1 : 0;
        c.used[q < 0 ? 0 : q]++;
        /* Not in a coarser one than its slice's. */
        c.late += q > 0 && whole.depth(p) < slices.ends[q] * (1 - 1e-9) ? 1 : 0;
      }
      for (uint32_t i = 0; i < kSunQuarters; i++) {
        const SunQuarter &q = s.quarters[i];
        const double3 at = q.valid && o.castsShadows ? q.viewProjection.point(p) : double3(2, 2, 2);
        if (std::fabs(at[0]) < 1.0 && std::fabs(at[1]) < 1.0) {
          c.casters++;
          c.cut += at[2] > 1.0 ? 1 : 0;
          c.outside += inView ? 0 : 1;
          c.left += at[2] > 0.0 && !drawn[i] ? 1 : 0;
        }
      }
    }
  });
  return c;
}

/* Points of casters outside the view, in all worlds. */
int64_t outsiders = 0;

void coversOne(const char *name, const RenderWorld &w, uint32_t step = 1, int perTriangle = 4)
{
  const ViewMatrices v = viewMatrices(w.camera, kSmall, kSmall);
  SunSlices slices;
  const ShadowView s = fitSun(w, v, kMap, SunShadowSplit::Always, nullptr, &slices);
  if (!s.split) {
    return;
  }
  const Coverage c = cover(w, v, s, slices, step, perTriangle);
  outsiders += c.outside;
  if (name != nullptr || c.lost > 0 || c.cut > 0 || c.late > 0 || c.left > 0) {
    printf("%s: %d points in view, %d lost, %d in too coarse a map; %d of casters, %d outside the view, %d cut off, %d of "
           "objects not drawn; %d %d %d %d\n",
           name != nullptr ? name : "a random world", c.points, c.lost, c.late, c.casters, c.outside, c.cut, c.left, c.used[0], c.used[1],
           c.used[2], c.used[3]);
  }
  CHECK(c.lost == 0 && c.late == 0 && c.cut == 0 && c.left == 0);
  CHECK(name == nullptr || (c.points > 500 && c.casters > 500));
}

/* Boxes of all sizes, turned, under any sun, before any camera. */
RenderWorld randomWorld()
{
  RenderWorld w;
  const double scale = std::exp(between(-3, 6));
  const int n = 2 + int(between(0, 12));
  for (int i = 0; i < n; i++) {
    const double3 half(std::exp(between(-3, 1)) * scale, std::exp(between(-3, 1)) * scale, std::exp(between(-3, 1)) * scale);
    addBox(&w, double3(0, 0, 0), half, float3(0.5f, 0.5f, 0.5f));
    w.objects[i].world = Mat4d::translation(double3(between(-3, 3), between(-3, 3), between(-3, 3)) * scale) *
                         Mat4d::rotation(double3(between(-1, 1), between(-1, 1), 1), between(0, 3));
    w.objects[i].castsShadows = between(0, 1) > 0.2;
  }
  look(&w, double3(between(-5, 5), between(-5, 5), between(-5, 5)) * scale, double3(0, 0, 0), between(0.1, 2.0));
  w.camera.nearClip = 0.01 * scale;
  w.camera.farClip = 30.0 * scale;
  if (between(0, 1) > 0.7) {
    w.camera.projection = Projection::Orthographic;
    w.camera.orthoHeight = between(0.5, 10) * scale;
  }
  setSun(&w, between(1, 90), between(0, 360));
  return w;
}

void testCovers()
{
  for (const double elevation : {5.0, 20.0, 60.0}) {
    TileOptions o;
    o.size = 500.0;
    o.poles = true;
    o.elevation = elevation;
    RenderWorld tile = makeTile(o);
    for (const View view : {View::Bend, View::Down, View::All}) {
      placeCamera(&tile, o, view);
      coversOne("the tile", tile);
    }
  }
  coversOne("the tower", makeTower(), 1, 4000);
  coversOne("the gap", makeGap(), 1, 4000);
  coversOne("a box on a plane of 10 km", makePlaneAndBox(10000.0), 1, 20000);
  coversOne("copies", makeForest(40), 1, 1);
  int split = 0;
  for (int i = 0; i < 400; i++) {
    const RenderWorld w = randomWorld();
    coversOne(nullptr, w, 1, 40);
    split += fitSun(w, viewMatrices(w.camera, kPicture, kPicture), kMap, SunShadowSplit::Always).split ? 1 : 0;
  }
  printf("%d of 400 random worlds have quarters; %lld points of casters outside the view in all\n", split,
         (long long)outsiders);
  CHECK(split > 300 && outsiders > 1000);
}

void testSteady()
{
  TileOptions o;
  o.size = 500.0;
  RenderWorld w = makeTile(o);
  placeCamera(&w, o, View::Bend);
  const Mat4d start = w.camera.world;
  constexpr int kSteps = 80;
  ShadowView last;
  int same = 0, resized = 0;
  double worst = 0.0;
  for (int step = 0; step <= kSteps; step++) {
    w.camera.world = Mat4d::translation(double3(0.08 * step, 0.06 * step, 0.0)) * start *
                     Mat4d::rotation(double3(0, 1, 0), 0.001745 * step);
    const ViewMatrices v = viewMatrices(w.camera, kPicture, kPicture);
    const ShadowView s = fitSun(w, v, kMap, SunShadowSplit::Auto);
    CHECK(s.split);
    for (int i = 0; i < int(kSunQuarters) && step > 0; i++) {
      const SunQuarter &a = last.quarters[i], &b = s.quarters[i];
      if (a.texelWorld[0] != b.texelWorld[0] || a.texelWorld[1] != b.texelWorld[1]) {
        resized++;
        continue;
      }
      same++;
      /* A place in the world keeps its place in a texel. */
      const double3 place(100.0, 40.0, 5.0);
      const ViewMatrices was = [&] {
        RenderCamera c = w.camera;
        c.world = Mat4d::translation(double3(0.08 * (step - 1), 0.06 * (step - 1), 0.0)) * start;
        return viewMatrices(c, kPicture, kPicture);
      }();
      const double3 p = a.viewProjection.point(place - was.origin), q = b.viewProjection.point(place - v.origin);
      for (int k = 0; k < 2; k++) {
        const double moved = (p[k] - q[k]) * 0.25 * kMap;
        worst = std::fmax(worst, std::fabs(moved - std::round(moved)));
      }
    }
    last = s;
  }
  printf("%d steps of 0.1 m: %d quarters with the texels of before, off by at most %g texels; %d of another size\n", kSteps,
         same, worst, resized);
  CHECK(worst < 1e-3 && resized <= 12 && same > 300);
}

/* The rule again, from the fit's own numbers: a texel's length on level ground over a pixel at the nearest surface. */
double ratioOf(const RenderWorld &w, const ViewMatrices &v)
{
  SunSlices slices;
  const ShadowView s = fitSun(w, v, kMap, SunShadowSplit::Always, nullptr, &slices);
  if (!slices.split) {
    return 0.0;
  }
  const float3 d = w.lights.sun.direction;
  const double sine = std::fabs(double(d[2])) / std::sqrt(double(d.dot(d)));
  const double height = w.camera.projection == Projection::Perspective
                            ? 2.0 * std::tan(0.5 * w.camera.fovY) * slices.nearest
                            : w.camera.orthoHeight;
  return s.texelWorld / std::fmax(sine, 0.02) / (height / 1024.0);
}

void testSwitch()
{
  struct Case {
    const char *name;
    RenderWorld w;
    bool split;
  };
  std::vector<Case> cases;
  const auto tile = [&](const char *name, double elevation, double above, bool split) {
    TileOptions o;
    o.size = 500.0;
    o.elevation = elevation;
    RenderWorld w = makeTile(o);
    placeCamera(&w, o, View::Bend);
    if (above > 0.0) {
      look(&w, double3(0, -1, 300 + above), double3(0, 0, 0));
    }
    cases.push_back({name, w, split});
  };
  tile("the tile at the bend", 10.0, 0.0, true);
  tile("the tile at the bend, a high sun", 60.0, 0.0, true);
  tile("the tile from 300 m, a low sun", 5.0, 0.1, true);
  tile("the tile from 1000 m, a high sun", 60.0, 700.0, false);
  cases.push_back({"a box on 6 m", makePlaneAndBox(6.0), false});
  cases.push_back({"a box on 100 m", makePlaneAndBox(100.0), true});
  for (const Case &c : cases) {
    const ViewMatrices v = viewMatrices(c.w.camera, kPicture, kPicture);
    const bool split = fitSun(c.w, v, kMap, SunShadowSplit::Auto).split;
    printf("%s: %.2f pixels, %s\n", c.name, ratioOf(c.w, v), split ? "split" : "one map");
    CHECK(split == c.split);
    CHECK(!fitSun(c.w, v, kMap, SunShadowSplit::Never).split && fitSun(c.w, v, kMap, SunShadowSplit::Always).split);
    /* The picture's size doesn't count, and a map too small to divide stays whole. */
    CHECK(fitSun(c.w, viewMatrices(c.w.camera, 4096, 4096), kMap, SunShadowSplit::Auto).split == split);
    CHECK(!fitSun(c.w, v, 16, SunShadowSplit::Always).split);
    RenderWorld dark = c.w;
    dark.lights.sun.shadowed = false;
    CHECK(!fitSun(dark, v, kMap, SunShadowSplit::Always).valid);
  }
  /* The one map stays the same to the bit, whatever becomes of it. */
  const ViewMatrices v = viewMatrices(cases[0].w.camera, kPicture, kPicture);
  const ShadowView one = fitShadow(cases[0].w, v, kMap), split = fitSun(cases[0].w, v, kMap, SunShadowSplit::Always);
  CHECK(memcmp(&one.viewProjection, &split.viewProjection, sizeof(Mat4d)) == 0 && one.texelWorld == split.texelWorld);

  /* Everywhere the quick way decides as the rule does, with the groups and without. */
  int splits = 0, wrong = 0;
  TriangleGroups groups;
  for (int i = 0; i < 1500; i++) {
    groups.clear(); /* the worlds share their meshes' ids */
    const RenderWorld w = randomWorld();
    const ViewMatrices u = viewMatrices(w.camera, kPicture, kPicture);
    const bool a = fitSun(w, u, kMap, SunShadowSplit::Auto).split, b = fitSun(w, u, kMap, SunShadowSplit::Auto, &groups).split;
    const double ratio = ratioOf(w, u);
    splits += a ? 1 : 0;
    wrong += a != b || (a != (ratio > kSplitPixels) && std::fabs(ratio - kSplitPixels) > 1e-6) ? 1 : 0;
  }
  printf("%d of 1500 random worlds are split, %d not as the rule says\n", splits, wrong);
  CHECK(wrong == 0 && splits > 300 && splits < 1450);
}

/* A slice's corners, what is cut out of a box, and the nearest surface, against points. */
void testSlices()
{
  int inside = 0, missed = 0, nearer = 0, far = 0, checked = 0;
  for (int i = 0; i < 300; i++) {
    const RenderWorld w = randomWorld();
    const ViewMatrices v = viewMatrices(w.camera, kSmall, kSmall);
    /* An accumulated frame's samples see a little beyond the picture. */
    const ViewMatrices moved = shiftedView(v, i % 2 ? 0.5 : -0.5, i % 4 < 2 ? 0.5 : -0.5, kSmall, kSmall);
    const double from = w.camera.nearClip * between(1, 300), to = from * between(1.1, 10);
    const ViewSlice slice(v, from, to), whole(v, w.camera.nearClip, w.camera.farClip);
    const MeshIndex index(w);
    double nearest = w.camera.farClip, seen = w.camera.farClip;
    for (const RenderObject &o : w.objects) {
      const RenderMesh &m = *index.find(o.mesh);
      Bounds3d box = worldBounds(m.bounds, o.world);
      box.min = box.min - v.origin;
      box.max = box.max - v.origin;
      litestl::util::Vector<double3> part;
      slice.clip(box, &part);
      Bounds3d around;
      for (const double3 &p : part) {
        around.add(p);
      }
      const ViewSlice::Place place = slice.place(box);
      const double3 size = box.max - box.min;
      for (int n = 0; n < 200; n++) {
        const double3 p = box.min + double3(size[0] * between(0, 1), size[1] * between(0, 1), size[2] * between(0, 1));
        const double d = slice.depth(p);
        if (!inPicture(moved, p) || d < from || d > to) {
          missed += place == ViewSlice::Place::Inside ? (d < from || d > to) : 0;
          continue;
        }
        inside++;
        const double e = 1e-9 * (1 + std::sqrt(size.dot(size)) + std::sqrt(p.dot(p)));
        for (int k = 0; k < 3; k++) {
          missed += place == ViewSlice::Place::Outside || p[k] < around.min[k] - e || p[k] > around.max[k] + e ? 1 : 0;
        }
      }
      nearest = whole.nearest(m, relativeTo(o.world, v.origin), nullptr, nearest);
    }
    eachTriangle(w, 1, [&](const RenderObject &, const double3 *corner) {
      for (int n = 0; n < 200; n++) {
        const double3 p = somewhereIn(corner) - v.origin;
        seen = inPicture(v, p) ? std::fmin(seen, whole.depth(p)) : seen;
      }
    });
    if (seen < w.camera.farClip) {
      checked++;
      nearer += seen < nearest * (1 - 1e-9) ? 1 : 0;
      far += seen > nearest * 1.5 ? 1 : 0;
    }
  }
  printf("%d points in slices, %d missed; the nearest surface of %d worlds: %d have a nearer point, %d none near it\n",
         inside, missed, checked, nearer, far);
  CHECK(inside > 5000 && missed == 0 && checked > 200 && nearer == 0 && far < checked / 10);

  /* Ground straight below, 5 m wide: its nearest place is known. */
  RenderWorld w = makePlaneAndBox(100.0);
  w.objects.remove_at(1);
  look(&w, double3(0, 0.001, 7), double3(0, 0, 0));
  const ViewMatrices v = viewMatrices(w.camera, kPicture, kPicture);
  SunSlices s;
  const ShadowView view = fitSun(w, v, kMap, SunShadowSplit::Always, nullptr, &s);
  printf("ground 7 m below: nearest %g, from %g to %g\n", s.nearest, s.ends[0], s.ends[4]);
  CHECK(view.split && std::fabs(s.nearest - 7.0) < 0.01);
  /* The gap: nothing is seen between the plates and the ground, so a quarter stays empty. */
  const RenderWorld gap = makeGap();
  const ShadowView g = fitSun(gap, viewMatrices(gap.camera, kPicture, kPicture), kMap, SunShadowSplit::Always, nullptr, &s);
  printf("the gap: ends %g %g %g %g %g, maps %d %d %d %d\n", s.ends[0], s.ends[1], s.ends[2], s.ends[3], s.ends[4],
         g.quarters[0].valid, g.quarters[1].valid, g.quarters[2].valid, g.quarters[3].valid);
  CHECK(g.quarters[0].valid && !g.quarters[1].valid && g.quarters[3].valid);
}

bool sameGroups(const litestl::util::Vector<TriangleGroup> &a, const litestl::util::Vector<TriangleGroup> &b)
{
  bool same = a.size() == b.size();
  for (int i = 0; same && i < int(a.size()); i++) {
    same = a[i].box.min == b[i].box.min && a[i].box.max == b[i].box.max && a[i].lowest == b[i].lowest &&
           a[i].highest == b[i].highest;
  }
  return same;
}

void testGroups()
{
  RenderMesh m = testing::makeUvSphere(5, 2.0f, 96, 48);
  const uint32_t all = (m.triangleCount() + kTriangleGroup - 1) / kTriangleGroup;
  TriangleGroups kept;
  const auto agrees = [&](const char *what, uint64_t most, uint64_t least = 0) {
    const uint64_t before = kept.made();
    const litestl::util::Vector<TriangleGroup> &now = kept.of(m);
    const uint64_t made = kept.made() - before;
    TriangleGroups fresh;
    const bool same = sameGroups(now, fresh.of(m));
    printf("%s: %llu of %u groups made\n", what, (unsigned long long)made, all);
    CHECK(same && made <= most && made >= least);
  };
  agrees("the first time", all, all);
  agrees("again", 0);
  const auto edit = [&](uint32_t first, uint32_t count, bool told) {
    for (uint32_t v = first; v < first + count; v++) {
      for (int k = 0; k < 3; k++) {
        m.positions[int(v * 3) + k] *= 1.5f;
      }
    }
    m.version++;
    m.changedVertices.clear();
    m.changedIndices.clear();
    if (told) {
      m.changedVertices.append({first, count});
    }
  };
  edit(1000, 3, true);
  agrees("3 vertices moved", all / 8, 1);
  edit(m.vertexCount() - 1, 1, true);
  agrees("the last vertex moved", all / 8, 1);
  edit(0, 1, true);
  agrees("the first vertex moved", all / 8, 1);
  edit(500, 3, false);
  agrees("moved without saying what", all, all);
  /* A version that was never seen: its ranges don't tell what else changed. */
  edit(200, 40, true);
  edit(2000, 1, true);
  agrees("two versions at once", all, all);
  m.indices[700] = m.indices[2];
  m.version++;
  m.changedVertices.clear();
  m.changedIndices.clear();
  m.changedIndices.append({700, 1});
  agrees("an index changed", 1, 1);
  m.indices.resize(m.indices.size() - 3 * 70);
  m.version++;
  m.changedIndices.clear();
  m.changedIndices.append({0, 1});
  agrees("fewer triangles", all, all - 2);
  kept.forget(5);
  agrees("forgotten", all, all - 2);

  /* The nearest surface with groups is that without. */
  int differ = 0, seen = 0;
  for (int i = 0; i < 300; i++) {
    RenderWorld w;
    addObject(&w, m, Mat4d::translation(double3(between(-2, 2), between(-2, 2), between(-2, 2))), float3(0.5f, 0.5f, 0.5f));
    look(&w, double3(between(-4, 4), between(-4, 4), between(-4, 4)), double3(0, 0, 0), between(0.2, 1.5));
    const ViewMatrices v = viewMatrices(w.camera, kPicture, kPicture);
    const ViewSlice slice(v, 0.05, 50.0);
    const Mat4d at = relativeTo(w.objects[0].world, v.origin);
    const double a = slice.nearest(m, at, nullptr, 50.0), b = slice.nearest(m, at, &kept.of(m), 50.0);
    differ += a != b ? 1 : 0;
    seen += a < 50.0 ? 1 : 0;
  }
  printf("the nearest surface in %d views, %d differ with groups\n", seen, differ);
  CHECK(differ == 0 && seen > 150);
}

} // namespace

int main(int argc, char **argv)
{
  const std::string which = argc > 1 ? argv[1] : "";
  if (which == "covers") {
    testCovers();
  }
  else if (which == "steady") {
    testSteady();
  }
  else if (which == "switch") {
    testSwitch();
  }
  else if (which == "slices") {
    testSlices();
  }
  else if (which == "groups") {
    testGroups();
  }
  else {
    printf("usage: forgedcc_sun_fit_tests covers|steady|switch|slices|groups\n");
    return 1;
  }
  printf(failures ? "%d failed\n" : "passed\n", failures);
  return failures ? 1 : 0;
}
