/* Shadows from the environment against rays in C++ (see
 * docs/renderer/shadows.md).
 *
 * What a pixel's diffuse light from the environment is, as an irradiance: the picture with the setting on less the one
 * with it off, over the surface's color, plus the irradiance of the harmonics, worked out in C++. The reference sums
 * the picture's texels, each blocked or not by a ray through the scene's boxes, at several places in the pixel. An error
 * is a share of the irradiance on the open floor.
 * - sky_even: a block on a floor under an even sky, at 16, 64 and 256 samples.
 * - sky_gradient: the same under a sky that is bright at the horizon and around the sun, and dim below.
 * - sky_spot: the same under a sky with one bright texel, against rays, and against a sun from there.
 * - sky_open: a floor with nothing on it stays as it is, under the same skies. */
#include "test_sky.h"

#include "harness.h"
#include "scene.h"

#include "forgedcc/render/environment.h"
#include "forgedcc/render/testing/meshes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace rtest {

using namespace forgedcc::render;

namespace sky {

namespace {

constexpr double kPi = 3.14159265358979323846;

double3 texelDirection(double u, double v)
{
  const double turn = 2.0 * kPi * (u - 0.5), z = std::cos(kPi * v), flat = std::sqrt(std::fmax(0.0, 1.0 - z * z));
  return double3(flat * std::cos(turn), flat * std::sin(turn), z);
}

} // namespace

Environment picture(uint32_t width, const std::function<float3(const double3 &)> &radiance)
{
  Environment e;
  e.kind = EnvironmentKind::Image;
  e.width = width;
  e.height = width / 2;
  e.image.resize(size_t(e.width) * e.height * 3);
  for (uint32_t i = 0; i < e.width * e.height; i++) {
    const float3 c = radiance(texelDirection((i % e.width + 0.5) / e.width, (i / e.width + 0.5) / e.height));
    for (int k = 0; k < 3; k++) {
      e.image[int(i * 3 + k)] = c[k];
    }
  }
  return e;
}

Environment even(float radiance)
{
  Environment e;
  e.color = float3(radiance, radiance, radiance);
  return e;
}

Environment gradient()
{
  const double3 sun = double3(0.5, -0.4, 0.6) / std::sqrt(0.77);
  return picture(128, [&](const double3 &d) {
    const double up = std::fmax(d[2], 0.0), near = std::exp(-6.0 * (1.0 - d.dot(sun)));
    const double base = d[2] > 0.0 ? 1.0 + 2.0 * std::pow(1.0 - up, 4.0) + 4.0 * near : 0.25;
    return float3(float(base), float(0.9 * base), float(0.8 * base + 0.3 * up));
  });
}

Environment spot(double3 *toward, double *irradiance)
{
  constexpr uint32_t kWidth = 256, kHeight = kWidth / 2;
  const uint32_t column = 150, row = 28; /* 31° to one side, 40° from straight up */
  Environment e = picture(kWidth, [](const double3 &) { return float3(0.0f, 0.0f, 0.0f); });
  for (int k = 0; k < 3; k++) {
    e.image[int((row * kWidth + column) * 3 + k)] = 5000.0f;
  }
  *toward = texelDirection((column + 0.5) / kWidth, (row + 0.5) / kHeight);
  *irradiance = 5000.0 * 2.0 * kPi / kWidth * (std::cos(kPi * row / kHeight) - std::cos(kPi * (row + 1) / kHeight));
  return e;
}

void Blocks::floor(float half)
{
  world.meshes.append(testing::makePlane(1, half, half));
  world.objects.append(object(1, 1, Mat4d(), float3(kColor, kColor, kColor), 0.0f, 1.0f));
  floorHalf = half;
}

void Blocks::box(const double3 &centre, const double3 &half)
{
  const uint32_t id = uint32_t(world.objects.size()) + 10; /* not scene.h's kSphere */
  world.meshes.append(testing::makeBox(id, float3(float(half[0]), float(half[1]), float(half[2]))));
  world.objects.append(object(id, id, Mat4d::translation(centre), float3(kColor, kColor, kColor), 0.0f, 1.0f));
  lows.push_back(centre - half);
  highs.push_back(centre + half);
}

void Blocks::look(const double3 &eye, const double3 &target, double height)
{
  world.camera.projection = Projection::Orthographic;
  world.camera.orthoHeight = height;
  world.camera.world = lookAt(eye, target, double3(0, 0, 1));
  world.camera.nearClip = 1.0;
  world.camera.farClip = 60.0;
}

/* The nearest thing along the ray: 0 the floor's top, 1 and on a box, -1 nothing; and the normal there. */
int Blocks::hit(const double3 &from, const double3 &d, double *t, double3 *normal) const
{
  int what = -1;
  *t = 1e30;
  if (floorHalf > 0.0f && d[2] != 0.0) {
    const double at = -from[2] / d[2];
    const double3 p = from + d * at;
    if (at > 1e-7 && std::fabs(p[0]) < floorHalf && std::fabs(p[1]) < floorHalf) {
      *t = at;
      *normal = double3(0, 0, 1);
      what = 0;
    }
  }
  for (size_t i = 0; i < lows.size(); i++) {
    double in = 1e-7, out = *t;
    int axis = -1;
    for (int k = 0; k < 3 && in < out; k++) {
      const double inverse = 1.0 / (d[k] == 0.0 ? 1e-300 : d[k]);
      const double a = (lows[i][k] - from[k]) * inverse, b = (highs[i][k] - from[k]) * inverse;
      if (std::fmin(a, b) > in) {
        in = std::fmin(a, b);
        axis = k;
      }
      out = std::fmin(out, std::fmax(a, b));
    }
    if (in < out - 1e-9) {
      *t = in;
      *normal = double3(0, 0, 0);
      (*normal)[axis < 0 ? 0 : axis] = axis < 0 || d[axis] > 0.0 ? -1.0 : 1.0;
      what = int(i) + 1;
    }
  }
  return what;
}

SkyRays::SkyRays(const Environment &e, int parts) : intensity(e.intensity), pieces(parts * parts)
{
  const bool image = e.kind == EnvironmentKind::Image;
  const uint32_t width = image ? e.width : 128, height = image ? e.height : 64;
  for (uint32_t r = 0; r < height; r++) {
    const double angle = 2.0 * kPi / width * (std::cos(kPi * r / height) - std::cos(kPi * (r + 1) / height));
    for (uint32_t c = 0; c < width; c++) {
      const double L = image ? e.image[int((r * width + c) * 3)] : e.color[0];
      if (L <= 0.0) {
        continue;
      }
      for (int k = 0; k < pieces; k++) {
        rays.push_back({texelDirection((c + (k % parts + 0.5) / parts) / width, (r + (k / parts + 0.5) / parts) / height),
                        L * angle});
      }
    }
  }
}

double Blocks::light(const SkyRays &sky, const double3 &p, const double3 &n, bool open) const
{
  double sum = 0.0;
  for (const SkyRays::Ray &ray : sky.rays) {
    const double cosine = ray.direction.dot(n);
    double t;
    double3 ignored;
    if (cosine > 0.0 && (open || hit(p, ray.direction, &t, &ignored) < 0)) {
      sum += ray.light * cosine / sky.pieces;
    }
  }
  return sum * sky.intensity;
}

FrameSettings settings(uint32_t samples, bool on)
{
  FrameSettings s;
  s.width = s.height = kImage;
  s.samples = 1;
  s.accumulate = samples;
  s.toneMap = ToneMap::Plain;
  s.outputs.hdr = true;
  s.environmentShadows = on;
  /* For the experiments only: another map. */
  if (const char *size = getenv("FORGEDCC_SKY_MAP"); size != nullptr) {
    s.environmentShadowSize = uint32_t(atoi(size));
  }
  return s;
}

bool draw(Renderer &r, const RenderWorld &w, const FrameSettings &s, FrameOutputs *out, const char *label)
{
  RenderCache cache(r.device());
  if (!checkOk(r.render(cache, w, s, out), "rendering")) {
    return false;
  }
  if (const char *dir = getenv("FORGEDCC_TEST_OUT"); dir != nullptr && label != nullptr) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", dir, label);
    writePpm(path, out->display);
  }
  return true;
}

double radianceAt(const FrameOutputs &out, uint32_t x, uint32_t y, int c)
{
  if (out.hdr.bytesPerTexel == 8) {
    return halfAt(out.hdr, x, y, c) * out.hdrScale;
  }
  float v;
  memcpy(&v, out.hdr.data.data() + (size_t(y) * out.hdr.width + x) * 16 + c * 4, 4);
  return double(v) * out.hdrScale;
}

namespace {

/* A block of 1 on a floor, filling most of the picture. */
Blocks blockOnFloor(const Environment &e)
{
  /* For the experiments only: another floor, which the maps cover whole. */
  const char *wide = getenv("FORGEDCC_SKY_FLOOR");
  const float half = wide != nullptr ? float(atof(wide)) : 4.0f;
  Blocks b;
  b.floor(half);
  b.box(double3(0, 0, 0.5), double3(0.5, 0.5, 0.5));
  b.world.lights.sun.intensity = 0.0f;
  b.world.lights.environment = e;
  b.look(double3(7, -9, 8), double3(0, 0, 0.3), 4.5);
  return b;
}

struct Errors {
  double sum = 0.0, worst = 0.0, mean = 0.0;
  int points = 0;
  void add(double e)
  {
    sum += e * e;
    mean += e;
    worst = std::fmax(worst, std::fabs(e));
    points++;
  }
  double rms() const
  {
    return points > 0 ? std::sqrt(sum / points) : 0.0;
  }
};

/* The points of a picture that the reference is worked out at, once for all the sample counts. */
struct Reference {
  struct Point {
    uint32_t x, y;
    int what;
    double3 normal;
    double light, open;
  };
  std::vector<Point> points;
  double up = 0.0; /* the open floor's irradiance */
};

/* At every @p step-th pixel, at @p places² places in it, each texel in @p parts² pieces. */
Reference trace(const Blocks &b, const Environment &e, uint32_t step, int parts, int places)
{
  Reference out;
  const SkyRays sky(e, parts);
  out.up = b.light(sky, double3(0, 0, 0), double3(0, 0, 1), true);
  auto at = [&](double x, double y, double3 *p, double3 *n) {
    const Ray ray = pixelRay(b.world.camera, kImage, kImage, x, y);
    double t;
    const int what = b.hit(ray.origin, ray.direction, &t, n);
    *p = ray.origin + ray.direction * t;
    return what;
  };
  for (uint32_t y = step / 2; y < kImage; y += step) {
    for (uint32_t x = step / 2; x < kImage; x += step) {
      double3 p, n, q, m;
      const int what = at(x + 0.5, y + 0.5, &p, &n);
      bool inside = what >= 0;
      for (int k = 0; k < 4 && inside; k++) {
        inside = at(x + 0.5 + (k % 2 ? 1.5 : -1.5), y + 0.5 + (k / 2 ? 1.5 : -1.5), &q, &m) == what && m.dot(n) > 0.99;
      }
      if (!inside) {
        continue;
      }
      double light = 0.0;
      for (int k = 0; k < places * places; k++) {
        at(x + (k % places + 0.5) / places, y + (k / places + 0.5) / places, &q, &m);
        light += b.light(sky, q + n * 1e-6, n, false) / (places * places);
      }
      out.points.push_back({x, y, what, n, light, b.light(sky, p, n, true)});
    }
  }
  return out;
}

/* The environment's harmonics, from the renderer's CPU half, which its own tests compare with integration. */
IrradianceSh harmonics(const Environment &e)
{
  PreparedEnvironment prepared;
  checkOk(prepareEnvironment(e, 4096, &prepared), "the harmonics");
  return prepared.sh;
}

/* A pixel's irradiance from the environment with the setting on. */
double irradianceAt(const FrameOutputs &on, const FrameOutputs &off, const IrradianceSh &sh, const Reference::Point &p)
{
  return (radianceAt(on, p.x, p.y, 0) - radianceAt(off, p.x, p.y, 0)) * kPi / kColor + sh.irradiance(p.normal)[0];
}

/* Errors of a block's picture at @p samples: the floor's, the block's, and either without the harmonics' own error. The
 * pictures with the setting and without it are left in @p on and @p off; without it more samples only smooth the edges. */
bool measure(Renderer &r, const Blocks &b, const Reference &ref, uint32_t samples, const char *label, Errors e[3],
             FrameOutputs &on, FrameOutputs &off)
{
  if (!draw(r, b.world, settings(samples, true), &on, label) || !draw(r, b.world, settings(std::min(samples, 16u), false), &off)) {
    return false;
  }
  const IrradianceSh sh = harmonics(b.world.lights.environment);
  for (const Reference::Point &p : ref.points) {
    const double got = irradianceAt(on, off, sh, p);
    e[p.what == 0 ? 0 : 1].add((got - p.light) / ref.up);
    e[2].add((got - p.light - (sh.irradiance(p.normal)[0] - p.open)) / ref.up);
  }
  return true;
}

void testBlock(Renderer &r, const char *name, const Environment &e, const double limits[3], int rounds)
{
  const Blocks b = blockOnFloor(e);
  const Reference ref = trace(b, e, 3, 1, 2);
  printf("%s: %d points, %.4f on the open floor\n", name, int(ref.points.size()), ref.up);
  const uint32_t counts[3] = {16, 64, 256};
  for (int i = 0; i < rounds; i++) {
    Errors errors[3];
    char label[64];
    snprintf(label, sizeof(label), "sky_%s_%u", name, counts[i]);
    FrameOutputs on, off;
    if (!measure(r, b, ref, counts[i], label, errors, on, off)) {
      return;
    }
    printf("  %3u samples: floor rms %.4f worst %.4f mean %+.4f; block rms %.4f worst %.4f mean %+.4f; without the "
           "harmonics' error rms %.4f worst %.4f\n",
           counts[i], errors[0].rms(), errors[0].worst, errors[0].mean / errors[0].points, errors[1].rms(),
           errors[1].worst, errors[1].mean / errors[1].points, errors[2].rms(), errors[2].worst);
    CHECK(errors[0].points > 300 && errors[1].points > 100);
    CHECK(errors[2].worst <= limits[i]);
  }
}

void testSpot(Renderer &r)
{
  double3 toward;
  double irradiance;
  const Environment e = spot(&toward, &irradiance);
  Blocks b = blockOnFloor(e);
  const Reference ref = trace(b, e, 2, 6, 8);
  Errors errors[3];
  FrameOutputs on, off, sun, sunOpen;
  if (!measure(r, b, ref, 256, "sky_spot_256", errors, on, off)) {
    return;
  }
  printf("spot: against rays, 256 samples: floor rms %.4f worst %.4f, block rms %.4f worst %.4f; without the harmonics' "
         "error rms %.4f worst %.4f\n",
         errors[0].rms(), errors[0].worst, errors[1].rms(), errors[1].worst, errors[2].rms(), errors[2].worst);

  /* The same light from a sun of the texel's width: each as its share of the open floor's light. */
  RenderWorld w = b.world;
  w.lights.environment = even(0.0f);
  w.lights.sun.direction = float3(-float(toward[0]), -float(toward[1]), -float(toward[2]));
  w.lights.sun.intensity = float(irradiance);
  w.lights.sun.angle = float(2.0 * kPi / 256.0);
  RenderWorld open = w;
  open.lights.sun.shadowed = false;
  FrameSettings fromSun = settings(128, false);
  fromSun.sunShadowSplit = SunShadowSplit::Never; /* one map, as the environment's */
  if (!draw(r, w, fromSun, &sun, "sky_spot_sun") || !draw(r, open, settings(16, false), &sunOpen)) {
    return;
  }
  const IrradianceSh sh = harmonics(e);
  Errors against;
  int shaded = 0, lit = 0;
  for (const Reference::Point &p : ref.points) {
    if (p.what != 0) {
      continue;
    }
    const double share = radianceAt(sun, p.x, p.y, 0) / radianceAt(sunOpen, p.x, p.y, 0);
    const double fromSky = irradianceAt(on, off, sh, p) / (irradiance * toward[2]);
    against.add(fromSky - share);
    shaded += share < 0.02;
    lit += share > 0.98;
  }
  printf("spot: against a sun from there, on the floor: rms %.4f worst %.4f, %d points in shadow and %d lit\n",
         against.rms(), against.worst, shaded, lit);
  CHECK(shaded > 50 && lit > 300 && against.worst <= 0.05);
  /* The rest is the harmonics' error, which the light has without the setting too. */
  CHECK(errors[2].worst <= 0.05 && errors[0].rms() <= 0.03);
}

void testOpen(Renderer &r)
{
  double3 toward;
  double irradiance;
  const Environment skies[3] = {even(1.0f), gradient(), spot(&toward, &irradiance)};
  const char *const names[3] = {"even", "gradient", "spot"};
  for (float half : {4.0f, 30.0f}) {
    for (int i = 0; i < 3; i++) {
      Blocks b;
      b.floor(half);
      b.world.lights.sun.intensity = 0.0f;
      b.world.lights.environment = skies[i];
      b.look(double3(7, -9, 8), double3(0, 0, 0), 4.5);
      FrameOutputs on, off;
      if (!draw(r, b.world, settings(32, true), &on) || !draw(r, b.world, settings(32, false), &off)) {
        return;
      }
      double worst = 0.0;
      for (uint32_t k = 0; k < kImage * kImage * 3; k++) {
        const double a = radianceAt(on, k / 3 % kImage, k / 3 / kImage, int(k % 3));
        const double o = radianceAt(off, k / 3 % kImage, k / 3 / kImage, int(k % 3));
        worst = std::fmax(worst, std::fabs(a - o) / o);
      }
      printf("open floor of %g under the %s sky: the setting changes a pixel by %.5f of its light at most\n",
             2.0 * half, names[i], worst);
      CHECK(worst <= 0.001); /* a half float's last bit */
    }
  }
}

} // namespace

bool runBlocks(const char *which, Renderer &r)
{
  if (strcmp(which, "sky_even") == 0) {
    const double limits[3] = {0.35, 0.15, 0.05};
    testBlock(r, "even", even(1.0f), limits, 3);
  }
  else if (strcmp(which, "sky_gradient") == 0) {
    const double limits[3] = {0.35, 0.15, 0.05};
    testBlock(r, "gradient", gradient(), limits, 2); /* what 256 samples do is sky_even's */
  }
  else if (strcmp(which, "sky_spot") == 0) {
    testSpot(r);
  }
  else if (strcmp(which, "sky_open") == 0) {
    testOpen(r);
  }
  else {
    return false;
  }
  return true;
}

} // namespace sky

bool runSkyCase(const char *which, Renderer &r, bool hardware)
{
  return sky::runBlocks(which, r) || sky::runRules(which, r, hardware);
}

} // namespace rtest
