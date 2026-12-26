#include "power_line.h"

#include "forgedcc/render/testing/meshes.h"

#include <cmath>

namespace copies {

namespace {

constexpr int kPolesARow = 40;
constexpr double kSpan = 40.0, kRow = 60.0;
constexpr double kPoleHeight = 10.0;

double groundAt(double x, double y)
{
  return 6.0 * std::sin(x / 90.0) + 4.0 * std::cos(y / 70.0) + 2.0 * std::sin((x + y) / 31.0);
}

/* Back and forth along the rows. */
double3 poleFoot(int i)
{
  const int row = i / kPolesARow, along = i % kPolesARow;
  const double x = kSpan * (row % 2 == 0 ? along : kPolesARow - 1 - along), y = kRow * row;
  return double3(x, y, groundAt(x, y));
}

RenderMesh moved(RenderMesh m, const float3 &by)
{
  for (uint32_t v = 0; v < m.vertexCount(); v++) {
    for (int c = 0; c < 3; c++) {
      m.positions[int(v) * 3 + c] += by[c];
    }
  }
  m.faces.clear();
  m.computeBounds();
  return m;
}

/* Adds @p m to @p to, as a part of its own or to the last. */
void join(RenderMesh *to, const RenderMesh &m, bool part)
{
  const uint32_t base = to->vertexCount(), first = uint32_t(to->indices.size());
  for (float v : m.positions) {
    to->positions.append(v);
  }
  for (float v : m.normals) {
    to->normals.append(v);
  }
  for (uint32_t i : m.indices) {
    to->indices.append(base + i);
  }
  if (part) {
    to->parts.append({first, uint32_t(m.indices.size())});
  }
  else if (to->parts.size() > 0) {
    to->parts.last().indexCount += uint32_t(m.indices.size());
  }
  to->computeBounds();
}

/* A strut from the post up to an arm, to the side +y only: its mirror image is another shape. */
RenderMesh braceMesh()
{
  RenderMesh m;
  m.id = 1;
  m.version = 1;
  const double3 from(0.08, 0.16, 7.6), to(0.08, 1.0, 8.5);
  double3 along = to - from;
  along.normalize();
  const double3 side(1, 0, 0), up = side.cross(along);
  const double3 corners[4] = {side * -0.05 + up * -0.05, side * 0.05 + up * -0.05, side * 0.05 + up * 0.05,
                              side * -0.05 + up * 0.05};
  for (int k = 0; k < 4; k++) {
    const double3 &a = corners[k], &b = corners[(k + 1) % 4];
    const double3 out = (b - a).cross(along);
    double3 n = out;
    n.normalize();
    const uint32_t base = m.vertexCount();
    for (const double3 &p : {from + a, from + b, to + b, to + a}) {
      for (int c = 0; c < 3; c++) {
        m.positions.append(float(p[c]));
        m.normals.append(float(n[c]));
      }
    }
    for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) {
      m.indices.append(base + i);
    }
  }
  m.computeBounds();
  return m;
}

/* From (0, 0, 0) to (length, 0, rise), a tube of four sides, hanging by @p sag in the middle. */
RenderMesh wireMesh(uint64_t id, double length, double rise, double sag)
{
  constexpr int kPieces = 12;
  constexpr double kRadius = 0.03;
  RenderMesh m;
  m.id = id;
  m.version = 1;
  for (int i = 0; i <= kPieces; i++) {
    const double t = double(i) / kPieces;
    const double3 centre(length * t, 0.0, rise * t - 4.0 * sag * t * (1.0 - t));
    double3 along(length, 0.0, rise - 4.0 * sag * (1.0 - 2.0 * t));
    along.normalize();
    const double3 side(0, 1, 0), up = along.cross(side);
    for (int k = 0; k < 4; k++) {
      const double a = 1.5707963267948966 * k;
      const double3 n = side * std::cos(a) + up * std::sin(a);
      for (int c = 0; c < 3; c++) {
        m.positions.append(float(centre[c] + kRadius * n[c]));
        m.normals.append(float(n[c]));
      }
    }
  }
  for (uint32_t i = 0; i < kPieces; i++) {
    for (uint32_t k = 0; k < 4; k++) {
      const uint32_t a = i * 4 + k, b = i * 4 + (k + 1) % 4;
      for (uint32_t v : {a, a + 4, b, b, a + 4, b + 4}) {
        m.indices.append(v);
      }
    }
  }
  m.computeBounds();
  return m;
}

/* A pole's turn about z: across the line at its foot. */
double turnOf(int i)
{
  return i / kPolesARow % 2 == 0 ? 0.0 : 3.14159265358979323846;
}

const RenderMaterial kWood = material(float3(0.42f, 0.27f, 0.15f), 0.0f, 0.85f);
const RenderMaterial kSteel = material(float3(0.55f, 0.57f, 0.6f), 1.0f, 0.45f);
const RenderMaterial kGlass = material(float3(0.15f, 0.4f, 0.35f), 0.0f, 0.15f);
const RenderMaterial kWire = material(float3(0.08f, 0.08f, 0.09f), 0.0f, 0.4f);

/* The wires from @p a to @p b, whose poles stand at @p from and @p to: into the copies from @p at on. */
void hang(PowerLine *line, const double3 &from, const double3 &to, size_t at, uint64_t firstId)
{
  const double dx = to[0] - from[0], dy = to[1] - from[1];
  const double length = std::sqrt(dx * dx + dy * dy), turn = std::atan2(dy, dx);
  /* Across the span, not across each pole: at the end of a row the wires still run from pole to pole. */
  const double sags[3] = {1.0, 1.3, 1.6}, heights[3] = {9.7, 8.7, 8.7}, across[4] = {-1.1, 1.1, -0.9, 0.9};
  CopyModel &m = line->model;
  int meshes[3];
  for (int k = 0; k < 3; k++) {
    meshes[k] = m.addMesh(wireMesh(firstId + uint64_t(k), length, to[2] - from[2], sags[k]), {kWire});
  }
  for (int k = 0; k < 4; k++) {
    const int kind = k < 2 ? 0 : k - 1;
    CopyModel::Copy &c = m.copies[at + size_t(k)];
    c.mesh = meshes[kind];
    c.at = Mat4d::translation(from) * Mat4d::rotation(double3(0, 0, 1), turn) *
           Mat4d::translation(double3(0, across[k], heights[kind]));
  }
}

} // namespace

PowerLine powerLine(int poles, bool whole)
{
  PowerLine line;
  CopyModel &m = line.model;
  line.poleCopies = whole ? 1 : 5;
  line.spanCopies = 4;
  RenderMesh post = moved(testing::makeBox(1000, float3(0.15f, 0.15f, 5.5f)), float3(0, 0, 4.5f));
  RenderMesh arm = moved(testing::makeBox(1001, float3(0.08f, 1.3f, 0.1f)), float3(0, 0, 0));
  RenderMesh brace = braceMesh();
  brace.id = 1002;
  uint64_t next = 1003;
  if (whole) {
    RenderMesh pole;
    pole.id = 1000;
    pole.version = 1;
    join(&pole, post, true);
    join(&pole, moved(arm, float3(0, 0, 9.4f)), true);
    join(&pole, moved(arm, float3(0, 0, 8.4f)), false);
    join(&pole, brace, false);
    bool first = true;
    for (const float3 &at : {float3(0, -1.1f, 9.6f), float3(0, 1.1f, 9.6f), float3(0, -0.9f, 8.6f), float3(0, 0.9f, 8.6f)}) {
      join(&pole, moved(testing::makeBox(1, float3(0.06f, 0.06f, 0.12f)), at), first);
      first = false;
    }
    m.addMesh(pole, {kWood, kSteel, kGlass});
  }
  else {
    m.addMesh(post, {kWood});
    m.addMesh(arm, {kSteel});
    m.addMesh(brace, {kSteel});
  }
  for (int i = 0; i < poles; i++) {
    const double3 foot = poleFoot(i);
    const Mat4d at = Mat4d::translation(foot) * Mat4d::rotation(double3(0, 0, 1), turnOf(i));
    const Mat4d mirror = Mat4d::scaling(double3(1, -1, 1));
    line.poleAt.push_back(int(m.copies.size()));
    if (whole) {
      m.add(0, i % 3 == 0 ? at * mirror : at);
    }
    else {
      m.add(0, at);
      m.add(1, at * Mat4d::translation(double3(0, 0, 9.4)));
      m.add(1, at * Mat4d::translation(double3(0, 0, 8.4)));
      m.add(2, at);
      m.add(2, at * mirror);
    }
  }
  for (int i = 0; i + 1 < poles; i++) {
    line.spanAt.push_back(int(m.copies.size()));
    m.copies.resize(m.copies.size() + 4);
    hang(&line, poleFoot(i), poleFoot(i + 1), size_t(line.spanAt.back()), next);
    next += 3;
  }
  return line;
}

void movePole(PowerLine *line, int pole, double by, uint64_t firstId)
{
  const Mat4d move = Mat4d::translation(double3(0, by, 0));
  for (int k = 0; k < line->poleCopies; k++) {
    CopyModel::Copy &c = line->model.copies[size_t(line->poleAt[size_t(pole)] + k)];
    c.at = move * c.at;
  }
  const double3 foot = poleFoot(pole) + double3(0, by, 0);
  if (pole > 0) {
    hang(line, poleFoot(pole - 1), foot, size_t(line->spanAt[size_t(pole - 1)]), firstId);
  }
  if (size_t(pole) < line->spanAt.size()) {
    hang(line, foot, poleFoot(pole + 1), size_t(line->spanAt[size_t(pole)]), firstId + 3);
  }
}

RenderMesh powerLineGround(uint64_t id, int poles)
{
  RenderMesh m;
  m.id = id;
  m.version = 1;
  const double wide = kSpan * (poles < kPolesARow ? poles : kPolesARow) + 80.0;
  const double deep = kRow * ((poles - 1) / kPolesARow + 1) + 80.0;
  const int nx = int(wide / 10.0), ny = int(deep / 10.0);
  for (int j = 0; j <= ny; j++) {
    for (int i = 0; i <= nx; i++) {
      const double x = -60.0 + wide * i / nx, y = -70.0 + deep * j / ny;
      const double3 n0(-(groundAt(x + 0.5, y) - groundAt(x - 0.5, y)), -(groundAt(x, y + 0.5) - groundAt(x, y - 0.5)), 1.0);
      double3 n = n0;
      n.normalize();
      for (double v : {x, y, groundAt(x, y)}) {
        m.positions.append(float(v));
      }
      for (int c = 0; c < 3; c++) {
        m.normals.append(float(n[c]));
      }
    }
  }
  for (int j = 0; j < ny; j++) {
    for (int i = 0; i < nx; i++) {
      const uint32_t a = uint32_t(j * (nx + 1) + i), b = a + 1, c = a + uint32_t(nx) + 1, d = c + 1;
      for (uint32_t v : {a, b, d, a, d, c}) {
        m.indices.append(v);
      }
    }
  }
  m.computeBounds();
  return m;
}

RenderWorld powerLineWorld(int poles, bool shadowed, uint32_t width, uint32_t height)
{
  RenderWorld w;
  w.meshes.append(powerLineGround(1, poles));
  w.objects.append(rtest::object(1, 1, Mat4d(), float3(0.32f, 0.42f, 0.2f), 0.0f, 0.95f));
  w.lights.sun.direction = float3(0.5f, 0.45f, -0.7f);
  w.lights.sun.color = float3(1.0f, 0.94f, 0.85f);
  w.lights.sun.shadowed = shadowed;
  w.lights.environment.color = float3(0.45f, 0.58f, 0.75f);
  Bounds3d all = w.bounds();
  all.max[2] += kPoleHeight;
  frameAll(&w.camera, all, width, height, double3(-0.4, -1.0, 0.45));
  return w;
}

} // namespace copies
