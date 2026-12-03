/* Image-based lighting on WARP or the hardware adapter (C2 step 6, docs/plans/2026-12-01-c2-offscreen-pbr.md):
 * - ibl_constant: a constant environment's cubes hold the constant at every level; the cubes are made once,
 *   and again only when the environment changes;
 * - ibl_image: an environment linear in the direction, L(d) = a + M d. The environment cube holds L at each
 *   texel's direction; each prefiltered level holds a + s M m, with m the estimator's mean direction and s
 *   the blur of the mips its samples read; the scene's shading and background match the C++ reference
 *   with the exact irradiance;
 * - ibl_bright: values above rgba16float's largest leave every cube and every pixel finite. */
#include "test_ibl.h"

#include "forgedcc/render/environment.h"
#include "harness.h"
#include "reference.h"
#include "scene.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace forgedcc;
using namespace forgedcc::render;

namespace rtest {

namespace {

constexpr double kPi = 3.14159265358979323846;

double seconds(std::chrono::steady_clock::time_point since)
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - since).count();
}

/* Level @p level of each of a cube's six faces. */
bool readCube(gpu::Device &dev, WGPUTexture cube, uint32_t level, gpu::Readback faces[6])
{
  for (uint32_t face = 0; face < 6; face++) {
    gpu::TextureRegion region;
    region.texture = cube;
    region.mip = level;
    region.layer = face;
    if (!readTexture(dev, region, &faces[face])) {
      return false;
    }
  }
  return true;
}

/* The direction of the centre of texel (x, y) of a face @p size square. */
double3 texelDirection(int face, uint32_t x, uint32_t y, uint32_t size)
{
  return reference::cubeDirection(face, (x + 0.5) / size, (y + 0.5) / size);
}

/* An environment linear in the direction: L(d) = a + M d, each channel its own row of M. Positive
 * everywhere, since each a is larger than its row's length. */
struct LinearSky {
  double3 a{0.6, 0.5, 0.4};
  double3 m[3] = {double3(0.3, 0.1, 0.2), double3(-0.1, 0.25, 0.15), double3(0.05, -0.2, 0.3)};

  /* Linear, so it holds for any d, unit or not. */
  double3 at(const double3 &d) const
  {
    return double3(a[0] + m[0].dot(d), a[1] + m[1].dot(d), a[2] + m[2].dot(d));
  }
  /* As an equirectangular image of @p width by @p height, sampled at the pixels' centres. */
  Environment image(uint32_t width, uint32_t height) const
  {
    Environment e;
    e.kind = EnvironmentKind::Image;
    e.width = width;
    e.height = height;
    e.image.resize(size_t(width) * height * 3);
    for (uint32_t y = 0; y < height; y++) {
      const double theta = kPi * (y + 0.5) / height;
      for (uint32_t x = 0; x < width; x++) {
        const double phi = 2.0 * kPi * ((x + 0.5) / width - 0.5);
        const double3 L = at(double3(std::sin(theta) * std::cos(phi), std::sin(theta) * std::sin(phi), std::cos(theta)));
        for (int c = 0; c < 3; c++) {
          e.image[int((size_t(y) * width + x) * 3 + c)] = float(L[c]);
        }
      }
    }
    return e;
  }
};

/* The linear sky as the split sum sees it: the exact irradiance π a + (2π/3) M n, and the prefiltered
 * radiance as the GPU's levels give it, the estimator at the two levels around the roughness, mixed.
 * `blur[l]` scales level l's directional part: the GPU's reads from coarser mips blur the sky, which
 * shrinks M d and leaves a alone. */
struct LinearProbe : reference::EnvironmentProbe {
  LinearSky sky;
  uint32_t levels = kSpecularLevels;
  double blur[kSpecularLevels] = {1.0, 1.0, 1.0, 1.0, 1.0};

  double3 irradiance(const double3 &n) const override
  {
    const double3 mn(sky.m[0].dot(n), sky.m[1].dot(n), sky.m[2].dot(n));
    return sky.a * kPi + mn * (2.0 * kPi / 3.0);
  }
  double3 prefiltered(const double3 &r, double roughness) const override
  {
    const double last = double(levels - 1);
    const double lod = float(roughness) * float(last);
    const int l0 = int(std::floor(lod));
    const int l1 = l0 + 1 < int(levels) ? l0 + 1 : l0;
    const double t = lod - l0;
    const double3 d0 = reference::prefilterMeanDirection(r, float(l0 / last), kPrefilterSamples);
    const double3 d1 = reference::prefilterMeanDirection(r, float(l1 / last), kPrefilterSamples);
    return sky.at(d0 * ((1.0 - t) * blur[l0]) + d1 * (t * blur[l1]));
  }
};

void testConstant(Renderer &r)
{
  RenderWorld w = makeScene();
  RenderCache cache(r.device());
  FrameSettings settings;
  settings.width = settings.height = 64;
  FrameOutputs out;
  auto start = std::chrono::steady_clock::now();
  if (!checkOk(r.render(cache, w, settings, &out), "the first frame")) {
    return;
  }
  const double first = seconds(start);
  const EnvironmentLighting &env = r.environment();
  CHECK(env.ready() && env.builds() == 1 && env.specularLevels() == kSpecularLevels);

  /* Every level of both cubes holds the constant. */
  const double3 c(0.25, 0.3, 0.4);
  double worst = 0.0;
  for (int which = 0; which < 2; which++) {
    WGPUTexture cube = which == 0 ? env.environmentCube() : env.specularCube();
    const uint32_t levels = wgpuTextureGetMipLevelCount(cube);
    CHECK(levels == (which == 0 ? 10u : kSpecularLevels));
    for (uint32_t level = 0; level < levels; level++) {
      gpu::Readback faces[6];
      if (!readCube(r.device(), cube, level, faces)) {
        return;
      }
      for (const gpu::Readback &f : faces) {
        for (uint32_t y = 0; y < f.height; y++) {
          for (uint32_t x = 0; x < f.width; x++) {
            for (int k = 0; k < 3; k++) {
              worst = std::fmax(worst, std::fabs(halfAt(f, x, y, k) - c[k]) / c[k]);
            }
          }
        }
      }
    }
  }
  printf("constant: worst relative difference over every level of both cubes %.2e\n", worst);
  CHECK(worst <= 1e-3);

  /* Made again only when what the cubes hold changes: not for the same frame, nor for the intensity. */
  start = std::chrono::steady_clock::now();
  CHECK(r.render(cache, w, settings, &out).ok() && env.builds() == 1);
  const double second = seconds(start);
  w.lights.environment.intensity = 2.0f;
  CHECK(r.render(cache, w, settings, &out).ok() && env.builds() == 1);
  w.lights.environment.color = float3(0.5f, 0.3f, 0.4f);
  CHECK(r.render(cache, w, settings, &out).ok() && env.builds() == 2);
  settings.specularSize = 64;
  CHECK(r.render(cache, w, settings, &out).ok() && env.builds() == 3);
  settings.specularSize = 100;
  CHECK(!r.render(cache, w, settings, &out).ok());
  printf("constant: the first frame (cubes made, 512 and 128) %.3f s, the second %.3f s\n", first, second);
}

void testImage(Renderer &r)
{
  reference::Lut lut;
  if (!readLut(r, &lut)) {
    return;
  }
  LinearProbe probe;
  RenderWorld w = makeScene();
  w.lights.environment = probe.sky.image(1024, 512);
  w.lights.environment.intensity = 0.8f;
  RenderCache cache(r.device());
  FrameSettings settings;
  settings.width = settings.height = kSize;
  settings.exposure = float(kExposure);
  settings.toneMap = ToneMap::Reinhard;
  FrameOutputs out;
  const auto start = std::chrono::steady_clock::now();
  if (!checkOk(r.render(cache, w, settings, &out), "rendering")) {
    return;
  }
  printf("image: the frame, with the cubes made, %.3f s\n", seconds(start));
  if (const char *dir = getenv("FORGEDCC_TEST_OUT")) {
    char path[512];
    snprintf(path, sizeof(path), "%s/render_ibl.ppm", dir);
    writePpm(path, out.display);
  }
  const EnvironmentLighting &env = r.environment();

  /* The environment cube's level 0 holds L at each texel's direction. The equirectangular image's first
   * and last rows are half a row from the poles, so near them it's off by up to |M| sin(π / 1024). */
  gpu::Readback faces[6];
  if (!readCube(r.device(), env.environmentCube(), 0, faces)) {
    return;
  }
  double worstCube = 0.0;
  for (int face = 0; face < 6; face++) {
    const gpu::Readback &f = faces[face];
    for (uint32_t y = 0; y < f.height; y++) {
      for (uint32_t x = 0; x < f.width; x++) {
        const double3 L = probe.sky.at(texelDirection(face, x, y, f.width));
        for (int k = 0; k < 3; k++) {
          worstCube = std::fmax(worstCube, std::fabs(halfAt(f, x, y, k) - L[k]));
        }
      }
    }
  }
  /* Each prefiltered level holds a + s M m, where m is the estimator's mean direction there and s the
   * level's blur, fitted by least squares. Every third texel each way, every edge row and column
   * included, since m costs 1024 samples in C++. What's left is the error. */
  double worstLevel[kSpecularLevels] = {};
  for (uint32_t level = 0; level < env.specularLevels(); level++) {
    if (!readCube(r.device(), env.specularCube(), level, faces)) {
      return;
    }
    const double roughness = float(level / double(env.specularLevels() - 1));
    litestl::util::Vector<double> measured, directional; /* g − a and M m, a channel at a time */
    for (int face = 0; face < 6; face++) {
      const gpu::Readback &f = faces[face];
      for (uint32_t y = 0; y < f.height; y++) {
        for (uint32_t x = 0; x < f.width; x++) {
          const bool edge = x == 0 || y == 0 || x + 1 == f.width || y + 1 == f.height;
          if (!edge && (x % 3 != 1 || y % 3 != 1)) {
            continue;
          }
          const double3 m = reference::prefilterMeanDirection(texelDirection(face, x, y, f.width), roughness,
                                                              kPrefilterSamples);
          for (int k = 0; k < 3; k++) {
            measured.append(halfAt(f, x, y, k) - probe.sky.a[k]);
            directional.append(probe.sky.m[k].dot(m));
          }
        }
      }
    }
    double num = 0.0, den = 0.0;
    for (int i = 0; i < int(measured.size()); i++) {
      num += measured[i] * directional[i];
      den += directional[i] * directional[i];
    }
    probe.blur[level] = num / den;
    for (int i = 0; i < int(measured.size()); i++) {
      worstLevel[level] = std::fmax(worstLevel[level], std::fabs(measured[i] - probe.blur[level] * directional[i]));
    }
  }
  printf("image: environment cube %.2e; prefiltered levels %.2e %.2e %.2e %.2e %.2e\n", worstCube, worstLevel[0],
         worstLevel[1], worstLevel[2], worstLevel[3], worstLevel[4]);
  printf("image: the levels' blur %.4f %.4f %.4f %.4f %.4f\n", probe.blur[0], probe.blur[1], probe.blur[2],
         probe.blur[3], probe.blur[4]);
  CHECK(worstCube <= 2e-3);
  for (uint32_t level = 0; level < kSpecularLevels; level++) {
    CHECK(worstLevel[level] <= 2e-3);
    CHECK(probe.blur[level] >= 0.97 && probe.blur[level] <= 1.001);
  }

  /* The frame: interior pixels against the C++ shading with this probe, and the background against L. */
  const Scene scene = traceable(w);
  const double3 eye = w.camera.world.point(double3(0, 0, 0));
  int tested[5] = {0, 0, 0, 0, 0};
  int background = 0;
  double worst = 0.0;
  for (uint32_t y = 2; y < kSize - 2; y += 5) {
    for (uint32_t x = 2; x < kSize - 2; x += 5) {
      const Ray ray = pixelRay(w.camera, kSize, kSize, x + 0.5, y + 0.5);
      const Hit hit = trace(scene, ray);
      double3 expected;
      if (hit.triangle == -1) {
        if (!interior(scene, w.camera, x, y, hit)) {
          continue;
        }
        expected = reference::reinhard(probe.sky.at(ray.direction) * double(w.lights.environment.intensity), kExposure);
        background++;
      }
      else if (hit.triangle >= 0 && interior(scene, w.camera, x, y, hit)) {
        const WorldTriangle &tri = scene.triangles[hit.triangle];
        const RenderObject &o = w.objects[tri.object];
        const double3 p = ray.origin + ray.direction * hit.t;
        expected = reference::reinhard(reference::shade(w.lights, lut, o.material, p, tri.normal, eye, 1.0, &probe),
                                       kExposure);
        tested[o.id]++;
      }
      else {
        continue;
      }
      for (int c = 0; c < 3; c++) {
        const double e = std::fabs(halfAt(out.toneMapped, x, y, c) - expected[c]);
        if (e > 2e-3 && e > worst) {
          printf("  pixel (%u, %u) channel %d: GPU %.5f, C++ %.5f\n", x, y, c, halfAt(out.toneMapped, x, y, c),
                 expected[c]);
        }
        worst = std::fmax(worst, e);
      }
    }
  }
  printf("image: pixels tested: plane %d, box %d, metal box %d, background %d; worst %.2e\n", tested[1], tested[2],
         tested[4], background, worst);
  CHECK(tested[1] >= 30 && tested[2] >= 30 && tested[4] >= 30 && background >= 30);
  CHECK(worst <= 2e-3);
}

void testBright(Renderer &r)
{
  /* A dim sky with a sun of a million, and texels at the float's largest and at infinity. */
  RenderWorld w = makeScene();
  Environment &e = w.lights.environment;
  e.kind = EnvironmentKind::Image;
  e.width = 64;
  e.height = 32;
  e.image.resize(64 * 32 * 3);
  for (int i = 0; i < 64 * 32 * 3; i++) {
    e.image[i] = 0.3f;
  }
  for (int y = 6; y < 10; y++) {
    for (int x = 20; x < 24; x++) {
      for (int c = 0; c < 3; c++) {
        e.image[(y * 64 + x) * 3 + c] = 1e6f;
      }
    }
  }
  e.image[(8 * 64 + 40) * 3] = 3.4e38f;
  e.image[(8 * 64 + 41) * 3 + 1] = INFINITY;
  RenderCache cache(r.device());
  FrameSettings settings;
  settings.width = settings.height = 128;
  settings.environmentSize = 64;
  settings.specularSize = 32;
  FrameOutputs out;
  if (!checkOk(r.render(cache, w, settings, &out), "rendering")) {
    return;
  }
  const EnvironmentLighting &env = r.environment();
  bool finite = true;
  double largest = 0.0;
  for (int which = 0; which < 2; which++) {
    WGPUTexture cube = which == 0 ? env.environmentCube() : env.specularCube();
    for (uint32_t level = 0; level < wgpuTextureGetMipLevelCount(cube); level++) {
      gpu::Readback faces[6];
      if (!readCube(r.device(), cube, level, faces)) {
        return;
      }
      for (const gpu::Readback &f : faces) {
        for (uint32_t y = 0; y < f.height; y++) {
          for (uint32_t x = 0; x < f.width; x++) {
            for (int k = 0; k < 4; k++) {
              const double v = halfAt(f, x, y, k);
              finite = finite && std::isfinite(v);
              largest = std::fmax(largest, v);
            }
          }
        }
      }
    }
  }
  for (const double3 &c : env.irradiance().c) {
    finite = finite && std::isfinite(c[0]) && std::isfinite(c[1]) && std::isfinite(c[2]);
  }
  int notFinite = 0;
  for (uint32_t y = 0; y < out.toneMapped.height; y++) {
    for (uint32_t x = 0; x < out.toneMapped.width; x++) {
      for (int k = 0; k < 4; k++) {
        notFinite += !std::isfinite(halfAt(out.toneMapped, x, y, k));
      }
    }
  }
  printf("bright: the cubes' largest value %.0f; pixels not finite %d\n", largest, notFinite);
  CHECK(finite && notFinite == 0);
  CHECK(largest == double(kHalfMax)); /* the sun is clamped, not lost */
}

} // namespace

bool runIblCase(const char *which, Renderer &r)
{
  if (strcmp(which, "ibl_constant") == 0) {
    testConstant(r);
  }
  else if (strcmp(which, "ibl_image") == 0) {
    testImage(r);
  }
  else if (strcmp(which, "ibl_bright") == 0) {
    testBright(r);
  }
  else {
    return false;
  }
  return true;
}

} // namespace rtest
