/* The cut view's geometry on random shapes, many of them from UberTopo's builder, its test generators and its CSG
 * (docs/plans/2026-12-19-cut-view.md, "Tests"). Points of the plane are checked by solid angles on the mesh, or by
 * what the shape was made of. No GPU.
 *
 *   forgedcc_cut_random_tests turned|prisms|complexes|csg */
#include "complex_mesh.h"

#include "gen/bench_models.h"
#include "support/csg_world.h"
#include "support/curve_fixture.h"
#include "support/prisms.h"

#include <cmath>

using namespace cuttest;

namespace {

struct Points {
  long checked = 0, wrong = 0;
};

/* Cuts @p mesh through @p at and asks @p solid about points of the plane. */
template <typename Solid>
void checkPoints(const RenderMesh &mesh, const Mat4d &world, const CutPlane &plane, const double3 &at, double reach,
                 int count, Random &r, Points *out, const Solid &solid)
{
  Scene s;
  s.add(mesh, world);
  const Cut c(s.world, plane);
  const CutObject &o = c.r.objects[0];
  CHECK(!o.crossing);
  Cover cover(plane, at);
  if (o.face != 0) {
    cover.add(*c.cut.find(o.face), world);
  }
  for (int i = 0; i < count; i++) {
    const double2 p(r.between(-reach, reach), r.between(-reach, reach));
    const int expected = solid(cover.point(p));
    if (expected >= 0) {
      out->checked++;
      out->wrong += cover.covers(p) != (expected == 1);
    }
  }
}

/* 1 inside, 0 outside, by solid angles; -1 when the point is so near to a face that floats decide. */
int byWinding(const RenderMesh &mesh, const double3 &p)
{
  const double w = winding(mesh, p);
  return std::fabs(w - std::round(w)) > 0.02 ? -1 : std::round(w) > 0 ? 1 : 0;
}

void report(const char *what, const Points &p)
{
  printf("%s: %ld points, %ld wrong\n", what, p.checked, p.wrong);
  CHECK(p.checked > 1000 && p.wrong == 0);
}

/* Turned boxes passing through each other in one mesh, solid and hollow. */
void turned()
{
  Random r(5);
  const RenderMesh solid = boxMesh({0, 0, 0}, {1, 1, 1});
  Solids hollowBox;
  hollowBox.box({0, 0, 0}, {1, 1, 1});
  hollowBox.box({0.25, 0.25, 0.25}, {0.75, 0.75, 0.75}, true);
  const RenderMesh hollow = hollowBox.mesh();
  for (int boxes : {2, 5, 20, 60}) {
    for (const RenderMesh *one : {&solid, &hollow}) {
      const double room = 0.8 * std::cbrt(double(boxes));
      RenderMesh m;
      for (int i = 0; i < boxes; i++) {
        const Mat4d w = Mat4d::translation({r.between(0, room), r.between(0, room), r.between(0, room)}) * r.turn();
        m = i == 0 ? baked(*one, w) : joined(m, baked(*one, w));
      }
      Points p;
      for (int n = 0; n < 40; n++) {
        const double3 at(r.between(0, room), r.between(0, room), r.between(0, room));
        checkPoints(m, Mat4d(), planeAt(at, r.direction()), at, 0.7 * room + 0.5, 80, r, &p,
                    [&](const double3 &q) { return byWinding(m, q); });
      }
      report(one == &solid ? "turned boxes" : "turned hollow boxes", p);
    }
  }
}

/* Random prisms, on planes of every kind: anywhere, through corners, on a face and nearly on one. */
void prisms()
{
  Random r(17);
  ut::SplitMix64 made(17);
  Points p;
  for (int n = 0; n < 250; n++) {
    ut::GridBuilder<double> g;
    ut::prisms::Prism prism = ut::prisms::random_prism(made, 0);
    ut::prisms::add_prism(g, prism);
    const RenderMesh m = meshOf(g);
    const double3 low(m.bounds.min[0], m.bounds.min[1], m.bounds.min[2]);
    const double3 size = double3(m.bounds.max[0], m.bounds.max[1], m.bounds.max[2]) - low;
    const double reach = 0.6 * std::sqrt(size.dot(size));
    auto corner = [&] {
      const float3 c = m.position(uint32_t(r.below(int(m.vertexCount()))));
      return double3(c[0], c[1], c[2]);
    };
    for (int way = 0; way < 6; way++) {
      double3 at = low + double3(size[0] * r.unit(), size[1] * r.unit(), size[2] * r.unit());
      double3 normal = r.direction();
      if (way == 1 || way == 2) {
        at = corner();
        normal = way == 1 ? normal : (corner() - at).cross(corner() - at + r.direction() * 1e-3);
      }
      if (way >= 3) {
        const int t = r.below(int(m.triangleCount())) * 3;
        const float3 a = m.position(m.indices[t]), n2 = m.normal(m.indices[t]);
        normal = double3(n2[0], n2[1], n2[2]) * (way == 5 ? -1.0 : 1.0) + r.direction() * (way == 4 ? 1e-5 : 0.0);
        at = double3(a[0], a[1], a[2]);
      }
      if (!(normal.dot(normal) > 1e-12)) {
        continue;
      }
      const CutPlane plane = planeAt(at, normal);
      /* On a face or through corners, what counts is the solid just on the kept side. */
      const double in = 5.0 * forgedcc::render::cut::snapTolerance(m);
      checkPoints(m, Mat4d(), plane, at, reach, 40, r, &p, [&](const double3 &q) {
        const int near = byWinding(m, q - plane.normal * in), far = byWinding(m, q + plane.normal * in);
        return way != 3 && way != 5 && near != far ? -1 : near;
      });
    }
  }
  report("random prisms", p);
}

/* Closed complexes from UberTopo's generators: rooms with shared walls, projected faces, curved edges. */
void complexes()
{
  Random r(4);
  for (int floors : {1, 2}) {
    ut::gen::Model<double> model(ut::pid(7));
    ut::gen::GridOpts o;
    o.nx = 3;
    o.ny = 2;
    o.floors = floors;
    o.windows = floors == 2 ? 2 : 0;
    ut::gen::room_grid(model, {0, 0, 0}, o, 1);
    topo::Complex<double> k;
    topo::BuildReport built;
    CHECK(model.b.build(k, built, model.policy));
    const RenderMesh m = meshOf(k);
    /* Walls have no thickness and every room is closed: the whole block is filled, whichever way its walls face. */
    const double3 low(m.bounds.min[0], m.bounds.min[1], m.bounds.min[2]);
    const double3 high(m.bounds.max[0], m.bounds.max[1], m.bounds.max[2]);
    Points p;
    for (int n = 0; n < 60; n++) {
      const double3 at = low + double3((high - low)[0] * r.unit(), (high - low)[1] * r.unit(), (high - low)[2] * r.unit());
      checkPoints(m, Mat4d(), planeAt(at, r.direction()), at, 4.0, 60, r, &p, [&](const double3 &q) {
        int in = 1;
        for (int i = 0; i < 3; i++) {
          const double off = std::fmin(q[i] - low[i], high[i] - q[i]);
          in = std::fabs(off) < 1e-4 ? -1 : off < 0.0 && in >= 0 ? 0 : in;
        }
        return in;
      });
    }
    report(floors == 1 ? "rooms" : "two floors of rooms with windows", p);
  }
  {
    /* A block under a top of quads that aren't flat: UberTopo projects them. */
    ut::GridBuilder<double> g;
    const int n = 12;
    std::vector<int64_t> h;
    for (int i = 0; i < (n + 1) * (n + 1); i++) {
      h.push_back(300 + r.below(100));
    }
    auto p = [&](int i, int j, bool top) { return ut::I3{i * 100, j * 100, top ? h[size_t(j * (n + 1) + i)] : 0}; };
    for (int i = 0; i < n; i++) {
      for (int j = 0; j < n; j++) {
        g.face({{p(i, j, true), p(i + 1, j, true), p(i + 1, j + 1, true), p(i, j + 1, true)}});
        g.face({{p(i, j, false), p(i, j + 1, false), p(i + 1, j + 1, false), p(i + 1, j, false)}});
      }
      g.face({{p(i, 0, false), p(i + 1, 0, false), p(i + 1, 0, true), p(i, 0, true)}});
      g.face({{p(i + 1, n, false), p(i, n, false), p(i, n, true), p(i + 1, n, true)}});
      g.face({{p(0, i + 1, false), p(0, i, false), p(0, i, true), p(0, i + 1, true)}});
      g.face({{p(n, i, false), p(n, i + 1, false), p(n, i + 1, true), p(n, i, true)}});
    }
    topo::BuildPolicy policy;
    policy.allow_projectable_faces = true;
    const RenderMesh m = meshOf(g, policy);
    Points found;
    for (int k = 0; k < 60; k++) {
      const double3 at(r.between(0.5, 4), r.between(0.5, 4), r.between(0.2, 1.3));
      checkPoints(m, Mat4d(), planeAt(at, r.direction()), at, 3.0, 60, r, &found,
                  [&](const double3 &q) { return byWinding(m, q); });
    }
    report("a block under projected faces", found);
  }
  {
    /* A box of 4 with its edges along x bent outwards: the section's two sides are arcs. */
    ut::GridBuilder<double> g;
    g.box({0, 0, 0}, {1024, 1024, 1024});
    topo::Complex<double> k;
    topo::BuildReport built;
    topo::RegionReport regions;
    CHECK(g.b.build(k, built) && topo::build_regions(k, regions));
    topo::Journal<double> journal;
    topo::Editor<double> ed(k, &journal);
    ed.options().validate = topo::ValidateMode::None;
    std::vector<uint32_t> edges;
    k.edges.for_each_live([&](uint32_t e) { edges.push_back(e); });
    int bent = 0;
    for (uint32_t e : edges) {
      const auto vs = k.edge_verts(topo::EdgeRef(e));
      const auto a = k.pos(vs[0]), b = k.pos(vs[1]);
      if (a[1] != b[1] || a[2] != b[2]) {
        continue;
      }
      litestl::attr::PoolRef arc;
      double s = 0;
      CHECK(ut::arc_carrier(ed, vs[0], vs[1], (a[1] == 0) == (a[0] < b[0]) ? 0.4 : -0.4, &arc, &s) ==
            topo::EditCode::Ok);
      CHECK(ed.set_edge_curve(topo::EdgeRef(e), arc, 0, s) == topo::EditCode::Ok);
      bent++;
    }
    CHECK(bent == 4);
    const RenderMesh m = meshOf(k);
    /* Two circular segments of half angle 0.4 on a chord of 4, less what the flattened arcs cut off. */
    const double radius = 2 / std::sin(0.4), segment = radius * radius * (0.4 - std::sin(0.4) * std::cos(0.4));
    const double area = cutArea(m, planeAt({0, 0, 1.7}, {0, 0, 1}));
    CHECK(area < 16 + 2 * segment && area > 16 + 1.95 * segment);
  }
}

/* Booleans of boxes, whose meaning is written here a second time. */
struct Tree {
  int op = -1; /* -1: a box; else union, intersection, difference */
  ut::I3 low{}, high{};
  std::vector<Tree> kids;

  bool has(const double3 &p) const
  {
    if (op < 0) {
      return p[0] > double(low[0]) && p[0] < double(high[0]) && p[1] > double(low[1]) && p[1] < double(high[1]) &&
             p[2] > double(low[2]) && p[2] < double(high[2]);
    }
    bool in = kids[0].has(p);
    for (size_t i = 1; i < kids.size(); i++) {
      const bool x = kids[i].has(p);
      in = op == 0 ? in || x : op == 1 ? in && x : in && !x;
    }
    return in;
  }
  void put(ut::World &w, uint64_t parent, uint64_t *next) const
  {
    const uint64_t me = (*next)++;
    if (op < 0) {
      w.put(me, parent, w.leaf(w.box(low, high)));
      return;
    }
    w.op(me, parent, op == 0 ? ut::Op::Union : op == 1 ? ut::Op::Intersection : ut::Op::Difference);
    for (const Tree &k : kids) {
      k.put(w, me, next);
    }
  }
};

Tree randomTree(Random &r, int depth)
{
  Tree t;
  if (depth == 0) {
    for (int i = 0; i < 3; i++) {
      t.low[i] = r.below(14);
      t.high[i] = t.low[i] + 2 + r.below(12);
    }
    return t;
  }
  const int k = r.below(6);
  t.op = k < 3 ? 0 : k < 5 ? 2 : 1;
  const int kids = 2 + r.below(3);
  for (int i = 0; i < kids; i++) {
    t.kids.push_back(randomTree(r, depth > 1 && r.below(2) == 0 ? 0 : depth - 1));
  }
  return t;
}

void csg()
{
  Random r(77);
  long points = 0, missed = 0, extra = 0;
  int results = 0;
  for (int n = 0; n < 400; n++) {
    const Tree t = randomTree(r, 1 + r.below(2));
    ut::World w;
    uint64_t next = 1;
    t.put(w, 0, &next);
    ut::LComplex k;
    ut::BoolReport made;
    CHECK(ubertopo::csg::evaluate(w.t, w.store, {}, k, made) == ut::CsgCode::Ok);
    const RenderMesh m = meshOf(k);
    if (m.triangleCount() == 0) {
      continue;
    }
    results++;
    Scene s;
    s.add(m);
    for (int c = 0; c < 6; c++) {
      const double3 at(r.between(2, 18), r.between(2, 18), r.between(2, 18));
      const CutPlane plane = planeAt(at, c < 3 ? r.direction() : double3(c == 3, c == 4, c == 5));
      const Cut cut(s.world, plane);
      CHECK(!cut.r.objects[0].open && !cut.r.objects[0].crossing);
      Cover cover(plane, at);
      if (cut.r.objects[0].face != 0) {
        cover.add(*cut.cut.find(cut.r.objects[0].face), Mat4d());
      }
      for (int q = 0; q < 60; q++) {
        const double2 p(r.between(-12, 12), r.between(-12, 12));
        const bool solid = t.has(cover.point(p)), filled = cover.covers(p);
        points++;
        missed += solid && !filled;
        extra += filled && !solid;
      }
    }
  }
  printf("%d results of CSG: %ld points, %ld solid but empty, %ld filled but empty\n", results, points, missed, extra);
  CHECK(results > 300 && points > 100000);
  CHECK(missed == 0);
  /* Closed spaces between solids that share walls can't be told from solids ("What it doesn't say"). */
  CHECK(extra * 10000 <= points);
}

} // namespace

int main(int argc, char **argv)
{
  const Case cases[] = {{"turned", turned}, {"prisms", prisms}, {"complexes", complexes}, {"csg", csg}};
  return runCase(argc, argv, cases, int(sizeof(cases) / sizeof(cases[0])));
}
