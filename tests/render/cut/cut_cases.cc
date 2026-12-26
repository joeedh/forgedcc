#include "cut_cases.h"

#include "forgedcc/render/cut/overlap.h"
#include "forgedcc/render/placements.h"

#include "forgedcc/render/view.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace cuttest {

constexpr double kPi = 3.14159265358979323846;

int failures = 0;

/* The check that came nearest to its limit, printed at the end of a case. */
struct {
  double share = 0.0, off = 0.0, within = 0.0;
  const char *what = "";
  int line = 0;
} closest;

void check(bool ok, const char *what, const char *file, int line)
{
  if (!ok) {
    const char *slash = strrchr(file, '/'), *back = strrchr(file, '\\');
    file = slash != nullptr && slash > back ? slash + 1 : back != nullptr ? back + 1 : file;
    if (failures++ < 30) {
      printf("FAILED (%s:%d): %s\n", file, line, what);
    }
  }
}

void checkNear(double got, double expected, double within, const char *what, const char *file, int line)
{
  const double off = std::fabs(got - expected);
  if (off > closest.share * within) {
    closest = {off / within, off, within, what, line};
  }
  if (!(off <= within)) {
    char text[320];
    snprintf(text, sizeof(text), "%s: %.12g, not %.12g within %g", what, got, expected, within);
    check(false, text, file, line);
  }
}

double Random::unit()
{
  state = state * 6364136223846793005ull + 1442695040888963407ull;
  return double((state ^ state >> 29) >> 11 & ((1ull << 42) - 1)) / double(1ull << 42);
}

double3 Random::direction()
{
  for (;;) {
    const double3 d(between(-1, 1), between(-1, 1), between(-1, 1));
    const double l = d.dot(d);
    if (l > 0.01 && l < 1.0) {
      return d * (1.0 / std::sqrt(l));
    }
  }
}

Mat4d Random::turn()
{
  const double3 axis = direction();
  return Mat4d::rotation(axis, between(0, 2 * kPi));
}

namespace {

double3 wide(const float3 &p)
{
  return double3(p[0], p[1], p[2]);
}

std::array<float, 3> keyOf(const float3 &p)
{
  return {p[0] + 0.0f, p[1] + 0.0f, p[2] + 0.0f};
}

double cross2(const double2 &a, const double2 &b)
{
  return a[0] * b[1] - a[1] * b[0];
}

} // namespace

void Solids::quad(const Corners &corners)
{
  auto sorted = [](Corners c) {
    std::sort(c.begin(), c.end(), [](const double3 &a, const double3 &b) {
      return std::array{a[0], a[1], a[2]} < std::array{b[0], b[1], b[2]};
    });
    return c;
  };
  const Corners mine = sorted(corners);
  for (const Corners &q : quads) {
    const Corners other = sorted(q);
    bool same = true;
    for (size_t i = 0; i < mine.size(); i++) {
      for (int k = 0; k < 3; k++) {
        same = same && mine[i][k] == other[i][k];
      }
    }
    if (same) {
      return;
    }
  }
  quads.push_back(corners);
}

void Solids::box(const double3 &l, const double3 &h, bool inward, int leave)
{
  const Corners sides[6] = {
      {{l[0], l[1], l[2]}, {l[0], l[1], h[2]}, {l[0], h[1], h[2]}, {l[0], h[1], l[2]}},
      {{h[0], l[1], l[2]}, {h[0], h[1], l[2]}, {h[0], h[1], h[2]}, {h[0], l[1], h[2]}},
      {{l[0], l[1], l[2]}, {h[0], l[1], l[2]}, {h[0], l[1], h[2]}, {l[0], l[1], h[2]}},
      {{l[0], h[1], l[2]}, {l[0], h[1], h[2]}, {h[0], h[1], h[2]}, {h[0], h[1], l[2]}},
      {{l[0], l[1], l[2]}, {l[0], h[1], l[2]}, {h[0], h[1], l[2]}, {h[0], l[1], l[2]}},
      {{l[0], l[1], h[2]}, {h[0], l[1], h[2]}, {h[0], h[1], h[2]}, {l[0], h[1], h[2]}}};
  for (int i = 0; i < 6; i++) {
    if (i != leave) {
      Corners c = sides[i];
      if (inward) {
        std::reverse(c.begin(), c.end());
      }
      quad(c);
    }
  }
}

RenderMesh Solids::mesh() const
{
  RenderMesh m;
  for (size_t f = 0; f < quads.size(); f++) {
    const Corners &q = quads[f];
    const double3 n = (q[1] - q[0]).cross(q[2] - q[0]);
    const uint32_t first = m.vertexCount();
    for (const double3 &p : q) {
      for (int i = 0; i < 3; i++) {
        m.positions.append(float(p[i]));
        m.normals.append(float(n[i] / std::sqrt(n.dot(n))));
      }
      m.faces.append(float(f));
    }
    for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) {
      m.indices.append(first + i);
    }
  }
  m.computeBounds();
  return m;
}

RenderMesh boxMesh(const double3 &low, const double3 &high)
{
  Solids s;
  s.box(low, high);
  return s.mesh();
}

RenderMesh joined(const RenderMesh &a, const RenderMesh &b)
{
  RenderMesh r = a;
  const uint32_t first = a.vertexCount();
  for (int i = 0; i < int(b.positions.size()); i++) {
    r.positions.append(b.positions[i]);
    r.normals.append(b.normals[i]);
  }
  for (uint32_t i : b.indices) {
    r.indices.append(first + i);
  }
  r.faces.clear();
  r.computeBounds();
  return r;
}

RenderMesh baked(const RenderMesh &mesh, const Mat4d &m)
{
  RenderMesh r = mesh;
  for (uint32_t v = 0; v < r.vertexCount(); v++) {
    const double3 p = m.point(wide(mesh.position(v)));
    double3 n = m.direction(wide(mesh.normal(v)));
    n = n * (1.0 / std::sqrt(n.dot(n)));
    for (int i = 0; i < 3; i++) {
      r.positions[v * 3 + i] = float(p[i]);
      r.normals[v * 3 + i] = float(n[i]);
    }
  }
  r.computeBounds();
  return r;
}

RenderMesh ball(int n)
{
  RenderMesh m;
  for (int i = 0; i <= n; i++) {
    for (int j = 0; j < 2 * n; j++) {
      const double a = kPi * i / n, b = kPi * j / n, s = i == 0 || i == n ? 0.0 : std::sin(a);
      for (double x : {s * std::cos(b), s * std::sin(b), std::cos(a)}) {
        m.positions.append(float(x));
        m.normals.append(float(x));
      }
    }
  }
  const uint32_t row = uint32_t(2 * n);
  for (uint32_t i = 0; i < uint32_t(n); i++) {
    for (uint32_t j = 0; j < row; j++) {
      const uint32_t a = i * row + j, b = i * row + (j + 1) % row, c = a + row, d = b + row;
      for (uint32_t v : {a, c, b}) {
        if (i > 0) {
          m.indices.append(v);
        }
      }
      for (uint32_t v : {b, c, d}) {
        if (i + 1 < uint32_t(n)) {
          m.indices.append(v);
        }
      }
    }
  }
  m.computeBounds();
  return m;
}

CutPlane planeAt(const double3 &point, const double3 &normal)
{
  auto p = cut::planeThrough(point, normal);
  CHECK(p.ok());
  return p.ok() ? p.value() : CutPlane();
}

int Scene::add(const RenderMesh &mesh, const Mat4d &matrix)
{
  world.meshes.append(mesh);
  world.meshes.last().id = world.meshes.size();
  world.meshes.last().version = 1;
  RenderObject o;
  o.id = uint32_t(world.meshes.size());
  o.mesh = world.meshes.size();
  o.world = matrix;
  world.objects.append(o);
  return int(world.objects.size()) - 1;
}

namespace {

/* A cut face's area as drawn, seen from the normal. Above 0 only if its triangles face that way; the renderer turns
 * those of a mirrored object round. */
double areaOf(const RenderMesh &m, const Mat4d &world, const double3 &normal, double *least)
{
  double sum = 0.0;
  for (int t = 0; t < int(m.indices.size()); t += 3) {
    double3 p[3];
    for (int i = 0; i < 3; i++) {
      p[i] = world.direction(wide(m.position(m.indices[t + i])) - wide(m.position(0)));
    }
    const double a = (forgedcc::render::mirrors(world) ? -0.5 : 0.5) * (p[1] - p[0]).cross(p[2] - p[0]).dot(normal);
    sum += a;
    *least = std::fmin(*least, a);
  }
  return sum;
}

} // namespace

Cut::Cut(const RenderWorld &world, const CutPlane &plane)
{
  again(world, plane);
}

void Cut::again(const RenderWorld &world, const CutPlane &plane)
{
  CHECK(cut.cut(world, plane, &r).ok());
  CHECK(r.objects.size() == world.objects.size());
  for (const RenderMesh &m : cut.meshes) {
    CHECK(m.validate().ok());
    CHECK(m.id >> 63 == 1);
  }
  /* @p piece: @p source cut, drawn with @p w. @p shared: the shared faces that are drawn with it. */
  const auto checkPiece = [&](const cut::CutPiece &piece, const RenderMesh &source, const Mat4d &w,
                              const std::vector<uint64_t> &shared) {
    /* How far a float of the mesh can lie off, in the world. */
    const double3 size = wide(source.bounds.max) - wide(source.bounds.min);
    const double scale = cut::largestColumn(w);
    const double off = scale * (cut::snapTolerance(source) + 1e-9 * std::sqrt(size.dot(size)));
    const uint64_t ids[] = {piece.mesh, piece.face};
    for (uint64_t id : ids) {
      const RenderMesh *m = cut.find(id);
      CHECK(id == 0 || m != nullptr);
      double worst = 0.0;
      for (uint32_t v = 0; m != nullptr && v < m->vertexCount(); v++) {
        const double d = plane.depth(w.point(wide(m->position(v))));
        worst = std::fmax(worst, id == piece.mesh ? -d : std::fabs(d));
      }
      CHECK_NEAR(worst, 0.0, 2.0 * off);
    }
    /* A triangle thinner than its floats' error can turn over; none else may. */
    const double thin = 2.0 * off * scale * std::sqrt(size.dot(size));
    double least = 0.0;
    if (const RenderMesh *m = cut.find(piece.face)) {
      CHECK(areaOf(*m, w, plane.normal, &least) > -thin);
    }
    for (uint64_t id : shared) {
      CHECK(areaOf(*cut.find(id), w, plane.normal, &least) > -thin);
    }
    CHECK(least >= -thin);
  };
  for (int i = 0; i < int(r.objects.size()); i++) {
    const CutObject &o = r.objects[i];
    CHECK((o.own == CutState::Cut) == (o.mesh != 0));
    std::vector<uint64_t> shared;
    for (const cut::CutShared &s : r.shared) {
      if (s.object == i && s.mesh != 0) {
        shared.push_back(s.mesh);
      }
    }
    if (const RenderMesh *source = world.findMesh(world.objects[i].mesh)) {
      checkPiece(o, *source, world.objects[i].world, shared);
    }
  }
  const MeshIndex index(world);
  for (const cut::CutCopy &c : r.copies) {
    const RenderObject &o = world.objects[c.object];
    const RenderPlacements &list = *index.placements(o.placements);
    const RenderPlacements::Clump &clump = list.clumps[int(c.clump)];
    CHECK(c.mesh != 0 && c.place == list.places[int(c.row)]);
    checkPiece(c, *index.find(list.groups[int(clump.group)].mesh),
               o.world * Mat4d::translation(clump.centre) * copyMatrix(&list.rows[int(c.row * 12)]), {});
  }
}

double Cut::ownArea(const RenderWorld &world, int object) const
{
  const RenderMesh *m = cut.find(r.objects[object].face);
  const Mat4d &w = world.objects[object].world;
  double sum = 0.0;
  for (int t = 0; m != nullptr && t < int(m->indices.size()); t += 3) {
    double3 p[3];
    for (int i = 0; i < 3; i++) {
      p[i] = w.direction(wide(m->position(m->indices[t + i])));
    }
    const double3 n = (p[1] - p[0]).cross(p[2] - p[0]);
    sum += 0.5 * std::sqrt(n.dot(n));
  }
  return sum;
}

double Cut::sharedArea(const RenderWorld &world, int object) const
{
  double sum = 0.0;
  for (const cut::CutShared &s : r.shared) {
    const RenderMesh *m = s.object == object ? cut.find(s.mesh) : nullptr;
    for (int t = 0; m != nullptr && t < int(m->indices.size()); t += 3) {
      double3 p[3];
      for (int i = 0; i < 3; i++) {
        p[i] = world.objects[object].world.direction(wide(m->position(m->indices[t + i])));
      }
      const double3 n = (p[1] - p[0]).cross(p[2] - p[0]);
      sum += 0.5 * std::sqrt(n.dot(n));
    }
  }
  return sum;
}

double cutArea(const RenderMesh &mesh, const CutPlane &plane)
{
  Scene s;
  s.add(mesh);
  const Cut c(s.world, plane);
  return c.r.objects[0].area;
}

Cover::Cover(const CutPlane &plane, const double3 &o) : origin(o)
{
  const double3 n = plane.normal;
  const double3 e = std::fabs(n[0]) < 0.6 ? double3(1, 0, 0) : double3(0, 1, 0);
  u = e.cross(n);
  u = u * (1.0 / std::sqrt(u.dot(u)));
  v = n.cross(u);
}

void Cover::add(const RenderMesh &mesh, const Mat4d &world)
{
  for (int t = 0; t < int(mesh.indices.size()); t += 3) {
    std::array<double2, 3> p;
    for (int i = 0; i < 3; i++) {
      const double3 d = world.point(wide(mesh.position(mesh.indices[t + i]))) - origin;
      p[size_t(i)] = double2(d.dot(u), d.dot(v));
    }
    if (forgedcc::render::mirrors(world)) {
      std::swap(p[1], p[2]); /* as the renderer does */
    }
    triangles.push_back(p);
  }
}

bool Cover::covers(const double2 &q) const
{
  for (const auto &t : triangles) {
    bool in = true;
    for (size_t i = 0; i < 3 && in; i++) {
      in = cross2(t[(i + 1) % 3] - t[i], q - t[i]) >= 0.0;
    }
    if (in) {
      return true;
    }
  }
  return false;
}

double winding(const RenderMesh &mesh, const double3 &p)
{
  double w = 0.0;
  for (int t = 0; t < int(mesh.indices.size()); t += 3) {
    double3 v[3];
    double l[3];
    for (int i = 0; i < 3; i++) {
      v[i] = wide(mesh.position(mesh.indices[t + i])) - p;
      l[i] = std::sqrt(v[i].dot(v[i]));
    }
    w += 2.0 * std::atan2(v[0].dot(v[1].cross(v[2])), l[0] * l[1] * l[2] + v[0].dot(v[1]) * l[2] +
                                                          v[1].dot(v[2]) * l[0] + v[2].dot(v[0]) * l[1]);
  }
  return w / (4.0 * kPi);
}

double volume(const RenderMesh &mesh)
{
  double six = 0.0;
  for (int t = 0; t < int(mesh.indices.size()); t += 3) {
    six += wide(mesh.position(mesh.indices[t]))
               .dot(wide(mesh.position(mesh.indices[t + 1])).cross(wide(mesh.position(mesh.indices[t + 2]))));
  }
  return six / 6.0;
}

bool closesWith(const RenderMesh &a, const RenderMesh &b)
{
  std::map<std::pair<std::array<float, 3>, std::array<float, 3>>, int> flow;
  for (const RenderMesh *m : {&a, &b}) {
    for (int t = 0; t < int(m->indices.size()); t += 3) {
      for (int i = 0; i < 3; i++) {
        const auto p = keyOf(m->position(m->indices[t + i])), q = keyOf(m->position(m->indices[t + (i + 1) % 3]));
        flow[{std::min(p, q), std::max(p, q)}] += p < q ? 1 : p > q ? -1 : 0;
      }
    }
  }
  for (const auto &e : flow) {
    if (e.second != 0) {
      return false;
    }
  }
  return true;
}

double sharedArea(const std::vector<double2> &a, const std::vector<double2> &b)
{
  if (a.size() < 3 || b.size() < 3) {
    return 0.0;
  }
  std::vector<double2> p = a;
  for (size_t i = 0; i < b.size() && !p.empty(); i++) {
    const double2 from = b[i], d = b[(i + 1) % b.size()] - from;
    std::vector<double2> in;
    for (size_t k = 0; k < p.size(); k++) {
      const double2 x = p[k], y = p[(k + 1) % p.size()];
      const double sx = cross2(d, x - from), sy = cross2(d, y - from);
      if (sx >= 0.0) {
        in.push_back(x);
      }
      if ((sx > 0.0 && sy < 0.0) || (sx < 0.0 && sy > 0.0)) {
        in.push_back(x + (y - x) * (sx / (sx - sy)));
      }
    }
    p = in;
  }
  double twice = 0.0;
  for (size_t k = 0; k < p.size(); k++) {
    twice += cross2(p[k] - p[0], p[(k + 1) % p.size()] - p[0]);
  }
  return 0.5 * twice;
}

std::vector<double2> boxSection(const Mat4d &world, const CutPlane &plane, const Cover &cover)
{
  std::vector<double2> p;
  for (int axis = 0; axis < 3; axis++) {
    for (int k = 0; k < 4; k++) {
      double3 a(0, 0, 0), b;
      a[(axis + 1) % 3] = k & 1;
      a[(axis + 2) % 3] = k >> 1;
      b = a;
      b[axis] = 1.0;
      a = world.point(a);
      b = world.point(b);
      const double da = plane.depth(a), db = plane.depth(b);
      if ((da > 0.0) != (db > 0.0)) {
        const double3 d = a + (b - a) * (da / (da - db)) - cover.origin;
        p.push_back(double2(d.dot(cover.u), d.dot(cover.v)));
      }
    }
  }
  double2 middle(0, 0);
  for (const double2 &q : p) {
    middle = middle + q * (1.0 / double(p.size()));
  }
  std::sort(p.begin(), p.end(), [&](const double2 &a, const double2 &b) {
    return std::atan2(a[1] - middle[1], a[0] - middle[0]) < std::atan2(b[1] - middle[1], b[0] - middle[0]);
  });
  return p;
}

int runCase(int argc, char **argv, const Case *cases, int count)
{
  const char *name = argc > 1 ? argv[1] : "";
  for (int i = 0; i < count; i++) {
    if (strcmp(name, cases[i].name) == 0) {
      cases[i].run();
      printf("%s: %s (%d failures)\n", name, failures == 0 ? "passed" : "FAILED", failures);
      if (closest.line > 0) {
        printf("  nearest to its limit: %g of %g, line %d: %s\n", closest.off, closest.within, closest.line, closest.what);
      }
      return failures == 0 ? 0 : 1;
    }
  }
  printf("no case '%s'; there are:", name);
  for (int i = 0; i < count; i++) {
    printf(" %s", cases[i].name);
  }
  printf("\n");
  return 2;
}

} // namespace cuttest
