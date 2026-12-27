/* The cut view's geometry on shapes whose sections are known exactly (docs/plans/2026-12-19-cut-view.md, "Tests").
 * No GPU. The random cases are in test_cut_random.cc.
 *
 *   forgedcc_cut_tests box|clip|parts|cells|inside|open|junctions|placed|kept|errors */
#include "cut_cases.h"

#include "forgedcc/render/cut/arrange.h"

#include <algorithm>
#include <cmath>

using namespace cuttest;

namespace {

const CutPlane kMiddle = planeAt({0, 0, 0.5}, {0, 0, 1});

/* The kept half and its cut face close up, and hold the right volume. */
void checkHalf(const RenderMesh &mesh, const CutPlane &plane, double area, double kept)
{
  Scene s;
  s.add(mesh);
  const Cut c(s.world, plane);
  const CutObject &o = c.r.objects[0];
  CHECK(o.state == CutState::Cut && !o.open && !o.crossing && !o.overlapsUnknown);
  CHECK_NEAR(o.area, area, 1e-6 * area);
  CHECK_NEAR(c.ownArea(s.world, 0), area, 1e-6 * area);
  const RenderMesh *half = c.cut.find(o.mesh), *face = c.cut.find(o.face);
  if (half == nullptr || face == nullptr) {
    CHECK(false);
    return;
  }
  CHECK(closesWith(*half, *face));
  CHECK_NEAR(volume(joined(*half, *face)), kept, 1e-6 * kept);
}

void box()
{
  const RenderMesh unit = boxMesh({0, 0, 0}, {1, 1, 1});
  checkHalf(unit, kMiddle, 1.0, 0.5);
  checkHalf(unit, planeAt({0.25, 0, 0}, {1, 0, 0}), 1.0, 0.25);
  checkHalf(unit, planeAt({0, 0.25, 0}, {0, -3, 0}), 1.0, 0.75);
  /* Through the middle across a diagonal: a regular hexagon with sides of √2/2. */
  checkHalf(unit, planeAt({0.5, 0.5, 0.5}, {1, 1, 1}), 0.75 * std::sqrt(3.0), 0.5);
  checkHalf(unit, planeAt({0.5, 0.5, 0.5}, {-1, 1, -1}), 0.75 * std::sqrt(3.0), 0.5);
  /* Through four corners, and one corner cut off. */
  checkHalf(unit, planeAt({0, 0, 0}, {1, -1, 0}), std::sqrt(2.0), 0.5);
  checkHalf(unit, planeAt({1, 1, 0.5}, {1, 1, 1}), std::sqrt(3.0) / 8.0, 1.0 - 1.0 / 48.0);
  /* 1 by 2 by 4, z = 1 + 0.3 x + 0.2 y: stretched by the slope. */
  checkHalf(boxMesh({0, 0, 0}, {1, 2, 4}), planeAt({0, 0, 1}, {-0.3, -0.2, 1}), 2.0 * std::sqrt(1.13), 2.7);

  /* Cut at its top it is filled there; at its bottom it is gone; a corner that only touches changes nothing. */
  checkHalf(unit, planeAt({0, 0, 1}, {0, 0, 1}), 1.0, 1.0);
  Scene s;
  s.add(unit);
  CHECK(Cut(s.world, planeAt({0, 0, 0}, {0, 0, 1})).r.objects[0].state == CutState::LeftOut);
  CHECK(Cut(s.world, planeAt({0, 0, -1}, {0, 0, 1})).r.objects[0].state == CutState::LeftOut);
  CHECK(Cut(s.world, planeAt({0, 0, 2}, {0, 0, 1})).r.objects[0].state == CutState::Whole);
  CHECK(Cut(s.world, planeAt({0, 0, 0}, {0, 0, -1})).r.objects[0].area == 1.0);
  const Cut corner(s.world, planeAt({1, 1, 1}, {1, 1, 1}));
  CHECK(corner.r.objects[0].area == 0.0 && corner.r.objects[0].face == 0);
  CHECK(corner.cut.find(corner.r.objects[0].mesh) == nullptr ||
        std::fabs(volume(*corner.cut.find(corner.r.objects[0].mesh)) - 1.0) < 1e-6);
  /* The bounds of a ball cross this plane, and the ball doesn't. */
  Scene round;
  round.add(ball(16));
  const Cut near(round.world, planeAt(double3(1, 1, 1) * 0.6, {1, 1, 1}));
  CHECK(near.r.objects[0].state == CutState::Whole && near.r.made == 0);
  CHECK(Cut(round.world, planeAt(double3(1, 1, 1) * -0.6, {1, 1, 1})).r.objects[0].state == CutState::LeftOut);
}

/* What the kept triangles carry: face numbers, normals, and the corners of the mesh. */
void clip()
{
  Scene s;
  s.add(boxMesh({0, 0, 0}, {1, 1, 1}));
  s.add(ball(24), Mat4d::translation({0, 3, 0.5}));
  /* UVs that are linear in the place, so that a new vertex's are known. */
  const auto uvAt = [](const float3 &p) { return litestl::math::float2(0.5f * p[0] - 0.25f * p[2], p[1] + 2.0f * p[2]); };
  s.world.meshes[0].uvSets.append(RenderUvSet());
  s.world.meshes[0].uvSets[0].name = "Map";
  for (uint32_t v = 0; v < s.world.meshes[0].vertexCount(); v++) {
    const litestl::math::float2 t = uvAt(s.world.meshes[0].position(v));
    s.world.meshes[0].uvSets[0].uvs.append(t[0]);
    s.world.meshes[0].uvSets[0].uvs.append(t[1]);
  }
  const RenderMesh box = s.world.meshes[0];
  const Cut c(s.world, planeAt({0, 0, 0.4}, {0.2, 0.1, 1}));
  const RenderMesh *half = c.cut.find(c.r.objects[0].mesh);
  CHECK(half != nullptr && half->faces.size() == half->vertexCount());
  for (int t = 0; half != nullptr && t < int(half->indices.size()); t += 3) {
    const uint32_t a = half->indices[t], b = half->indices[t + 1], d = half->indices[t + 2];
    const float f = half->faces[a];
    CHECK(f == half->faces[b] && f == half->faces[d]);
    /* Each triangle still lies on its face, whose first corner is vertex 4 f of the box. */
    const uint32_t first = uint32_t(f) * 4;
    for (uint32_t v : {a, b, d}) {
      CHECK(half->normal(v) == box.normal(first));
      CHECK(std::fabs((half->position(v) - box.position(first)).dot(box.normal(first))) < 1e-6f);
    }
    const float3 n = (half->position(b) - half->position(a)).cross(half->position(d) - half->position(a));
    CHECK(n.dot(box.normal(first)) > 0.0f);
  }
  const RenderUvSet *uvs = half != nullptr ? half->findUvSet("Map") : nullptr;
  CHECK(uvs != nullptr && uvs->uvs.size() == size_t(half->vertexCount()) * 2 && half->validate().ok());
  for (uint32_t v = 0; uvs != nullptr && v < half->vertexCount(); v++) {
    const litestl::math::float2 t = uvAt(half->position(v));
    CHECK(std::fabs(uvs->uvs[int(v * 2)] - t[0]) < 1e-6f && std::fabs(uvs->uvs[int(v * 2 + 1)] - t[1]) < 1e-6f);
  }
  /* On a ball the normal is the position, at the new points too. */
  const RenderMesh *cap = c.cut.find(c.r.objects[1].mesh);
  CHECK(cap != nullptr && cap->faces.size() == 0);
  for (uint32_t v = 0; cap != nullptr && v < cap->vertexCount(); v++) {
    CHECK(cap->normal(v).dot(cap->position(v)) > 0.99f);
  }
  /* The world isn't touched. */
  CHECK(s.world.meshes[0].positions.size() == box.positions.size() && s.world.objects[0].mesh == 1);
}

/* The parts of what is kept: each triangle in the part it was in, and a part of its own for each that is gone. */
void parts()
{
  RenderMesh mesh = boxMesh({0, 0, 0}, {1, 1, 1}); /* face k is triangles 2 k and 2 k + 1 */
  const uint32_t counts[] = {0, 6, 0, 18, 6, 0, 6, 0};
  uint32_t first = 0;
  for (uint32_t n : counts) {
    mesh.parts.append({first, n});
    first += n;
  }
  const auto partOfFace = [&](int face) { return face < 1 ? 1 : face < 4 ? 3 : face < 5 ? 4 : 6; };
  const CutPlane planes[] = {planeAt({0, 0, 0.4}, {0.2, 0.1, 1}), planeAt({0, 0, 0.5}, {0, 0, 1}),
                             planeAt({0, 0, 0.5}, {0, 0, -1}),    planeAt({0.5, 0, 0}, {1, 0, 0}),
                             planeAt({0, 0.5, 0}, {0, -1, 0}),    planeAt({1, 1, 0.9}, {1, 1, 1})};
  int gone = 0;
  for (const CutPlane &plane : planes) {
    Scene s;
    s.add(mesh);
    const Cut c(s.world, plane);
    const RenderMesh *half = c.cut.find(c.r.objects[0].mesh), *face = c.cut.find(c.r.objects[0].face);
    CHECK(half != nullptr && face != nullptr);
    if (half == nullptr || face == nullptr) {
      return;
    }
    CHECK(face->parts.size() == 0);
    CHECK(half->validate().ok() && half->parts.size() == mesh.parts.size());
    for (int k = 0; k < int(half->parts.size()); k++) {
      const MeshPart &p = half->parts[k];
      gone += p.indexCount == 0 && mesh.parts[k].indexCount > 0;
      for (uint32_t i = p.firstIndex; i < p.firstIndex + p.indexCount; i++) {
        CHECK(partOfFace(int(half->faces[half->indices[int(i)]])) == k);
      }
    }
  }
  CHECK(gone >= 3); /* the top, the bottom and the side at x = 0 or 1, each a part of its own at least once */
  /* A mesh without parts stays so. */
  Scene s;
  s.add(boxMesh({0, 0, 0}, {1, 1, 1}));
  const Cut c(s.world, kMiddle);
  CHECK(c.cut.find(c.r.objects[0].mesh)->parts.size() == 0);
}

/* Cells in a grid, made in the order given. */
RenderMesh cellsIn(const std::vector<int> &order, int width)
{
  Solids g;
  for (int i : order) {
    g.box({double(i % width), double(i / width), 0}, {double(i % width + 1), double(i / width + 1), 1});
  }
  return g.mesh();
}

void cells()
{
  std::vector<int> row = {0, 1, 2};
  do {
    CHECK_NEAR(cutArea(cellsIn(row, 3), kMiddle), 3.0, 1e-5);
  } while (std::next_permutation(row.begin(), row.end()));

  /* 3 × 3: the order decides only which way each of the 12 shared walls faces, so every way covers every order. */
  std::vector<int> order = {0, 1, 2, 3, 4, 5, 6, 7, 8};
  const Solids nine = [&] {
    Solids g;
    for (int i : order) {
      g.box({double(i % 3), double(i / 3), 0}, {double(i % 3 + 1), double(i / 3 + 1), 1});
    }
    return g;
  }();
  std::vector<size_t> inner;
  for (size_t q = 0; q < nine.quads.size(); q++) {
    const double3 m = (nine.quads[q][0] + nine.quads[q][2]) * 0.5;
    if (m[2] == 0.5 && (m[0] == 1.0 || m[0] == 2.0 || m[1] == 1.0 || m[1] == 2.0)) {
      inner.push_back(q);
    }
  }
  CHECK(inner.size() == 12);
  for (int ways = 0; ways < 1 << 12; ways++) {
    Solids g = nine;
    for (int k = 0; k < 12; k++) {
      if (ways >> k & 1) {
        std::reverse(g.quads[inner[size_t(k)]].begin(), g.quads[inner[size_t(k)]].end());
      }
    }
    CHECK_NEAR(cutArea(g.mesh(), kMiddle), 9.0, 1e-5);
  }

  Random r(8);
  std::vector<int> many(64);
  for (int i = 0; i < 64; i++) {
    many[size_t(i)] = i;
  }
  for (int n = 0; n < 40; n++) {
    CHECK_NEAR(cutArea(cellsIn(many, 8), kMiddle), 64.0, 1e-4);
    for (int i = 63; i > 0; i--) {
      std::swap(many[size_t(i)], many[size_t(r.below(i + 1))]);
    }
  }
}

/* Solids, cavities and empty spaces inside one mesh. */
void inside()
{
  Solids hollow;
  hollow.box({0, 0, 0}, {4, 4, 1});
  hollow.box({1, 1, 0.125}, {3, 3, 0.875}, true);
  CHECK_NEAR(cutArea(hollow.mesh(), kMiddle), 12.0, 1e-5);

  Solids block;
  block.box({0, 0, 0}, {9, 9, 1});
  for (int i = 0; i < 16; i++) {
    const double x = 1 + 2 * (i % 4), y = 1 + 2 * (i / 4);
    block.box({x, y, 0.25}, {x + 1, y + 1, 0.75});
  }
  CHECK_NEAR(cutArea(block.mesh(), kMiddle), 81.0, 1e-4);

  Solids crossing = hollow; /* a rod through the cavity's wall and into the cavity */
  crossing.box({-1, 1.5, 0.25}, {2, 2.5, 0.75});
  CHECK_NEAR(cutArea(crossing.mesh(), kMiddle), 12.0 + 1.0 + 1.0, 1e-5);

  Solids touching = hollow; /* a second cavity, which meets the first along an edge */
  touching.box({3, 3, 0.125}, {3.5, 3.5, 0.875}, true);
  CHECK_NEAR(cutArea(touching.mesh(), kMiddle), 11.75, 1e-5);

  Solids through = hollow; /* two cavities through each other */
  through.box({2, 2, 0.25}, {3.5, 3.5, 0.75}, true);
  CHECK_NEAR(cutArea(through.mesh(), kMiddle), 16 - 4 - 2.25 + 1, 1e-5);

  for (int way = 0; way < 3; way++) {
    Solids pair; /* two cells with a shared wall, and a cavity: apart from it, touching it, crossing it */
    pair.box({0, 0, 0}, {4, 4, 1});
    pair.box({4, 0, 0}, {8, 4, 1});
    if (way == 1) {
      const double3 p[4] = {{4, 2, 0}, {3, 3, 0}, {2, 2, 0}, {3, 1, 0}};
      const double3 low(0, 0, 0.125), high(0, 0, 0.875);
      for (int i = 0; i < 4; i++) {
        pair.quad({p[(i + 1) % 4] + low, p[i] + low, p[i] + high, p[(i + 1) % 4] + high});
      }
      pair.quad({p[0] + low, p[1] + low, p[2] + low, p[3] + low});
      pair.quad({p[3] + high, p[2] + high, p[1] + high, p[0] + high});
    }
    else {
      const double x = way == 0 ? 1 : 3;
      pair.box({x, 1, 0.125}, {x + 2, 3, 0.875}, true);
    }
    CHECK_NEAR(cutArea(pair.mesh(), kMiddle), way == 1 ? 30.0 : 28.0, 1e-5);
  }

  Solids court; /* eight cells round a courtyard open to the sky; cut aslant too */
  for (int i = 0; i < 9; i++) {
    if (i != 4) {
      court.box({double(i % 3), double(i / 3), 0}, {double(i % 3 + 1), double(i / 3 + 1), 1});
    }
  }
  CHECK_NEAR(cutArea(court.mesh(), kMiddle), 8.0, 1e-5);
  CHECK_NEAR(cutArea(court.mesh(), planeAt({1.5, 1.5, 0.5}, {0.1, 0.05, 1})), 8.0 * std::sqrt(1.0125), 1e-5);
  /* With a roof it can't be told from a solid cell, and is filled. This records the limit. */
  court.box({1, 1, 0}, {2, 2, 1});
  CHECK_NEAR(cutArea(court.mesh(), kMiddle), 9.0, 1e-5);

  /* One face turned over; a whole box inside out; and a room in thick walls, stored as a block in a block: filled,
   * which is the limit in the plan's "What it doesn't say". */
  Solids turned;
  turned.box({0, 0, 0}, {1, 1, 1});
  for (size_t q = 0; q < 6; q++) {
    Solids one = turned;
    std::reverse(one.quads[q].begin(), one.quads[q].end());
    CHECK_NEAR(cutArea(one.mesh(), kMiddle), 1.0, 1e-6);
  }
  Solids inward;
  inward.box({0, 0, 0}, {1, 1, 1}, true);
  CHECK_NEAR(cutArea(inward.mesh(), kMiddle), 1.0, 1e-6);
  Solids room;
  room.box({0, 0, 0}, {4, 4, 1});
  room.box({0.25, 0.25, 0.125}, {3.75, 3.75, 0.875});
  CHECK_NEAR(cutArea(room.mesh(), kMiddle), 16.0, 1e-5);
}

struct Filled {
  double area;
  bool open;
};

Filled fillOf(const RenderMesh &mesh, const CutPlane &plane = kMiddle)
{
  Scene s;
  s.add(mesh);
  const Cut c(s.world, plane);
  CHECK(c.r.objects[0].state == CutState::Cut);
  return {c.r.objects[0].area, c.r.objects[0].open};
}

/* Meshes that aren't closed, or only in part. */
void open()
{
  Solids lidless;
  lidless.box({0, 0, 0}, {1, 1, 1}, false, 5);
  const RenderMesh cup = lidless.mesh(), cube = boxMesh({0, 0, 0}, {1, 1, 1});
  for (const RenderMesh &m : {cup, joined(cup, cup)}) {
    const Filled below = fillOf(m), across = fillOf(m, planeAt({0.5, 0, 0}, {1, 0, 0}));
    CHECK(below.area == 0.0 && below.open);
    CHECK(across.area == 0.0 && across.open);
  }
  /* The same box twice is one box, and a triangle twice or without area changes nothing. */
  CHECK_NEAR(fillOf(joined(cube, cube)).area, 1.0, 1e-6);
  RenderMesh again = cube;
  for (uint32_t i : {0u, 1u, 2u, 3u, 3u, 2u, 5u, 5u, 5u}) {
    again.indices.append(i);
  }
  CHECK_NEAR(fillOf(again).area, 1.0, 1e-6);

  Solids fin;
  fin.box({0, 0, 0}, {1, 1, 1});
  fin.quad({{1, 0, 0}, {2, 0, 0}, {2, 0, 1}, {1, 0, 1}});
  fin.quad({{0, 0, 0}, {0.5, 0.5, 0}, {0.5, 0.5, 1}, {0, 0, 1}});
  const Filled f = fillOf(fin.mesh());
  CHECK_NEAR(f.area, 1.0, 1e-6);
  CHECK(!f.open);

  /* A closed box and an open one in one mesh: one is filled, and the warning still comes. */
  const Filled both = fillOf(joined(cube, baked(cup, Mat4d::translation({3, 0, 0}))));
  CHECK_NEAR(both.area, 1.0, 1e-6);
  CHECK(both.open);
  /* A lidless cell with a closed one beside it, which gives it its fourth wall. */
  Solids beside;
  beside.box({0, 0, 0}, {1, 1, 1}, false, 5);
  beside.box({1, 0, 0}, {2, 1, 1});
  CHECK_NEAR(fillOf(beside.mesh()).area, 1.0, 1e-6);
  /* A sheet: nothing to fill. */
  Solids sheet;
  sheet.quad({{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}});
  CHECK(fillOf(sheet.mesh()).open);
}

/* Faces that meet in T-junctions: one side of a box in pieces, its neighbours whole. */
void junctions()
{
  Random r(3);
  for (int pieces = 1; pieces < 6; pieces++) {
    Solids s;
    s.box({0, 0, 0}, {1, 1, 1}, false, 1);
    std::vector<double> at = {0.0, 1.0};
    for (int i = 1; i < pieces; i++) {
      at.push_back(r.between(0.05, 0.95));
    }
    std::sort(at.begin(), at.end());
    for (int i = 0; i < pieces; i++) {
      const double a = at[size_t(i)], b = at[size_t(i) + 1];
      s.quad({{1, a, 0}, {1, b, 0}, {1, b, 1}, {1, a, 1}});
    }
    for (int n = 0; n < 100; n++) {
      const Mat4d m = n % 2 == 0 ? Mat4d() : Mat4d::translation({3, -5, 7}) * r.turn();
      const double3 p = m.point({r.between(0.2, 0.8), r.between(0.2, 0.8), r.between(0.2, 0.8)});
      const CutPlane plane = planeAt(p, r.direction());
      const Cover cover(plane, p);
      const std::vector<double2> section = boxSection(m, plane, cover);
      const double area = cuttest::sharedArea(section, section);
      CHECK_NEAR(cutArea(baked(s.mesh(), m), plane), area, 1e-5);
    }
  }
}

/* The same box at every size and place, cut across and exactly at its top. */
void placed()
{
  Random r(9);
  const RenderMesh unit = boxMesh({0, 0, 0}, {1, 1, 1});
  for (double size : {1.0, 0.005, 300.0}) {
    for (double at : {0.0, 1.0, 100.0, 1000.0}) {
      const Mat4d scale = Mat4d::scaling({size, size, size});
      for (int n = 0; n < 60; n++) {
        const Mat4d place = Mat4d::translation({at, -at, 0.7 * at}) * r.turn();
        const double3 up = place.direction({0, 0, 1});
        const double3 middle = (place * scale).point({0.5, 0.5, 0.5}), top = (place * scale).point({0.5, 0.5, 1});
        const double3 tilt = place.direction({0.2, 0.1, 1});
        for (int way = 0; way < 3; way++) {
          /* By the matrix alone, by the mesh alone, and mirrored by the matrix. */
          const Mat4d mirror = Mat4d::translation({1, 0, 0}) * Mat4d::scaling({-1, 1, 1});
          Scene s;
          s.add(way == 1 ? baked(unit, place * scale) : unit,
                way == 0 ? place * scale : way == 1 ? Mat4d() : place * scale * mirror);
          /* In the mesh, floats far from the origin are coarse: their step against the size. */
          const double step = way == 1 ? at * 1.2e-7 / size : 0.0;
          const double within = 1e-5 + 40.0 * step;
          const double a = size * size;
          CHECK_NEAR(Cut(s.world, planeAt(middle, up)).r.objects[0].area / a, 1.0, within);
          CHECK_NEAR(Cut(s.world, planeAt(middle, tilt)).r.objects[0].area / a, std::sqrt(1.05), within);
          CHECK_NEAR(Cut(s.world, planeAt(top, up)).r.objects[0].area / a, 1.0, within);
        }
      }
    }
  }
  /* Unequal scales: 3 by 0.01 by 2, cut at half its length. */
  Scene s;
  s.add(unit, Mat4d::rotation({1, 2, 3}, 0.7) * Mat4d::scaling({3, 0.01, 2}));
  const Mat4d &w = s.world.objects[0].world;
  CHECK_NEAR(Cut(s.world, planeAt(w.point({0.5, 0, 0}), Mat4d::rotation({1, 2, 3}, 0.7).direction({1, 0, 0})))
                 .r.objects[0]
                 .area,
             0.02, 1e-7);
}

/* What is kept between calls. */
void kept()
{
  Scene s;
  s.add(boxMesh({0, 0, 0}, {1, 1, 1}));
  s.add(boxMesh({0, 0, 0}, {1, 1, 1}), Mat4d::translation({0.5, 0, 0}));
  s.add(ball(12), Mat4d::translation({10, 0, 0}));
  Cut c(s.world, kMiddle);

  /* The cut numbers its meshes from 2^63 on, and skips the ids that the world's own meshes have. */
  Scene taken = s;
  for (uint64_t i = 0; i < 3; i++) {
    taken.world.meshes[int(i)].id = taken.world.objects[int(i)].mesh = (uint64_t(1) << 63) + 1 + i * 2;
  }
  const Cut beside(taken.world, kMiddle);
  CHECK(beside.r.made == c.r.made);
  for (const RenderMesh &m : beside.cut.meshes) {
    CHECK(taken.world.findMesh(m.id) == nullptr);
  }

  const CutResult first = c.r;
  CHECK(first.made > 0 && first.overlaps.size() == 1);
  auto same = [](const CutResult &a, const CutResult &b) {
    bool ok = a.objects.size() == b.objects.size() && a.shared.size() == b.shared.size() &&
              a.overlaps.size() == b.overlaps.size();
    for (int i = 0; i < int(a.objects.size()) && ok; i++) {
      ok = a.objects[i].mesh == b.objects[i].mesh && a.objects[i].face == b.objects[i].face &&
           a.objects[i].area == b.objects[i].area;
    }
    for (int i = 0; i < int(a.shared.size()) && ok; i++) {
      ok = a.shared[i].mesh == b.shared[i].mesh;
    }
    return ok;
  };
  /* Again, with the meshes put back the other way round. */
  Vector<RenderMesh> turned;
  while (c.cut.meshes.size() > 0) {
    turned.append(c.cut.meshes.pop_back());
  }
  c.cut.meshes = turned;
  c.again(s.world, kMiddle);
  CHECK(c.r.made == 0 && same(first, c.r));

  /* Only what changed is made again: the ball moved along the plane keeps its meshes. */
  s.world.objects[2].world = Mat4d::translation({20, 1, 0});
  c.again(s.world, kMiddle);
  CHECK(c.r.made == 0 && c.r.objects[2].mesh == first.objects[2].mesh);
  s.world.objects[2].world = Mat4d::translation({20, 1, 0.125});
  c.again(s.world, kMiddle);
  CHECK(c.r.made == 2 && c.r.objects[2].mesh != first.objects[2].mesh && c.r.objects[0].face == first.objects[0].face);
  /* One of the two that overlap moved: their faces are new, their cut meshes aren't. */
  s.world.objects[1].world = Mat4d::translation({0.25, 0, 0});
  c.again(s.world, kMiddle);
  CHECK(c.r.made == 3 && c.r.objects[1].mesh == first.objects[1].mesh);
  CHECK(c.r.overlaps.size() == 1);
  CHECK_NEAR(c.r.overlaps[0].area, 0.75, 1e-6);
  /* A new version of a mesh is cut again. */
  s.world.meshes[0] = boxMesh({0, 0, 0}, {1, 2, 1});
  s.world.meshes[0].id = 1;
  s.world.meshes[0].version = 2;
  c.again(s.world, kMiddle);
  CHECK_NEAR(c.r.objects[0].area, 2.0, 1e-6);
  /* Nothing is kept that the last call didn't use. */
  c.again(s.world, planeAt({0, 0, 50}, {0, 0, 1}));
  CHECK(c.cut.meshes.size() == 0 && c.r.made == 0);

  /* Objects with one mesh share what is made, a mirrored one too when the plane is at the same place in its mesh. */
  Scene t;
  t.add(boxMesh({0, 0, 0}, {1, 1, 1}));
  for (const Mat4d &m : {Mat4d::translation({3, 0, 0}), Mat4d::scaling({-1, 1, 1})}) {
    RenderObject o = t.world.objects[0];
    o.id = uint32_t(t.world.objects.size()) + 1;
    o.world = m;
    t.world.objects.append(o);
  }
  const Cut shared(t.world, kMiddle);
  CHECK(shared.r.made == 2 && shared.r.objects[0].face == shared.r.objects[1].face);
  CHECK(shared.r.objects[2].face == shared.r.objects[0].face);
  CHECK_NEAR(shared.r.objects[2].area, 1.0, 1e-6);
}

void errors()
{
  using forgedcc::render::cut::planeThrough;
  const double none = std::nan("");
  CHECK(!planeThrough({0, 0, 0}, {0, 0, 0}).ok());
  CHECK(!planeThrough({0, none, 0}, {0, 0, 1}).ok());
  CHECK(!planeThrough({0, 0, 0}, {0, INFINITY, 1}).ok());
  CHECK(planeThrough({0, 0, 0}, {0, 1e-300, 0}).ok() && planeThrough({0, 0, 0}, {1e300, 1e300, 0}).ok());

  Scene s;
  s.add(boxMesh({0, 0, 0}, {1, 1, 1}));
  WorldCut cut;
  CutResult r;
  CutPlane bad;
  bad.normal = double3(0, 0, 2);
  CHECK(!cut.cut(s.world, bad, &r).ok());
  s.world.objects[0].mesh = 9;
  CHECK(!cut.cut(s.world, kMiddle, &r).ok());
  s.world.objects[0].visible = false;
  CHECK(cut.cut(s.world, kMiddle, &r).ok() && r.objects[0].state == CutState::Hidden);
  s.world.objects[0].visible = true;
  s.world.objects[0].mesh = 1;
  s.world.objects[0].world.at(0, 3) = none;
  CHECK(!cut.cut(s.world, kMiddle, &r).ok());
  /* Flattened: across the cut it is clipped and has nothing to fill; along the cut it is on one side. */
  s.world.objects[0].world = Mat4d::scaling({0, 1, 1});
  CHECK(cut.cut(s.world, kMiddle, &r).ok() && r.objects[0].state == CutState::Cut && r.objects[0].face == 0);
  s.world.objects[0].world = Mat4d::scaling({1, 1, 0});
  CHECK(cut.cut(s.world, kMiddle, &r).ok() && r.objects[0].state == CutState::Whole);
  CHECK(cut.cut(s.world, planeAt({0, 0, -1}, {0, 0, 1}), &r).ok() && r.objects[0].state == CutState::LeftOut);
  /* Two segments that cross need a round of splitting. Without one, the answer is that it can't be done. */
  namespace fc = forgedcc::render::cut;
  const fc::Piece pieces[] = {{double2(0, 0), double2(1, 1)}, {double2(0, 1), double2(1, 0)}};
  CHECK(!fc::arrange(pieces, 0).ok);
  const fc::Arrangement split = fc::arrange(pieces);
  CHECK(split.ok && split.rounds == 1 && split.crossings == 1 && split.walls.size() == 4);
  /* An empty mesh, and an empty world. */
  Scene e;
  e.add(RenderMesh());
  CHECK(cut.cut(e.world, kMiddle, &r).ok() && r.objects[0].state == CutState::Hidden);
  CHECK(cut.cut(RenderWorld(), kMiddle, &r).ok() && r.objects.size() == 0);
}

} // namespace

int main(int argc, char **argv)
{
  const Case cases[] = {{"box", box},     {"clip", clip},           {"parts", parts},   {"cells", cells},   {"inside", inside}, {"open", open},
                        {"junctions", junctions}, {"placed", placed}, {"kept", kept}, {"errors", errors}};
  return runCase(argc, argv, cases, int(sizeof(cases) / sizeof(cases[0])));
}
