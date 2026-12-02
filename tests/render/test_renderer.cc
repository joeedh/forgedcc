/* The renderer on WARP or the hardware adapter (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md):
 *
 *   forgedcc_render_tests <case> <warp|hardware>
 *
 * Cases: lut, main. Exits 0 on success, 1 on a failure, and 77 when asked for hardware on a machine
 * that has none. With FORGEDCC_TEST_OUT set to a folder, `main` writes its image there as a PPM. */
#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/gpu/readback.h"
#include "forgedcc/render/renderer.h"
#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"
#include "reference.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace forgedcc;
using namespace forgedcc::render;
using coredcc::Status;
using litestl::util::Vector;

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

bool checkOk(const Status &s, const char *what)
{
  if (!s.ok()) {
    printf("FAILED: %s: %s\n", what, s.message());
    failures++;
  }
  return s.ok();
}

bool readLut(Renderer &r, reference::Lut *lut)
{
  gpu::Device &dev = r.device();
  gpu::ReadbackRing ring(dev);
  gpu::TextureRegion region;
  region.texture = r.brdfLut();
  WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(dev.device(), nullptr);
  coredcc::Result<int> ticket = ring.copy(enc, region);
  WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, nullptr);
  wgpuQueueSubmit(dev.queue(), 1, &cmd);
  wgpuCommandBufferRelease(cmd);
  wgpuCommandEncoderRelease(enc);
  ring.submitted();
  gpu::Readback back;
  if (!checkOk(ticket.status(), "copying the table") || !checkOk(ring.take(ticket.value(), &back), "reading the table")) {
    return false;
  }
  lut->size = back.width;
  lut->rgba.resize(back.data.size() / 2);
  memcpy(lut->rgba.data(), back.data.data(), back.data.size());
  return true;
}

void testLut(Renderer &r)
{
  reference::Lut lut;
  if (!readLut(r, &lut)) {
    return;
  }
  CHECK(lut.size == 128);
  double worst = 0.0;
  for (int y = 0; y < 128; y++) {
    for (int x = 0; x < 128; x++) {
      double a, b;
      lut.texel(x, y, &a, &b);
      if (!(std::isfinite(a) && std::isfinite(b) && a >= 0 && b >= 0)) {
        printf("FAILED: texel (%d, %d) is (%g, %g)\n", x, y, a, b);
        failures++;
        return;
      }
      worst = a + b > worst ? a + b : worst;
    }
  }
  /* Energy: the scale and bias sum to at most 1 (to the half floats' rounding). */
  CHECK(worst <= 1.0 + 2e-3);
  /* Smooth, seen from the normal: nearly everything comes back, nearly none of it as B. */
  double a, b;
  lut.texel(127, 0, &a, &b);
  CHECK(a + b > 0.95 && b < 0.02);
  /* Grazing reflection raises B, the Fresnel part. */
  double ga, gb;
  lut.texel(4, 0, &ga, &gb);
  CHECK(gb > b);
  printf("lut: max A+B %.4f; smooth at normal (%.4f, %.4f), grazing (%.4f, %.4f)\n", worst, a, b, ga, gb);
}

/* ---- The main pass's test scene, and rays through it in C++. ---- */

constexpr uint32_t kSize = 512;
constexpr double kExposure = 0.8;
constexpr uint32_t kSphere = 3;

RenderObject object(uint32_t id, uint64_t mesh, const Mat4d &world, float3 color, float metallic, float roughness)
{
  RenderObject o;
  o.id = id;
  o.mesh = mesh;
  o.world = world;
  o.material.baseColor = color;
  o.material.metallic = metallic;
  o.material.roughness = roughness;
  return o;
}

RenderWorld makeScene()
{
  RenderWorld w;
  w.meshes.append(testing::makePlane(1, 10, 10));
  w.meshes.append(testing::makeBox(2, float3(1, 1, 1)));
  w.meshes.append(testing::makeUvSphere(3, 1.0f, 48, 24));
  w.objects.append(object(1, 1, Mat4d(), float3(0.5f, 0.5f, 0.5f), 0.0f, 0.8f));
  w.objects.append(object(2, 2, Mat4d::translation(double3(-1.5, 0, 1)) * Mat4d::rotation(double3(0, 0, 1), 0.5),
                          float3(0.8f, 0.2f, 0.1f), 0.0f, 0.45f));
  w.objects.append(object(kSphere, 3, Mat4d::translation(double3(1.6, 0.6, 1)), float3(1.0f, 0.78f, 0.34f), 1.0f, 0.3f));
  /* A metal box rotated, then scaled unevenly: sheared, so its normals need the normal matrix. */
  w.objects.append(object(4, 2,
                          Mat4d::translation(double3(0.3, 2.6, 0.5)) * Mat4d::scaling(double3(1.0, 0.3, 0.6)) *
                              Mat4d::rotation(double3(0, 0, 1), 0.8),
                          float3(0.9f, 0.9f, 0.95f), 1.0f, 0.25f));
  w.camera.world = lookAt(double3(1.0, -7.5, 4.5), double3(0, 0.5, 0.8), double3(0, 0, 1));
  w.camera.fovY = 0.75;
  w.lights.sun.direction = float3(0.35f, 0.5f, -1.0f);
  w.lights.sun.color = float3(1.0f, 0.95f, 0.9f);
  w.lights.sun.intensity = 3.0f;
  PointLight p;
  p.position = double3(2.5, -3, 2.5);
  p.color = float3(1.0f, 0.8f, 0.6f);
  p.intensity = 8.0f;
  w.lights.points.append(p);
  w.lights.environment.color = float3(0.25f, 0.3f, 0.4f);
  return w;
}

struct WorldTriangle {
  double3 a, b, c;
  double3 normal; /* the vertex normal through the normal matrix: exact for a flat face */
  int object;
};

struct Hit {
  double t = INFINITY;
  int triangle = -1;
};

/* Möller–Trumbore, front faces only. */
double intersect(const Ray &ray, const WorldTriangle &tri)
{
  const double3 e1 = tri.b - tri.a, e2 = tri.c - tri.a;
  const double3 p = ray.direction.cross(e2);
  const double det = e1.dot(p);
  if (det <= 1e-14) {
    return INFINITY;
  }
  const double3 s = ray.origin - tri.a;
  const double u = s.dot(p) / det;
  const double3 q = s.cross(e1);
  const double v = ray.direction.dot(q) / det;
  const double t = e2.dot(q) / det;
  return (u < 0 || v < 0 || u + v > 1 || t <= 0) ? INFINITY : t;
}

/* The distance along the ray to the sphere object's circumscribed sphere, or infinity. */
double sphereDistance(const Ray &ray, const double3 &centre, double radius)
{
  const double3 oc = ray.origin - centre;
  const double b = oc.dot(ray.direction);
  const double disc = b * b - (oc.dot(oc) - radius * radius);
  return disc < 0 ? INFINITY : -b - std::sqrt(disc);
}

struct Scene {
  Vector<WorldTriangle> triangles;
  double3 sphereCentre;
  double sphereRadius = 0;
};

Scene traceable(const RenderWorld &w)
{
  Scene s;
  for (int oi = 0; oi < int(w.objects.size()); oi++) {
    const RenderObject &o = w.objects[oi];
    if (o.id == kSphere) {
      s.sphereCentre = o.world.point(double3(0, 0, 0));
      s.sphereRadius = 1.0;
      continue;
    }
    const RenderMesh &m = *w.findMesh(o.mesh);
    const Mat4d nm = normalMatrix(o.world);
    for (uint32_t t = 0; t < m.triangleCount(); t++) {
      auto world = [&](uint32_t v) {
        const float3 p = m.position(m.indices[int(t * 3 + v)]);
        return o.world.point(double3(p[0], p[1], p[2]));
      };
      WorldTriangle wt;
      wt.a = world(0);
      wt.b = world(1);
      wt.c = world(2);
      const float3 n = m.normal(m.indices[int(t * 3)]);
      const double3 wn = nm.direction(double3(n[0], n[1], n[2]));
      wt.normal = wn / std::sqrt(wn.dot(wn));
      wt.object = oi;
      s.triangles.append(wt);
    }
  }
  return s;
}

Hit trace(const Scene &s, const Ray &ray)
{
  Hit h;
  for (int i = 0; i < int(s.triangles.size()); i++) {
    const double t = intersect(ray, s.triangles[i]);
    if (t < h.t) {
      h.t = t;
      h.triangle = i;
    }
  }
  if (sphereDistance(ray, s.sphereCentre, s.sphereRadius) < h.t) {
    h.triangle = -2; /* the sphere, or near it */
  }
  return h;
}

void writePpm(const char *path, const gpu::Readback &display)
{
  FILE *f = fopen(path, "wb");
  if (f == nullptr) {
    return;
  }
  fprintf(f, "P6\n%u %u\n255\n", display.width, display.height);
  for (uint32_t i = 0; i < display.width * display.height; i++) {
    fwrite(&display.data[int(i * 4)], 1, 3, f);
  }
  fclose(f);
}

void testMain(Renderer &r)
{
  reference::Lut lut;
  if (!readLut(r, &lut)) {
    return;
  }
  const RenderWorld w = makeScene();
  RenderCache cache(r.device());
  FrameSettings settings;
  settings.width = settings.height = kSize;
  settings.exposure = float(kExposure);
  FrameOutputs out;
  if (!checkOk(r.render(cache, w, settings, &out), "rendering")) {
    return;
  }
  CHECK(out.objectsDrawn == 4);
  CHECK(out.toneMapped.width == kSize && out.toneMapped.bytesPerTexel == 8);
  CHECK(out.display.width == kSize && out.display.bytesPerTexel == 4);
  if (const char *dir = getenv("FORGEDCC_TEST_OUT")) {
    char path[512];
    snprintf(path, sizeof(path), "%s/render_main.ppm", dir);
    writePpm(path, out.display);
  }

  const Scene scene = traceable(w);
  const double3 eye = w.camera.world.point(double3(0, 0, 0));
  auto gpuMapped = [&](uint32_t x, uint32_t y, int c) {
    uint16_t h;
    memcpy(&h, &out.toneMapped.data[int((y * kSize + x) * 8 + c * 2)], 2);
    return double(reference::halfToFloat(h));
  };
  int tested[5] = {0, 0, 0, 0, 0};
  double worst = 0.0, worstDisplay = 0.0;
  int background = 0;
  for (uint32_t y = 2; y < kSize - 2; y += 5) {
    for (uint32_t x = 2; x < kSize - 2; x += 5) {
      const Ray ray = pixelRay(w.camera, kSize, kSize, x + 0.5, y + 0.5);
      const Hit hit = trace(scene, ray);
      double3 expected;
      if (hit.triangle == -1) {
        /* The background is the environment. */
        expected = reference::reinhard(double3(0.25, 0.3, 0.4), kExposure);
        background++;
      }
      else if (hit.triangle >= 0) {
        /* Inside one face: rays 1.5 pixels away hit the same object's same face. */
        const WorldTriangle &tri = scene.triangles[hit.triangle];
        bool inside = true;
        for (int k = 0; k < 9 && inside; k++) {
          if (k == 4) {
            continue; /* the centre */
          }
          const double ox = (k % 3 - 1) * 1.5, oy = (k / 3 - 1) * 1.5;
          const Hit n = trace(scene, pixelRay(w.camera, kSize, kSize, x + 0.5 + ox, y + 0.5 + oy));
          inside = n.triangle >= 0 && scene.triangles[n.triangle].object == tri.object &&
                   scene.triangles[n.triangle].normal.dot(tri.normal) > 1.0 - 1e-12;
        }
        if (!inside) {
          continue;
        }
        const RenderObject &o = w.objects[tri.object];
        const double3 position = ray.origin + ray.direction * hit.t;
        expected = reference::reinhard(reference::shade(w.lights, lut, o.material, position, tri.normal, eye), kExposure);
        tested[o.id]++;
      }
      else {
        continue;
      }
      for (int c = 0; c < 3; c++) {
        const double e = std::fabs(gpuMapped(x, y, c) - expected[c]);
        if (e > 2e-3 && e > worst) {
          printf("  pixel (%u, %u) channel %d: GPU %.5f, C++ %.5f\n", x, y, c, gpuMapped(x, y, c), expected[c]);
        }
        worst = e > worst ? e : worst;
        const double shown = out.display.data[int((y * kSize + x) * 4 + c)] / 255.0;
        const double d = std::fabs(shown - reference::encodeSrgb(expected[c]));
        worstDisplay = d > worstDisplay ? d : worstDisplay;
      }
    }
  }
  printf("main: pixels tested: plane %d, box %d, metal box %d, background %d; worst %.2e, display %.2e\n", tested[1],
         tested[2], tested[4], background, worst, worstDisplay);
  CHECK(tested[1] >= 30 && tested[2] >= 30 && tested[4] >= 30 && background >= 30);
  CHECK(worst <= 2e-3);
  CHECK(worstDisplay <= 1.5 / 255.0);
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const char *which = argc > 1 ? argv[1] : "";
  const bool hardware = argc > 2 && strcmp(argv[2], "hardware") == 0;
  if (!checkOk(gpu::loadLibraries(), "loading the GPU DLLs")) {
    return 1;
  }
  gpu::Device dev;
  const Status s = dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp);
  if (hardware && (!s.ok() || dev.adapter().type == WGPUAdapterType_CPU)) {
    printf("no hardware adapter: %s\n", s.ok() ? dev.adapter().toString().c_str() : s.message());
    return 77;
  }
  if (!checkOk(s, "the device")) {
    return 1;
  }
  printf("%s on %s\n", which, dev.adapter().toString().c_str());
  {
    Renderer r(dev);
    if (!checkOk(r.init(), "the renderer")) {
      return 1;
    }
    if (strcmp(which, "lut") == 0) {
      testLut(r);
    }
    else if (strcmp(which, "main") == 0) {
      testMain(r);
    }
    else {
      printf("usage: forgedcc_render_tests lut|main [warp|hardware]\n");
      return 1;
    }
  }
  checkOk(dev.takeErrors(), "uncaptured errors");
  printf(failures ? "%d failed\n" : "passed\n", failures);
  return failures ? 1 : 0;
}
