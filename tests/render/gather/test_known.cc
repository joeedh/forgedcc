#include "gather_cases.h"

#include "forgedcc/render/gather/paths.h"

#include <algorithm>

namespace forgedcc::render::gather {

namespace {

/** The errors of each point's light against one value. */
Errors against(const Gathered &g, double exact)
{
  Errors errors;
  for (int i = 0; i < int(g.points.size()); i++) {
    if (g.points[i].triangle >= 0) {
      errors.add(std::fabs(lightAt(g, i) / exact - 1.0));
    }
  }
  errors.sort();
  return errors;
}

} // namespace

/* The inside of a box that glows with 1 and reflects a: every point gets pi / (1 - a). */
void testBox()
{
  const struct {
    float share;
    double median, most, worst;
  } boxes[] = {{0.0f, 0.02, 0.05, 0.1}, {0.5f, 0.02, 0.05, 0.1}, {0.8f, 0.02, 0.05, 0.1}};
  for (const auto &b : boxes) {
    const Gathered g = gathered(glowingBox(b.share), 512, 512);
    CHECK(g.counts.points == int64_t(g.points.size()));
    const double exact = kPi / (1.0 - double(b.share));
    const Errors errors = against(g, exact);
    double mean = 0.0;
    for (int i = 0; i < int(g.points.size()); i++) {
      mean += lightAt(g, i) / exact / double(g.points.size());
    }
    printf("reflecting %.1f, ", double(b.share));
    within("median", errors.at(0.5), b.median);
    within("  95% below", errors.at(0.95), b.most);
    within("  worst", errors.at(1.0), b.worst);
    within("  mean", std::fabs(mean - 1.0), 0.005);
  }
}

/* An open plane under an even sky gets all of its light, and nothing is random about it. */
void testPlane()
{
  Maker m;
  m.sheet({-50.0, -50.0, 0.0}, {50.0, 50.0, 0.0}, true, kGrey);
  m.sky();
  m.look({0.0, 0.0, 2.0}, {1.0, 0.6, 0.0}, 0.8);
  const RenderWorld world = m.done();
  const Gathered g = gathered(world, 256, 256);
  const float3 sky = world.lights.environment.color;
  double worst = 0.0;
  for (int i = 0; i < int(g.points.size()); i++) {
    CHECK(g.points[i].triangle >= 0);
    for (int c = 0; c < 3; c++) {
      worst = std::fmax(worst, std::fabs(g.light[i][c] / (kPi * double(sky[c])) - 1.0));
    }
    worst = std::fmax(worst, std::fabs(double(g.light[i][3]) - 1.0));
    if (failures > 0) {
      break;
    }
  }
  within("worst, of light and share", worst, 1e-6);
}

namespace {

/* The irradiance at the origin, facing up, from a lamp that nothing hides: by summing over its surface, or over the
 * directions that meet it. Written apart from lights.cc. */
double summed(const PointLight &l)
{
  constexpr int kSteps = 1500;
  double sum = 0.0;
  if (l.shape == LightShape::Rectangle || l.shape == LightShape::Disc) {
    const double3 right = wide(l.right), up = wide(l.up), bright = right.cross(up) * -1.0;
    const double part = 4.0 / (double(kSteps) * kSteps);
    for (int i = 0; i < kSteps; i++) {
      for (int j = 0; j < kSteps; j++) {
        const double a = 2.0 * (i + 0.5) / kSteps - 1.0, b = 2.0 * (j + 0.5) / kSteps - 1.0;
        if (l.shape == LightShape::Disc && a * a + b * b > 1.0) {
          continue;
        }
        const double3 q = l.position + right * a + up * b;
        const double r = q.length();
        /* `bright` is as long as the area of a unit of (a, b). */
        sum += std::fmax(0.0, q[2] / r) * std::fmax(0.0, -q.dot(bright) / r) / (r * r) * part;
      }
    }
  }
  else {
    /* A sphere: the cone around it, by rings of equal solid angle. */
    const double distance = l.position.length();
    const double high = 1.0 - std::sqrt(1.0 - std::pow(double(l.radius) / distance, 2.0));
    const double3 ahead = l.position * (1.0 / distance);
    double3 s = ahead.cross(std::fabs(ahead[0]) < 0.5 ? double3(1.0, 0.0, 0.0) : double3(0.0, 1.0, 0.0));
    s.normalize();
    const double3 t = ahead.cross(s);
    for (int i = 0; i < kSteps; i++) {
      const double z = 1.0 - high * (i + 0.5) / kSteps, side = std::sqrt(1.0 - z * z);
      for (int j = 0; j < kSteps; j++) {
        const double turn = 2.0 * kPi * (j + 0.5) / kSteps;
        const double3 dir = ahead * z + s * (side * std::cos(turn)) + t * (side * std::sin(turn));
        sum += std::fmax(0.0, dir[2]) * 2.0 * kPi * high / (double(kSteps) * kSteps);
      }
    }
  }
  if (l.spotAngle > 0.0f) {
    const double cosine = -l.position.dot(wide(l.direction)) / l.position.length();
    const double outer = std::cos(0.5 * l.spotAngle), inner = std::cos(0.5 * l.spotAngle * (1.0 - l.spotBlend));
    const double x = std::clamp((cosine - outer) / (inner - outer), 0.0, 1.0);
    sum *= x * x * (3.0 - 2.0 * x);
  }
  return sum * double(l.intensity);
}

/* What paths bring to the origin on average, in a world with nothing to meet there. */
double byPaths(const RenderWorld &world, bool aimed, bool oneLamp, int paths)
{
  const Traced traced(world);
  const Scene &scene = traced.scene();
  GatherSettings s;
  s.oneLamp = oneLamp;
  double sum = 0.0;
  int64_t rays = 0;
  for (int i = 0; i < paths; i++) {
    double x, y;
    evenPoint(i, 0.3, 0.7, &x, &y);
    Random random(uint64_t(i) + 77);
    sum += meanOf(pathLight(scene, s, PathStart::Hit, aimed, scene.centre() * -1.0, double3(0.0, 0.0, 1.0), x, y, random,
                            &rays));
  }
  return sum / paths;
}

PointLight whiteLight(LightShape shape, const double3 &place, float intensity)
{
  PointLight l;
  l.shape = shape;
  l.position = place;
  l.intensity = intensity;
  return l;
}

} // namespace

/* Each shape of light: aimed at, and found by chance alone, against its integral. Then all of them with one picked. */
void testLamps()
{
  struct Named {
    const char *name;
    PointLight light;
  };
  Vector<Named> lights;
  PointLight l = whiteLight(LightShape::Rectangle, {0.5, 0.3, 1.2}, 2.0f);
  lights.append({"a panel overhead", l});
  l = whiteLight(LightShape::Rectangle, {0.8, 0.0, 0.1}, 3.0f);
  l.right = float3(0.0f, 0.6f, 0.0f);
  l.up = float3(0.1f, 0.0f, 0.4f);
  lights.append({"a panel half below the horizon", l});
  l = whiteLight(LightShape::Rectangle, {0.0, 0.0, 0.02}, 1.0f);
  lights.append({"a panel 2 cm away", l});
  l = whiteLight(LightShape::Disc, {-0.4, 0.5, 0.9}, 2.5f);
  l.up = float3(0.0f, 0.3f, 0.1f);
  lights.append({"a disc", l});
  l = whiteLight(LightShape::Sphere, {0.6, -0.7, 0.8}, 4.0f);
  l.radius = 0.25f;
  lights.append({"a sphere", l});
  l.position = double3(0.8, 0.0, 0.1);
  lights.append({"a sphere on the horizon", l});
  l = whiteLight(LightShape::Sphere, {0.3, 0.4, 1.5}, 6.0f);
  l.radius = 0.2f;
  l.spotAngle = 0.9f;
  l.spotBlend = 0.8f;
  lights.append({"a sphere with a cone", l});
  RenderWorld all;
  double whole = 0.0;
  for (int i = -1; i <= int(lights.size()); i++) {
    Maker m;
    /* Something to hit, out of the way: every path that meets it ends in the dark. */
    m.slab({-9.0, -9.0, -9.0}, {-8.0, -8.0, -8.0}, float3(0.0f, 0.0f, 0.0f));
    if (i < 0) {
      /* A spot without a size: its intensity over the squared distance, times both factors. */
      PointLight spot = whiteLight(LightShape::Point, {0.0, 0.3, 0.4}, 1.0f);
      spot.spotAngle = 1.6f;
      spot.spotBlend = 1.0f;
      m.world.lights.points.append(spot);
      const double x = (0.8 - std::cos(0.8)) / (1.0 - std::cos(0.8)), share = x * x * (3.0 - 2.0 * x);
      within("a spot without a size", std::fabs(byPaths(m.done(), true, true, 4) / (0.8 / 0.25 * share) - 1.0), 1e-6);
      continue;
    }
    if (i < int(lights.size())) {
      const double exact = summed(lights[i].light);
      whole += exact;
      m.world.lights.points.append(lights[i].light);
      const RenderWorld world = m.done();
      printf("%s, ", lights[i].name);
      within("aimed at", std::fabs(byPaths(world, true, true, 100000) / exact - 1.0), 0.005);
      within("  found by chance", std::fabs(byPaths(world, false, true, 400000) / exact - 1.0), 0.01);
      continue;
    }
    for (const Named &n : lights) {
      m.world.lights.points.append(n.light);
    }
    const RenderWorld world = m.done();
    within("all of them, one picked", std::fabs(byPaths(world, true, true, 400000) / whole - 1.0), 0.005);
    within("all of them, each aimed at", std::fabs(byPaths(world, true, false, 100000) / whole - 1.0), 0.005);
  }
}

namespace {

/* A dim sky with a bright spot 5 degrees wide, as a sun is in a picture, and a colored horizon. */
Environment sunnyPicture()
{
  Environment e;
  e.kind = EnvironmentKind::Image;
  e.width = 256;
  e.height = 128;
  e.intensity = 0.5f;
  for (uint32_t r = 0; r < e.height; r++) {
    for (uint32_t c = 0; c < e.width; c++) {
      const bool spot = r >= 40 && r < 44 && c >= 100 && c < 104;
      const float dim = 0.4f + 0.3f * float(r) / float(e.height);
      e.image.append(spot ? 900.0f : dim);
      e.image.append(spot ? 850.0f : dim);
      e.image.append(spot ? 700.0f : dim * 1.5f);
    }
  }
  return e;
}

/* What each texel gives a surface that faces up: its radiance times the integral of the cosine over it. */
template <class Fn> void eachTexel(const Environment &e, Fn fn)
{
  for (uint32_t r = 0; r < e.height / 2; r++) {
    const double top = std::cos(kPi * r / e.height), bottom = std::cos(kPi * (r + 1) / e.height);
    const double weight = kPi / e.width * (top * top - bottom * bottom);
    const double z = std::sqrt(0.5 * (top * top + bottom * bottom)), flat = std::sqrt(1.0 - z * z);
    for (uint32_t c = 0; c < e.width; c++) {
      const double turn = 2.0 * kPi * ((c + 0.5) / e.width - 0.5);
      const float *t = e.image.data() + (size_t(r) * e.width + c) * 3;
      fn(double3(flat * std::cos(turn), flat * std::sin(turn), z),
         double3(t[0], t[1], t[2]) * (weight * double(e.intensity)));
    }
  }
}

} // namespace

/* An environment picture: the chances, an open plane, and a plane behind a wall. */
void testPicture()
{
  const Environment e = sunnyPicture();
  EnvironmentPoints points;
  points.build(e);
  CHECK(!points.dark());
  /* The chances add up to 1 over the sphere, and picking by them gives the light's integral. */
  double all = 0.0, integral = 0.0, picked = 0.0;
  for (uint32_t r = 0; r < e.height; r++) {
    const double top = std::cos(kPi * r / e.height), bottom = std::cos(kPi * (r + 1) / e.height);
    for (uint32_t c = 0; c < e.width; c++) {
      const double z = 0.5 * (top + bottom), flat = std::sqrt(1.0 - z * z);
      const double turn = 2.0 * kPi * ((c + 0.5) / e.width - 0.5);
      const double3 toward(flat * std::cos(turn), flat * std::sin(turn), z);
      const double angle = 2.0 * kPi / e.width * (top - bottom);
      all += points.chance(toward) * angle;
      integral += points.light(toward)[0] * angle;
    }
  }
  constexpr int kPicks = 200000;
  for (int i = 0; i < kPicks; i++) {
    double x, y;
    evenPoint(i, 0.0, 0.0, &x, &y);
    const double3 toward = points.pick(x, y);
    picked += points.light(toward)[0] / points.chance(toward) / kPicks;
  }
  within("the chances' sum", std::fabs(all - 1.0), 1e-6);
  within("light by picked directions", std::fabs(picked / integral - 1.0), 1e-3);
  Environment black = e;
  for (float &v : black.image) {
    v = 0.0f;
  }
  points.build(black);
  CHECK(points.dark() && points.chance(double3(0.0, 0.0, 1.0)) == 0.0);

  double3 open(0.0, 0.0, 0.0);
  eachTexel(e, [&](const double3 &, const double3 &light) { open += light; });
  for (const bool wall : {false, true}) {
    Maker m;
    m.sheet({-20.0, -20.0, 0.0}, {20.0, 20.0, 0.0}, true, float3(0.0f, 0.0f, 0.0f));
    if (wall) {
      m.slab({-3.0, -3.0, -0.1}, {3.0, -2.8, 2.0}, float3(0.0f, 0.0f, 0.0f));
    }
    m.world.lights.environment = e;
    m.lookDown({0.0, 0.0, 9.0}, 8.0);
    const RenderWorld world = m.done();
    const Traced traced(world);
    const Scene &scene = traced.scene();
    /* Fine enough that the blur of the shadow's edge stays small. */
    const Gathered g = gathered(world, 512, 512);
    Errors light, share;
    for (int i = 0; i < int(g.points.size()); i += 29) {
      const GatherPoint &p = g.points[i];
      if (p.triangle < 0 || (p.position + g.centre)[2] > 0.01) {
        continue;
      }
      double3 arrives = open;
      if (wall) {
        const double3 from = p.position + wide(p.flat) * scene.offset();
        arrives = double3(0.0, 0.0, 0.0);
        eachTexel(e, [&](const double3 &toward, const double3 &one) {
          arrives += scene.open(from, toward) ? one : double3(0.0, 0.0, 0.0);
        });
      }
      light.add(std::fabs(lightAt(g, i) - meanOf(arrives)) / meanOf(open));
      share.add(std::fabs(double(g.light[i][3]) - meanOf(arrives) / meanOf(open)));
    }
    light.sort();
    share.sort();
    printf("%s, of the open sky's light: ", wall ? "beside a wall" : "an open plane");
    within("light, median", light.at(0.5), 0.02);
    within("  light, 95% below", light.at(0.95), 0.05);
    within("  share, median", share.at(0.5), wall ? 0.02 : 1e-6);
    within("  share, 95% below", share.at(0.95), wall ? 0.05 : 1e-6);
  }

  /* A black picture gives no light, but its share is still that of the open sky. */
  Maker m;
  m.sheet({-20.0, -20.0, 0.0}, {20.0, 20.0, 0.0}, true, kGrey);
  m.world.lights.environment = black;
  m.lookDown({0.0, 0.0, 9.0}, 8.0);
  const Gathered g = gathered(m.done(), 64, 64);
  CHECK(lightAt(g, 0) == 0.0 && g.light[0][3] == 1.0f);
}

/* Emission is multiplied by the exposure, as the GPU does; lights come with it already. */
void testExposure()
{
  RenderWorld world = glowingBox(0.5f);
  const uint64_t right = gathered(world, 128, 128).hash();
  world.shading.exposure = 4.0f;
  world.objects[0].material.emission = float3(0.25f, 0.25f, 0.25f);
  CHECK(gathered(world, 128, 128).hash() == right);
  RenderWorld lamp = emptyRoom(RoomLight::Lamp);
  const uint64_t before = gathered(lamp, 128, 128).hash();
  lamp.shading.exposure = 4.0f;
  CHECK(gathered(lamp, 128, 128).hash() == before);
}

} // namespace forgedcc::render::gather
