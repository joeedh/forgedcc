/* The renderer on WARP or the hardware adapter (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md):
 *
 *   forgedcc_render_tests <case> <warp|hardware>
 *
 * Cases: lut, main, prepass, shadow. Exits 0 on success, 1 on a failure, and 77 when asked for hardware on a machine
 * that has none. With FORGEDCC_TEST_OUT set to a folder, `main` writes its image there as a PPM. */
#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/gpu/readback.h"
#include "forgedcc/render/renderer.h"
#include "forgedcc/render/shadow.h"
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
  o.source = 1000 + id;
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
  w.lights.sun.shadowed = false; /* the main pass's test is unshadowed; testShadow turns it on */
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

/* Whether the rays 1.5 pixels around (x, y) hit what its centre hits: the same face of the same
 * object, the sphere, or nothing. Only such pixels are tested, so edges never are. */
bool interior(const Scene &s, const RenderCamera &camera, uint32_t x, uint32_t y, const Hit &centre)
{
  for (int k = 0; k < 9; k++) {
    if (k == 4) {
      continue;
    }
    const double ox = (k % 3 - 1) * 1.5, oy = (k / 3 - 1) * 1.5;
    const Hit n = trace(s, pixelRay(camera, kSize, kSize, x + 0.5 + ox, y + 0.5 + oy));
    if (centre.triangle < 0 ? n.triangle != centre.triangle
                            : (n.triangle < 0 || s.triangles[n.triangle].object != s.triangles[centre.triangle].object ||
                               s.triangles[n.triangle].normal.dot(s.triangles[centre.triangle].normal) < 1.0 - 1e-12)) {
      return false;
    }
  }
  return true;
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
        if (!interior(scene, w.camera, x, y, hit)) {
          continue;
        }
        const WorldTriangle &tri = scene.triangles[hit.triangle];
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

/* The prepass's outputs against the same rays: ids, linear depth and normals at interior pixels. */
void testPrepass(Renderer &r)
{
  const RenderWorld w = makeScene();
  RenderCache cache(r.device());
  FrameSettings settings;
  settings.width = settings.height = kSize;
  settings.outputs.display = settings.outputs.toneMapped = false;
  settings.outputs.depth = settings.outputs.normal = settings.outputs.id = true;
  FrameOutputs out;
  if (!checkOk(r.render(cache, w, settings, &out), "rendering")) {
    return;
  }
  CHECK(out.display.data.size() == 0 && out.toneMapped.data.size() == 0);
  CHECK(out.depth.width == kSize && out.depth.bytesPerTexel == 4);
  CHECK(out.normal.width == kSize && out.normal.bytesPerTexel == 8);
  CHECK(out.id.width == kSize && out.id.bytesPerTexel == 4);
  if (out.depth.width != kSize || out.normal.width != kSize || out.id.width != kSize) {
    return;
  }

  /* The id table: every object, in order, with its source. */
  CHECK(out.ids.size() == 4);
  for (int i = 0; i < int(out.ids.size()) && i < int(w.objects.size()); i++) {
    CHECK(out.ids[i].id == w.objects[i].id && out.ids[i].source == w.objects[i].source);
  }

  auto idAt = [&](uint32_t x, uint32_t y) {
    uint32_t v;
    memcpy(&v, &out.id.data[int((y * kSize + x) * 4)], 4);
    return v;
  };
  auto depthAt = [&](uint32_t x, uint32_t y) {
    float v;
    memcpy(&v, &out.depth.data[int((y * kSize + x) * 4)], 4);
    return double(v);
  };
  auto normalAt = [&](uint32_t x, uint32_t y, int c) {
    uint16_t h;
    memcpy(&h, &out.normal.data[int((y * kSize + x) * 8 + c * 2)], 2);
    return double(reference::halfToFloat(h));
  };

  if (const char *dir = getenv("FORGEDCC_TEST_OUT")) {
    /* For viewing: each id as a color, and normals mapped from [-1, 1] to [0, 255]. */
    gpu::Readback ids = out.id, normals = out.id;
    for (uint32_t i = 0; i < kSize * kSize; i++) {
      uint32_t id;
      memcpy(&id, &out.id.data[int(i * 4)], 4);
      const uint32_t hash = id * 2654435761u;
      for (int c = 0; c < 3; c++) {
        ids.data[int(i * 4 + c)] = id ? uint8_t(64 + ((hash >> (c * 8)) & 0xbf)) : 0;
        uint16_t h;
        memcpy(&h, &out.normal.data[int(i * 8 + c * 2)], 2);
        normals.data[int(i * 4 + c)] = uint8_t(std::lround((reference::halfToFloat(h) * 0.5 + 0.5) * 255.0));
      }
    }
    char path[512];
    snprintf(path, sizeof(path), "%s/render_ids.ppm", dir);
    writePpm(path, ids);
    snprintf(path, sizeof(path), "%s/render_normals.ppm", dir);
    writePpm(path, normals);
  }

  const Scene scene = traceable(w);
  const double3 forward = w.camera.world.direction(double3(0, 0, -1));
  int ids[5] = {0, 0, 0, 0, 0}, faces[5] = {0, 0, 0, 0, 0};
  int background = 0, wrongIds = 0;
  double worstDepth = -1.0, worstRelative = 0.0, worstShift = 0.0, worstNormal = 0.0;
  for (uint32_t y = 2; y < kSize - 2; y += 5) {
    for (uint32_t x = 2; x < kSize - 2; x += 5) {
      const Ray ray = pixelRay(w.camera, kSize, kSize, x + 0.5, y + 0.5);
      const Hit hit = trace(scene, ray);
      if (!interior(scene, w.camera, x, y, hit)) {
        continue;
      }
      uint32_t expected;
      if (hit.triangle == -1) {
        expected = 0;
        background++;
        CHECK(depthAt(x, y) == 0.0 && normalAt(x, y, 0) == 0.0 && normalAt(x, y, 1) == 0.0 &&
              normalAt(x, y, 2) == 0.0);
      }
      else if (hit.triangle == -2) {
        expected = kSphere;
      }
      else {
        const WorldTriangle &tri = scene.triangles[hit.triangle];
        expected = w.objects[tri.object].id;
        /* The depth along the view direction. Rasterizers snap vertices to 1/256 pixel (D3D12's 8
         * subpixel bits), which moves a face by up to about 1/512 pixel: the depth is allowed that shift
         * along its gradient, and 1e-5 relative beyond it. */
        auto depthThrough = [&](double px, double py) {
          const Ray through = pixelRay(w.camera, kSize, kSize, px, py);
          return intersect(through, tri) * through.direction.dot(forward);
        };
        const double depth = hit.t * ray.direction.dot(forward);
        const double gx = (depthThrough(x + 0.6, y + 0.5) - depthThrough(x + 0.4, y + 0.5)) * 5.0;
        const double gy = (depthThrough(x + 0.5, y + 0.6) - depthThrough(x + 0.5, y + 0.4)) * 5.0;
        const double gradient = std::sqrt(gx * gx + gy * gy);
        const double error = std::fabs(depthAt(x, y) - depth);
        const double beyond = (error - gradient / 256.0) / depth;
        if (beyond > 1e-5 && beyond > worstDepth) {
          printf("  pixel (%u, %u): depth %.7f, expected %.7f, gradient %.4f a pixel\n", x, y, depthAt(x, y), depth,
                 gradient);
        }
        worstDepth = beyond > worstDepth ? beyond : worstDepth;
        worstRelative = error / depth > worstRelative ? error / depth : worstRelative;
        worstShift = error / gradient > worstShift ? error / gradient : worstShift;
        /* The face's exact normal. */
        for (int c = 0; c < 3; c++) {
          const double d = std::fabs(normalAt(x, y, c) - tri.normal[c]);
          worstNormal = d > worstNormal ? d : worstNormal;
        }
        faces[expected]++;
      }
      if (idAt(x, y) != expected) {
        if (wrongIds++ < 5) {
          printf("  pixel (%u, %u): id %u, expected %u\n", x, y, idAt(x, y), expected);
        }
      }
      if (expected != 0) {
        ids[expected]++;
      }
    }
  }
  printf("prepass: ids tested: plane %d, box %d, sphere %d, metal box %d, background %d; wrong %d\n", ids[1], ids[2],
         ids[3], ids[4], background, wrongIds);
  printf("prepass: depth worst %.2e relative (%.2e beyond a 1/256 pixel shift; as a shift, %.5f pixel); normal "
         "worst %.2e; over %d face pixels\n",
         worstRelative, worstDepth, worstShift, worstNormal, faces[1] + faces[2] + faces[4]);
  CHECK(ids[1] >= 30 && ids[2] >= 30 && ids[3] >= 30 && ids[4] >= 30 && background >= 30);
  CHECK(wrongIds == 0);
  CHECK(worstDepth <= 1e-5);
  CHECK(worstNormal <= 1e-3);
}

/* ---- The shadowed sun. ---- */

constexpr uint32_t kPole = 5;
/* The texels around a point that must all agree for it to be deep in shadow or in light: the filter
 * reaches 2, the bias moves the shadow's edge by about 3 more, and one is spare. */
constexpr double kDeepTexels = 6.0;

/* The main scene with the sun shadowed, and a tall box to the left of the view whose shadow falls into it. */
RenderWorld makeShadowScene()
{
  RenderWorld w = makeScene();
  w.lights.sun.shadowed = true;
  w.objects.append(object(kPole, 2, Mat4d::translation(double3(-7, 0, 4)) * Mat4d::scaling(double3(0.5, 0.5, 4)),
                          float3(0.6f, 0.6f, 0.6f), 0.0f, 0.5f));
  return w;
}

/* What a ray towards the sun from @p from meets first: an object's index, the sphere (-2), or nothing (-1). */
int occluder(const Scene &s, const double3 &from, const double3 &toward)
{
  const Ray ray{from, toward};
  double nearest = INFINITY;
  int which = -1;
  for (int i = 0; i < int(s.triangles.size()); i++) {
    const double t = intersect(ray, s.triangles[i]);
    if (t < nearest) {
      nearest = t;
      which = s.triangles[i].object;
    }
  }
  const double t = sphereDistance(ray, s.sphereCentre, s.sphereRadius);
  if (t > 0.0 && t < nearest) {
    which = -2;
  }
  return which;
}

/* Whether @p q lies on the face of triangle @p face's object with its normal. */
bool onFace(const Scene &s, const WorldTriangle &face, const double3 &q)
{
  constexpr double kLift = 1e-4;
  const Ray down{q + face.normal * kLift, face.normal * -1.0};
  double nearest = INFINITY;
  int hit = -1;
  for (int i = 0; i < int(s.triangles.size()); i++) {
    const double t = intersect(down, s.triangles[i]);
    if (t < nearest) {
      nearest = t;
      hit = i;
    }
  }
  return hit >= 0 && nearest < 2.0 * kLift && s.triangles[hit].object == face.object &&
         s.triangles[hit].normal.dot(face.normal) > 1.0 - 1e-12;
}

void testShadow(Renderer &r)
{
  reference::Lut lut;
  if (!readLut(r, &lut)) {
    return;
  }
  const RenderWorld w = makeShadowScene();
  RenderCache cache(r.device());
  FrameSettings settings;
  settings.width = settings.height = kSize;
  settings.exposure = float(kExposure);
  FrameOutputs out;
  if (!checkOk(r.render(cache, w, settings, &out), "rendering")) {
    return;
  }
  if (const char *dir = getenv("FORGEDCC_TEST_OUT")) {
    char path[512];
    snprintf(path, sizeof(path), "%s/render_shadow.ppm", dir);
    writePpm(path, out.display);
  }

  /* The renderer used shadow.h's fit, and the pole is outside the view. */
  const ViewMatrices v = viewMatrices(w.camera, kSize, kSize);
  const ShadowView fit = fitShadow(w, v, settings.shadowMapSize);
  CHECK(out.shadow.valid && fit.valid && out.shadow.texelWorld == fit.texelWorld);
  const int pole = int(w.objects.size()) - 1;
  CHECK(!boundsInView(v, worldBounds(w.findMesh(w.objects[pole].mesh)->bounds, w.objects[pole].world)));
  if (!out.shadow.valid) {
    return;
  }
  printf("shadow: a texel is %.4f across, the depth spans %.2f\n", fit.texelWorld, fit.depthSpan);

  const Scene scene = traceable(w);
  const double3 eye = w.camera.world.point(double3(0, 0, 0));
  const double3 toward = double3(-0.35, -0.5, 1.0) / std::sqrt(0.35 * 0.35 + 0.25 + 1.0);
  auto gpuMapped = [&](uint32_t x, uint32_t y, int c) {
    uint16_t h;
    memcpy(&h, &out.toneMapped.data[int((y * kSize + x) * 8 + c * 2)], 2);
    return double(reference::halfToFloat(h));
  };
  int litPlane = 0, lit = 0, shadowed = 0, byPole = 0, away = 0;
  double worstLitPlane = 0.0, worst = 0.0;
  for (uint32_t y = 2; y < kSize - 2; y += 5) {
    for (uint32_t x = 2; x < kSize - 2; x += 5) {
      const Ray ray = pixelRay(w.camera, kSize, kSize, x + 0.5, y + 0.5);
      const Hit hit = trace(scene, ray);
      if (hit.triangle < 0 || !interior(scene, w.camera, x, y, hit)) {
        continue;
      }
      const WorldTriangle &tri = scene.triangles[hit.triangle];
      const double3 p = ray.origin + ray.direction * hit.t;
      const double NoL = tri.normal.dot(toward);
      double visibility = 0.0;
      if (NoL > 0.0) {
        /* Deep: every point of the face within reach, seen from the sun, agrees. */
        const double reach = kDeepTexels * fit.texelWorld / NoL;
        const double3 t1 = (tri.b - tri.a) / std::sqrt((tri.b - tri.a).dot(tri.b - tri.a));
        const double3 t2 = tri.normal.cross(t1);
        int blocked = 0, open = 0;
        bool onTheFace = true;
        for (int j = -2; j <= 2 && onTheFace; j++) {
          for (int i = -2; i <= 2 && onTheFace; i++) {
            const double3 q = p + t1 * (reach * i / 2.0) + t2 * (reach * j / 2.0);
            onTheFace = onFace(scene, tri, q);
            (occluder(scene, q + tri.normal * 1e-6, toward) == -1 ? open : blocked)++;
          }
        }
        if (!onTheFace || (blocked > 0 && open > 0)) {
          continue;
        }
        visibility = open > 0 ? 1.0 : 0.0;
        if (visibility == 0.0) {
          shadowed++;
          byPole += occluder(scene, p + tri.normal * 1e-6, toward) == pole;
        }
        else {
          lit++;
        }
      }
      else {
        away++; /* faces turned from the sun get none of it either way */
      }
      const RenderObject &o = w.objects[tri.object];
      const double3 expected =
          reference::reinhard(reference::shade(w.lights, lut, o.material, p, tri.normal, eye, visibility), kExposure);
      for (int c = 0; c < 3; c++) {
        const double e = std::fabs(gpuMapped(x, y, c) - expected[c]);
        if (e > 1e-3 && e > worst) {
          printf("  pixel (%u, %u) object %u, sun %.0f, channel %d: GPU %.5f, C++ %.5f\n", x, y, o.id, visibility, c,
                 gpuMapped(x, y, c), expected[c]);
        }
        worst = e > worst ? e : worst;
        if (o.id == 1 && visibility == 1.0) {
          worstLitPlane = e > worstLitPlane ? e : worstLitPlane;
        }
      }
      litPlane += o.id == 1 && visibility == 1.0;
    }
  }
  printf("shadow: pixels deep in light %d (plane %d), in shadow %d (from the pole %d), facing away %d\n", lit, litPlane,
         shadowed, byPole, away);
  printf("shadow: worst %.2e; lit plane %.2e\n", worst, worstLitPlane);
  CHECK(litPlane >= 30 && shadowed >= 30 && byPole >= 30);
  CHECK(worst <= 2e-3);
  CHECK(worstLitPlane <= 1e-3); /* no acne */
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
    else if (strcmp(which, "prepass") == 0) {
      testPrepass(r);
    }
    else if (strcmp(which, "shadow") == 0) {
      testShadow(r);
    }
    else {
      printf("usage: forgedcc_render_tests lut|main|prepass|shadow [warp|hardware]\n");
      return 1;
    }
  }
  checkOk(dev.takeErrors(), "uncaptured errors");
  printf(failures ? "%d failed\n" : "passed\n", failures);
  return failures ? 1 : 0;
}
