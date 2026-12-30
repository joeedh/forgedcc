/* The Bump node on the GPU (section 5 of docs/plans/2026-12-26-normal-and-height-maps.md) against slopes that are known:
 * the nodes it reads, a normal map of the same waves, images that streak or end, stacked relief, and odd inputs. */
#include "bump_bench.h"
#include "cases.h"

#include "../uv_layouts.h"

namespace {

/* Vector Math's Dot Product of @p from's output with @p k. */
NodeId dotWith(Bench &b, NodeId from, const char *out, const double3 &k)
{
  const NodeId n = b.add(renderkit::kShaderVectorMathNode);
  b.set(n, "operation", PropValue::ofEnum(5));
  b.literal(n, "b", PropValue::ofVec3(k[0], k[1], k[2]));
  b.link(from, out, n, "a");
  return n;
}

/* The slopes of a frame of each lie in @p at against @p exact. */
void judgeLies(Bench &b, std::initializer_list<size_t> at, const char *what, double limit,
               const std::function<double3(const Hit &)> &exact)
{
  for (size_t i : at) {
    b.placement = centred(lies()[i].m);
    Linear img;
    if (b.frame(0.0, &img)) {
      char text[128];
      snprintf(text, sizeof(text), "%s, %s", what, lies()[i].what);
      judge(against(b, img, exact), text, limit);
    }
  }
}

/* Every kind of node that gives a place, each with heights whose slope is known. */
void testHeights(Bench &b)
{
  if (!startImages(b, "relief_heights")) {
    return;
  }
  const NodeId bump = showBump(b, 1.0), geometry = b.add(renderkit::kShaderGeometryNode);
  const double3 k(0.3, -0.35, 0.25);
  b.link(dotWith(b, geometry, "objectPosition", k), "value", bump, "height");
  const auto ramp = [&](const Hit &h) { return onSurface(h, k); };
  judgeLies(b, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}, "Object Position", 0.01, ramp);
  b.literal(bump, "strength", PropValue::ofFloat(0.5));
  b.literal(bump, "distance", PropValue::ofFloat(-1.5));
  judgeLies(b, {7, 9}, "half of -1.5", 0.01, [&](const Hit &h) { return ramp(h) * -0.75; });
  b.literal(bump, "strength", PropValue::ofFloat(1.0));
  b.literal(bump, "distance", PropValue::ofFloat(1.0));
  b.link(dotWith(b, geometry, "position", k), "value", bump, "height");
  judgeLies(b, {0, 9, 10}, "Position", 0.01, [&](const Hit &h) { return k - h.normal * k.dot(h.normal); });

  /* Noise is too bent for pixels as large as these, so it is seen from closer. */
  const NodeId noise = b.add(renderkit::kShaderNoiseNode);
  b.literal(noise, "scale", PropValue::ofFloat(3.0));
  b.literal(noise, "detail", PropValue::ofFloat(1.0));
  b.literal(bump, "distance", PropValue::ofFloat(0.3));
  b.link(noise, "factor", bump, "height");
  b.viewHeight = 0.5;
  judgeLies(b, {0, 7, 9, 10}, "Noise", 0.03, [](const Hit &h) {
    double3 g(0.0, 0.0, 0.0);
    for (int axis = 0; axis < 3; axis++) {
      constexpr float kStep = 4e-3f;
      float f[2];
      for (int side = 0; side < 2; side++) {
        float p[3] = {float(h.object[0]), float(h.object[1]), float(h.object[2])};
        p[axis] += side == 0 ? kStep : -kStep;
        V3 color;
        nref::noiseTexture({p[0], p[1], p[2]}, 3.0f, 1.0f, 0.5f, &f[side], &color);
      }
      g[axis] = double(f[0] - f[1]) / (2.0 * kStep);
    }
    return onSurface(h, g) * 0.3;
  });
  b.viewHeight = 2.0;

  /* An image by UVs that lie askew, through a Color Ramp and Math. */
  const Waves waves = {{{2, 0, 0.2, 0.3}, {1, 2, 0.15, 1.9}}};
  writeHeights(b, "waves.png", 64, 64, [&](double u, double v) { return waves.at(u, v); });
  const double3 u(0.3, 0.2, 0.1), v(0.1, 0.45, -0.1);
  CHECK(uvtest::writeLayout(*uvtest::blockNamed(b.host, "box"), "Skewed", uvtest::byPosition([&](double x, double y, double z) {
    const double3 p(x, y, z);
    return uvtest::float2(float(u.dot(p)), float(0.2 + v.dot(p)));
  })));
  const NodeId uv = b.add(renderkit::kShaderUvMapNode), image = heightImage(b, "waves.png", "Waves");
  const NodeId colors = b.add(renderkit::kShaderColorRampNode), half = b.add(renderkit::kShaderMathNode);
  b.set(uv, "set", PropValue::ofString("Skewed"));
  b.set(image, "projection", PropValue::ofEnum(1));
  b.link(uv, "uv", image, "vector");
  b.link(image, "color", colors, "factor");
  b.link(colors, "color", half, "a");
  /* From closer too: pixels of several texels are read from a mipmap, which has smoothed the waves. */
  b.viewHeight = 0.6;
  b.set(half, "operation", PropValue::ofEnum(2));
  b.literal(half, "b", PropValue::ofFloat(0.5));
  b.link(half, "value", bump, "height");
  judgeLies(b, {0, 7, 9, 10}, "an image by UVs, through a ramp and Math", 0.05, [&](const Hit &h) {
    const double3 s = waves.slope(u.dot(h.object), 0.2 + v.dot(h.object));
    return onSurface(h, u * s[0] + v * s[1]) * (0.5 * 0.3);
  });

  /* Sides blended by a Normal that isn't the surface's: each side's slope by its share, and the shares stay. */
  const NodeId box = heightImage(b, "waves.png", "Sides"), rgb = b.add(renderkit::kShaderRgbNode);
  b.set(rgb, "color", PropValue::ofVec3(0.6, 0.3, 0.75));
  b.link(rgb, "color", box, "normal");
  b.set(box, "blend", PropValue::ofFloat(1.0));
  b.link(box, "color", bump, "height");
  b.literal(bump, "distance", PropValue::ofFloat(0.15));
  const V3 w = nref::boxWeights({0.6f, 0.3f, 0.75f}, 1.0f);
  judgeLies(b, {0, 9, 10}, "blended sides", 0.05, [&](const Hit &h) {
    const double3 p = h.object, x = waves.slope(p[1], p[2]), y = waves.slope(1.0 - p[0], p[2]), z = waves.slope(p[0], p[1]);
    return onSurface(h, double3(z[0] * w.z - y[0] * w.y, x[0] * w.x + z[1] * w.z, x[1] * w.x + y[1] * w.y)) * 0.15;
  });
}

/* The largest difference between the colors of two frames, over the pixels away from the box's edges. */
double apart(const Bench &b, const Linear &a, const Linear &c)
{
  double most = 0.0;
  int count = 0;
  for (uint32_t py = 0; py < kSize; py++) {
    for (uint32_t px = 0; px < kSize; px++) {
      const Hit h = placeOf(b, px, py);
      if (!h.ok || h.edge < 0.06) {
        continue;
      }
      count++;
      for (int k = 0; k < 3; k++) {
        const double d = std::fabs(double(a.at(px, py, k)) - double(c.at(px, py, k)));
        most = std::isfinite(d) ? std::max(most, d) : 1e30;
      }
    }
  }
  CHECK(count > 300);
  return most;
}

/* Waves as heights and as a normal map give the same normals, at two sizes of a pixel. On a face that slants across the
 * projection, like (1, 1, 1), the image is stretched: a normal map keeps its angles, and the bump gets gentler. */
void testSame(Bench &b)
{
  if (!startImages(b, "relief_waves")) {
    return;
  }
  constexpr int kTexels = 128;
  constexpr double kDistance = 0.12;
  const Waves waves = {{{2, 0, 0.2, 0.3}, {1, 3, 0.12, 1.9}, {-2, 2, 0.1, 4.0}}};
  writeHeights(b, "heights.png", kTexels, kTexels, [&](double u, double v) { return waves.at(u, v); });
  std::vector<uint8_t> px;
  for (int y = 0; y < kTexels; y++) {
    for (int x = 0; x < kTexels; x++) {
      const double3 s = waves.slope((x + 0.5) / kTexels, 1.0 - (y + 0.5) / kTexels) * kDistance;
      const double3 n = relief::unit(double3(-s[0], -s[1], 1.0));
      for (int c = 0; c < 3; c++) {
        px.push_back(uint8_t(std::lround((n[c] * 0.5 + 0.5) * 255.0)));
      }
    }
  }
  writePng(b, "normals.png", kTexels, kTexels, 3, px, false);
  const NodeId bump = b.add(renderkit::kShaderBumpNode), map = b.add(renderkit::kShaderNormalMapNode);
  const NodeId heights = heightImage(b, "heights.png", "Heights"), normals = heightImage(b, "normals.png", "Normals");
  b.literal(bump, "distance", PropValue::ofFloat(kDistance));
  b.placed = true;
  b.link(heights, "color", bump, "height");
  b.link(normals, "color", map, "color");
  /* The emission is linked to the one or to the other. */
  const NodeId asBump = showNormal(b, bump, "normal"), asMap = showNormal(b, map, "normal");
  const auto both = [&](const char *what) {
    Linear one, other;
    b.link(asBump, "vector", b.principled, "emission");
    const bool ok = b.frame(0.0, &one);
    b.link(asMap, "vector", b.principled, "emission");
    if (!ok || !b.frame(0.0, &other)) {
      return;
    }
    const double d = apart(b, one, other);
    printf("%s: the normals differ by up to %.4f\n", what, 2.0 * d);
    CHECK(2.0 * d < 0.03);
  };
  for (double height : {0.7, 0.35}) {
    b.viewHeight = height; /* as a picture of 48 pixels, and one of 96 */
    for (size_t i : {size_t(0), size_t(3), size_t(7), size_t(9)}) {
      b.placement = centred(lies()[i].m);
      char what[80];
      snprintf(what, sizeof(what), "%s, %.2f high", lies()[i].what, height);
      both(what);
    }
  }
  /* The projection is the world's, and the box's top faces (1, 1, 1): u and v grow by √(2/3) of a unit along it. */
  b.viewHeight = 1.0;
  const NodeId geometry = b.add(renderkit::kShaderGeometryNode);
  for (NodeId image : {heights, normals}) {
    b.link(geometry, "position", image, "vector");
    b.link(geometry, "normal", image, "normal");
  }
  b.literal(bump, "distance", PropValue::ofFloat(kDistance / std::sqrt(2.0 / 3.0)));
  b.placement = Mat4d::rotation(double3(-1, 1, 0) / std::sqrt(2.0), std::acos(1.0 / std::sqrt(3.0))) *
                Mat4d::translation(double3(-1, -1, -2));
  const Hit h = placeOf(b, kSize / 2, kSize / 2);
  printf("slanted to (%.3f, %.3f, %.3f)\n", h.normal[0], h.normal[1], h.normal[2]);
  CHECK(h.ok && h.normal[0] > 0.57 && h.normal[1] > 0.57 && h.normal[2] > 0.57);
  both("a face to (1, 1, 1)");
}

/* An image that is the same along the surface asks for no step, so a noise beside it stays sharp; one that streaks has
 * its slope the other way only; and outside a Clip image, or along its edge, nothing rises. */
void testStreaks(Bench &b)
{
  if (!startImages(b, "relief_streaks")) {
    return;
  }
  const Waves waves = {{{2, 0, 0.2, 0.3}, {1, 2, 0.15, 1.9}}};
  writeHeights(b, "waves.png", 64, 64, [&](double u, double v) { return waves.at(u, v); });
  writeHeights(b, "white.png", 4, 4, [](double, double) { return 1.0; });
  CHECK(uvtest::writeLayout(*uvtest::blockNamed(b.host, "box"), "Same",
                            uvtest::byPosition([](double, double, double) { return uvtest::float2(0.3f, 0.6f); })));
  const NodeId bump = showBump(b, 0.3), image = heightImage(b, "waves.png", "Waves");
  const NodeId noise = b.add(renderkit::kShaderNoiseNode), sum = b.add(renderkit::kShaderMathNode), uv = b.add(renderkit::kShaderUvMapNode);
  b.set(uv, "set", PropValue::ofString("Same"));
  b.set(image, "projection", PropValue::ofEnum(1));
  b.link(uv, "uv", image, "vector");
  b.set(sum, "operation", PropValue::ofEnum(0));
  b.link(noise, "factor", sum, "a");
  b.link(image, "color", sum, "b");
  b.placement = centred(lies()[9].m);
  b.viewHeight = 0.5;
  Linear alone, beside;
  b.link(noise, "factor", bump, "height");
  bool ok = b.frame(0.0, &alone);
  b.link(sum, "value", bump, "height");
  ok = ok && b.frame(0.0, &beside);
  if (ok) {
    const double d = apart(b, alone, beside);
    printf("a noise beside an image without a place: differs by %.4f\n", d);
    CHECK(d < 0.01);
  }

  /* Object Position's x and y as the place: on the box's x and y sides one of them doesn't change. */
  const NodeId geometry = b.add(renderkit::kShaderGeometryNode);
  b.link(geometry, "objectPosition", image, "vector");
  b.link(image, "color", bump, "height");
  b.literal(bump, "distance", PropValue::ofFloat(0.15));
  judgeLies(b, {2, 4, 10}, "an image that streaks", 0.05, [&](const Hit &h) {
    return onSurface(h, waves.slope(h.object[0], h.object[1])) * 0.15;
  });

  /* Clip, on the box's sides from 0 to 2, of an image from 0 to 1: its corner is about the middle of the picture. */
  b.set(image, "projection", PropValue::ofEnum(0));
  b.set(image, "extension", PropValue::ofEnum(2));
  for (const char *name : {"White", "Waves"}) {
    const bool white = strcmp(name, "White") == 0;
    setImage(b, image, white ? openImage(b, "white.png", "White", "data") : b.named(renderkit::kImageType, "Waves"));
    for (size_t i : {size_t(0), size_t(3), size_t(9)}) {
      b.placement = i == 9 ? lies()[i].m * Mat4d::translation(double3(-1, -1, -2)) : centred(lies()[i].m);
      Linear img;
      if (!b.frame(0.0, &img)) {
        return;
      }
      double ridge = 0.0, typical = 0.0, off = 0.0;
      int in = 0, out = 0;
      for (uint32_t py = 0; py < kSize; py++) {
        for (uint32_t px = 0; px < kSize; px++) {
          const Hit h = placeOf(b, px, py);
          if (!h.ok || h.edge < 0.06) {
            continue;
          }
          /* The two coordinates that the side's image lies along, and how far inside it the place is. */
          const int skip = h.objectNormal[0] != 0.0 ? 0 : (h.objectNormal[1] != 0.0 ? 1 : 2), u = skip == 0 ? 1 : 0, v = skip == 2 ? 1 : 2;
          const double inside = std::min(std::min(h.object[u], 1.0 - h.object[u]), std::min(h.object[v], 1.0 - h.object[v]));
          const double3 s = slopeOf(h.normal, normalAt(img, px, py));
          const double steep = std::sqrt(s.dot(s));
          if (white || inside < -0.03) {
            ridge = std::isfinite(steep) ? std::max(ridge, steep) : 1e30;
            out++;
          }
          else if (inside > 0.03) {
            const bool turned = h.objectNormal[skip] * (skip == 1 ? -1.0 : 1.0) < 0.0;
            const double3 g = waves.slope(turned ? 1.0 - h.object[u] : h.object[u], h.object[v]);
            double3 all(0.0, 0.0, 0.0);
            all[u] = turned ? -g[0] : g[0];
            all[v] = g[1];
            const double3 want = onSurface(h, all) * 0.15, d = s - want;
            typical += want.dot(want);
            off += d.dot(d);
            in++;
          }
        }
      }
      printf("Clip, %s, %s: %d pixels without relief, the largest slope %.4f; %d inside, off by %.1f%%\n", name, lies()[i].what, out,
             ridge, in, in > 0 ? std::sqrt(off / typical) * 100 : 0.0);
      CHECK(out > 300 && ridge < 5e-3);
      CHECK(white || (in > 100 && off < 0.05 * 0.05 * typical));
    }
  }
}

} // namespace

int runBumpCase(const char *which, bool hardware)
{
  struct Case {
    const char *name;
    void (*fn)(Bench &);
  };
  const Case cases[] = {{"heights", testHeights}, {"waves", testSame}, {"streaks", testStreaks}};
  for (const Case &c : cases) {
    if (strcmp(c.name, which) == 0) {
      failures = 0;
      const std::unique_ptr<Bench> b = std::make_unique<Bench>();
      if (b->start(hardware)) {
        c.fn(*b);
      }
      return failures;
    }
  }
  return -1;
}
