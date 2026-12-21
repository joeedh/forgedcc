#pragma once

/* Solids in a document, for stage 3b's tests (docs/plans/2026-12-17-renderer-pipeline-implementation.md): prisms
 * made with forgedcc::addSolid, whose faces are the ones a CAD part would have. */

#include "forgedcc/host/host.h"

#include <cmath>
#include <vector>

namespace rtest::docsolids {

/** A point of a cross-section, in x and z. */
struct XZ {
  double x, z;
};

/** The vertices and face loops of a solid, as addSolid takes them. */
struct Solid {
  litestl::util::Vector<double> xyz;
  litestl::util::Vector<uint32_t> loops;
  litestl::util::Vector<uint32_t> sizes;
};

/**
 * @p section (a simple polygon in x and z, either way round) extruded from y = −depth/2 to depth/2: one face for
 * each side of the section and one for each end. Repeated points are dropped. @p withoutFace leaves that face out
 * (the sides are numbered first, then the end at −y, then the one at +y).
 */
inline Solid prism(std::vector<XZ> section, double depth, int withoutFace = -1)
{
  std::vector<XZ> p;
  for (const XZ &q : section) {
    if (p.empty() || std::fabs(q.x - p.back().x) + std::fabs(q.z - p.back().z) > 1e-9) {
      p.push_back(q);
    }
  }
  while (p.size() > 1 && std::fabs(p[0].x - p.back().x) + std::fabs(p[0].z - p.back().z) <= 1e-9) {
    p.pop_back();
  }
  /* Counter-clockwise in x and z, so that the face at −y is the section in order (x × z is −y). */
  double area = 0.0;
  for (size_t i = 0; i < p.size(); i++) {
    const XZ &a = p[i], &b = p[(i + 1) % p.size()];
    area += a.x * b.z - b.x * a.z;
  }
  if (area < 0.0) {
    std::vector<XZ> r(p.rbegin(), p.rend());
    p = r;
  }
  const uint32_t n = uint32_t(p.size());
  Solid s;
  for (double y : {-0.5 * depth, 0.5 * depth}) {
    for (const XZ &q : p) {
      s.xyz.append(q.x);
      s.xyz.append(y);
      s.xyz.append(q.z);
    }
  }
  int face = 0;
  auto add = [&](std::initializer_list<uint32_t> loop) {
    if (face++ == withoutFace) {
      return;
    }
    for (uint32_t v : loop) {
      s.loops.append(v);
    }
    s.sizes.append(uint32_t(loop.size()));
  };
  for (uint32_t i = 0; i < n; i++) {
    const uint32_t j = (i + 1) % n;
    add({j, i, n + i, n + j});
  }
  if (face++ != withoutFace) {
    for (uint32_t i = 0; i < n; i++) {
      s.loops.append(i);
    }
    s.sizes.append(n);
  }
  if (face++ != withoutFace) {
    for (uint32_t i = 0; i < n; i++) {
      s.loops.append(n + (n - 1 - i));
    }
    s.sizes.append(n);
  }
  return s;
}

inline coredcc::Status addPrism(forgedcc::Host &h, const char *name, const Solid &s, double x = 0, double y = 0,
                                double z = 0)
{
  return forgedcc::addSolid(h, name, s.xyz, s.loops, s.sizes, x, y, z);
}

/** An L: 2 wide and 2 high, with the 1 × 1 square at its top right missing; 1 deep. */
inline Solid lShape(int withoutFace = -1)
{
  return prism({{0, 0}, {2, 0}, {2, 1}, {1, 1}, {1, 2}, {0, 2}}, 1.0, withoutFace);
}

/** The design's part: 200 mm wide and 100 deep, in mm, with a pocket, a slot, steps of 0.1 and 1 mm, two bosses
 * (sharp, 1 mm fillet; 5 mm fillet, 1 mm chamfer) and a 1 mm sheet. The pressure test's prototype drew it. */
inline Solid designPart()
{
  std::vector<XZ> q = {{-100, 0}, {-100, 20}};
  auto to = [&](double x, double z) { q.push_back({x, z}); };
  auto arc = [&](double cx, double cz, double r, double a0, double a1, int n) {
    for (int i = 0; i <= n; i++) {
      const double t = (a0 + (a1 - a0) * i / n) * 3.14159265358979 / 180.0;
      to(cx + r * std::cos(t), cz + r * std::sin(t));
    }
  };
  to(-80, 20), to(-80, 2), to(-60, 2), to(-60, 20), to(-50, 20), to(-50, 5), to(-47, 5), to(-47, 20);
  to(-30, 20), to(-30, 20.1), to(-10, 20.1), to(-10, 21.1), to(10, 21.1);
  to(10, 35), arc(39, 34, 1, 90, 0, 4), to(40, 21.1);
  to(55, 21.1), arc(60, 30, 5, 180, 90, 6), to(84, 35), to(85, 34), to(85, 21.1);
  to(92, 21.1), to(92, 45), to(93, 45), to(93, 21.1), to(100, 21.1), to(100, 0);
  return prism(q, 100.0);
}

/** A cylinder of @p facets flat sides, radius @p r, along y, @p length long. */
inline Solid cylinder(int facets, double r, double length)
{
  std::vector<XZ> q;
  for (int i = 0; i < facets; i++) {
    const double t = 2.0 * 3.14159265358979 * i / facets;
    q.push_back({r * std::cos(t), r * std::sin(t)});
  }
  return prism(q, length);
}

/** An open sheet of @p n by @p n unit quads, bent a little so that its faces aren't one plane. */
inline Solid quadSheet(int n)
{
  Solid s;
  for (int y = 0; y <= n; y++) {
    for (int x = 0; x <= n; x++) {
      s.xyz.append(x);
      s.xyz.append(y);
      s.xyz.append(0.01 * x * x);
    }
  }
  const uint32_t w = uint32_t(n) + 1;
  for (uint32_t y = 0; y < uint32_t(n); y++) {
    for (uint32_t x = 0; x < uint32_t(n); x++) {
      const uint32_t v = y * w + x;
      for (uint32_t c : {v, v + 1, v + w + 1, v + w}) {
        s.loops.append(c);
      }
      s.sizes.append(4);
    }
  }
  return s;
}

} // namespace rtest::docsolids
