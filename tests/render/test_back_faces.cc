/* render_back_faces (stage 2b of docs/plans/2026-12-17-renderer-pipeline-implementation.md): back faces marked.
 * - A box with its top left out, and one with a face turned over, mark the pixels where rays cast in C++ meet a back
 *   face first (away from edges); the display is magenta exactly where the mask has a whole 2×2 square, and
 *   output::backFacesDrawn counts those pixels.
 * - mirrored: an object whose matrix mirrors draws the same bytes, of every output, as a mesh made already mirrored.
 * - A closed box, a 1° wedge and a box with T-junctions draw the same display bytes as with back faces hidden. */
#include "test_frame.h"

#include "harness.h"
#include "scene.h"
#include "solids.h"

#include "forgedcc/render/cache.h"
#include "forgedcc/render/output/files.h"
#include "forgedcc/render/output/readable.h"
#include "forgedcc/render/view.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace forgedcc;
using namespace forgedcc::render;
using namespace rtest::solids;

namespace rtest {

namespace {

constexpr uint32_t kW = 120, kH = 90;

/* Whether the nearest triangle along @p ray faces away from it; 0 for a miss, 1 a front face, 2 a back face. */
int castRay(const RenderMesh &m, const Ray &ray)
{
  double best = 1e300;
  int what = 0;
  for (int t = 0; t + 2 < int(m.indices.size()); t += 3) {
    double3 p[3];
    for (int k = 0; k < 3; k++) {
      const uint32_t v = m.indices[t + k];
      p[k] = double3(m.positions[int(v * 3)], m.positions[int(v * 3 + 1)], m.positions[int(v * 3 + 2)]);
    }
    /* Möller–Trumbore. */
    const double3 e1 = p[1] - p[0], e2 = p[2] - p[0];
    const double3 q = ray.direction.cross(e2);
    const double det = e1.dot(q);
    if (fabs(det) < 1e-14) {
      continue;
    }
    const double3 s = ray.origin - p[0];
    const double u = s.dot(q) / det;
    const double3 r = s.cross(e1);
    const double v = ray.direction.dot(r) / det, dist = e2.dot(r) / det;
    if (u < 0 || v < 0 || u + v > 1 || dist <= 0 || dist >= best) {
      continue;
    }
    best = dist;
    what = e1.cross(e2).dot(ray.direction) > 0 ? 2 : 1;
  }
  return what;
}

struct Drawn {
  FrameOutputs out;
  RenderCamera camera;
  bool ok = false;
};

Drawn draw(Renderer &r, RenderCache &cache, const RenderMesh &mesh, const double3 &from, bool marked)
{
  RenderWorld w;
  w.meshes.append(mesh);
  RenderObject obj;
  obj.id = 1;
  obj.mesh = mesh.id;
  w.objects.append(obj);
  frameAll(&w.camera, w.bounds(), kW, kH, from);
  FrameSettings fs;
  fs.width = kW;
  fs.height = kH;
  fs.backFaces = marked;
  fs.outputs.backMask = marked;
  Drawn d;
  d.camera = w.camera;
  d.ok = checkOk(r.render(cache, w, fs, &d.out), "a frame");
  d.ok = d.ok && d.out.display.data.size() == size_t(kW) * kH * 4 && (!marked || d.out.backMask.data.size() == kW * kH);
  return d;
}

double3 direction(int k, int n)
{
  const double z = 1.0 - (k + 0.5) * 2.0 / n, rad = std::sqrt(std::fmax(0.0, 1.0 - z * z)), t = k * 2.399963;
  return double3(rad * std::cos(t), rad * std::sin(t), z);
}

void testBackFaces(Renderer &r)
{
  RenderCache cache(r.device());
  const V3 o{0, 0, 0};
  const RenderMesh open = meshOf(1, box({0.5, 0.4, 0.3}, 1, 1, true), o);
  const RenderMesh turned = meshOf(2, box({0.5, 0.4, 0.3}), o, 0);
  constexpr int kViews = 12;
  for (const RenderMesh *m : {&open, &turned}) {
    int wrong = 0, compared = 0, magentaWrong = 0;
    uint64_t marked = 0, drawn = 0, counted = 0;
    for (int k = 0; k < kViews; k++) {
      const Drawn d = draw(r, cache, *m, direction(k, kViews), true);
      if (!d.ok) {
        CHECK(d.ok);
        return;
      }
      const RenderCamera &cam = d.camera;
      std::string ref(size_t(kW * kH), '\0');
      for (uint32_t y = 0; y < kH; y++) {
        for (uint32_t x = 0; x < kW; x++) {
          ref[y * kW + x] = char(castRay(*m, pixelRay(cam, kW, kH, x + 0.5, y + 0.5)));
        }
      }
      const uint8_t *mask = d.out.backMask.data.data();
      for (uint32_t y = 0; y < kH; y++) {
        for (uint32_t x = 0; x < kW; x++) {
          const size_t i = y * kW + x;
          marked += mask[i] != 0 ? 1 : 0;
          const bool shown = output::backFaceDrawn(mask, kW, kH, x, y);
          const uint8_t *px = &d.out.display.data[int(i * 4)];
          const bool magenta = px[0] == 255 && px[1] == 0 && px[2] == 255;
          drawn += magenta ? 1 : 0;
          magentaWrong += magenta != shown ? 1 : 0;
          /* Rays on an edge may go either way: compare where the 3×3 around agrees. */
          bool uniform = x > 0 && y > 0 && x + 1 < kW && y + 1 < kH;
          for (int dy = -1; uniform && dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
              uniform = uniform && ref[(y + dy) * kW + x + dx] == ref[i];
            }
          }
          if (uniform) {
            compared++;
            wrong += (ref[i] == 2) != (mask[i] != 0) ? 1 : 0;
          }
        }
      }
      counted += output::backFacesDrawn(mask, kW, kH);
    }
    printf("%s: %llu pixels marked in %d views, %llu drawn magenta, %llu counted; %d of %d pixels away from edges "
           "differ from the rays; %d magenta where the 2x2 rule says otherwise\n",
           m == &open ? "open box" : "a face turned over", (unsigned long long)marked, kViews,
           (unsigned long long)drawn, (unsigned long long)counted, wrong, compared, magentaWrong);
    CHECK(marked > 1000 && wrong == 0 && magentaWrong == 0 && drawn == counted);
  }

  /* For people to look at: FORGEDCC_RENDER_OUT names a directory to write the open box to, marked. */
  if (const char *keep = getenv("FORGEDCC_RENDER_OUT")) {
    RenderWorld w;
    w.meshes.append(open);
    RenderObject obj;
    obj.id = 1;
    obj.mesh = open.id;
    w.objects.append(obj);
    frameAll(&w.camera, w.bounds(), 384, 288, double3(0.6, -1.0, 0.8));
    FrameSettings fs;
    fs.width = 384;
    fs.height = 288;
    fs.backFaces = true;
    FrameOutputs out;
    if (checkOk(r.render(cache, w, fs, &out), "the open box to look at")) {
      checkOk(output::writeDisplay((std::string(keep) + "/render-back-faces.png").c_str(), out.display), "its PNG");
    }
  }

  /* Closed solids: no mark drawn, so the same bytes as with back faces hidden. */
  const RenderMesh closed[3] = {meshOf(3, box({0.5, 0.4, 0.3}), o), meshOf(4, wedge(1.0), {0.0, 0.0, 0.004}),
                                meshOf(5, box({0.5, 0.4, 0.3}, 5, 3), o)};
  const char *names[3] = {"closed box", "1 degree wedge", "T-junctions"};
  for (int s = 0; s < 3; s++) {
    int differ = 0;
    uint64_t marked = 0;
    for (int k = 0; k < kViews; k++) {
      const Drawn a = draw(r, cache, closed[s], direction(k, kViews), true);
      const Drawn b = draw(r, cache, closed[s], direction(k, kViews), false);
      if (!a.ok || !b.ok) {
        CHECK(a.ok && b.ok);
        return;
      }
      for (uint8_t v : a.out.backMask.data) {
        marked += v != 0 ? 1 : 0;
      }
      differ += memcmp(a.out.display.data.data(), b.out.display.data.data(), a.out.display.data.size()) != 0 ? 1 : 0;
    }
    printf("%s: %d of %d views differ from back faces hidden (%llu pixels in the mask, none drawn)\n", names[s], differ,
           kViews, (unsigned long long)marked);
    CHECK(differ == 0);
  }
}

/* @p m with @p by in its positions, its normals too and its triangles turned round: a mirrored object, as a mesh. */
RenderMesh alreadyMirrored(const RenderMesh &m, uint64_t id, const double3 &by)
{
  RenderMesh out = m;
  out.id = id;
  for (int v = 0; v < int(m.vertexCount()); v++) {
    for (int k = 0; k < 3; k++) {
      out.positions[v * 3 + k] *= float(by[k]);
      out.normals[v * 3 + k] *= float(by[k]);
    }
  }
  for (int t = 0; t < int(m.indices.size()); t += 3) {
    out.indices[t + 1] = m.indices[t + 2];
    out.indices[t + 2] = m.indices[t + 1];
  }
  out.computeBounds();
  return out;
}

/* An open box (a tray on its side), a plain copy of it beside it and a floor, under a sun with shadows, seen from 6
 * sides; then the mesh changes, and the object is mirrored and not by turns. */
void testMirrored(Renderer &r)
{
  const RenderMesh open = meshOf(1, box({0.5, 0.4, 0.3}, 2, 1, true), {0, 0, 0});
  /* Fewer triangles, in other places: indices left from the first mesh would show. */
  RenderMesh other = meshOf(1, box({0.3, 0.45, 0.2}, 2, 1, true), {0, 0, 0});
  other.indices.clear();
  for (int i = 6; i < int(open.indices.size()); i++) {
    other.indices.append(open.indices[i]);
  }
  const RenderMesh floor = meshOf(9, box({3, 3, 0.1}), {0, 0, 0});
  RenderCache cache(r.device()), madeCache(r.device());
  auto scene = [&](const RenderMesh &tray, uint64_t version, const double3 &by, bool made) {
    RenderWorld w = makeScene();
    w.meshes.clear();
    w.objects.clear();
    const bool turns = by[0] * by[1] * by[2] < 0.0;
    w.meshes.append(tray);
    w.meshes.append(floor);
    if (made) {
      w.meshes.append(turns ? alreadyMirrored(tray, 2, by) : tray);
      w.meshes.last().id = 2;
    }
    for (RenderMesh &m : w.meshes) {
      m.version = version;
    }
    const Mat4d place = Mat4d::translation(double3(-0.8, 0, 0.5)) * Mat4d::rotation(double3(1, 0, 0), 0.5);
    w.objects.append(object(1, made ? 2 : 1, made ? place : place * Mat4d::scaling(by), float3(0.8f, 0.3f, 0.2f), 0.0f,
                            0.4f));
    w.objects.append(object(2, 1, Mat4d::translation(double3(0.8, 0, 0.4)), float3(0.3f, 0.5f, 0.8f), 0.0f, 0.5f));
    w.objects.append(object(3, 9, Mat4d::translation(double3(0, 0, -0.3)), float3(0.6f, 0.6f, 0.6f), 0.0f, 0.9f));
    return w;
  };
  const struct {
    const RenderMesh &tray;
    uint64_t version;
    double3 by;
  } steps[] = {{open, 1, {-1, 1, 1}}, {open, 1, {1, 1, 1}},   {open, 1, {1, -1, 1}}, {other, 2, {1, 1, 1}},
               {other, 2, {1, 1, -1}}, {open, 3, {-1, -1, -1}}, {open, 3, {-1, -1, 1}}};
  int step = 0;
  for (const auto &s : steps) {
    uint64_t again = 0, marked = 0;
    int differ = 0;
    for (int k = 0; k < 6; k++) {
      FrameOutputs out[2];
      for (int made = 0; made < 2; made++) {
        /* An even number of mirrors is a turn: compared with the same turn, so only the odd ones use the made mesh. */
        const bool odd = s.by[0] * s.by[1] * s.by[2] < 0.0;
        RenderWorld w = scene(s.tray, s.version, s.by, made == 1 && odd);
        frameAll(&w.camera, w.bounds(), kW, kH, direction(k, 6));
        FrameSettings fs;
        fs.width = kW;
        fs.height = kH;
        fs.backFaces = true;
        fs.outputs.backMask = fs.outputs.depth = fs.outputs.normal = fs.outputs.id = fs.outputs.face = true;
        RenderCache &c = made == 1 ? madeCache : cache;
        if (!checkOk(r.render(c, w, fs, &out[made]), "a frame")) {
          return;
        }
        if (made == 0) {
          FrameOutputs second;
          checkOk(r.render(c, w, fs, &second), "the same frame again");
          again += second.counts.bytesUploaded;
        }
      }
      const gpu::Readback *a[] = {&out[0].display, &out[0].depth, &out[0].normal, &out[0].id, &out[0].face, &out[0].backMask};
      const gpu::Readback *b[] = {&out[1].display, &out[1].depth, &out[1].normal, &out[1].id, &out[1].face, &out[1].backMask};
      for (int i = 0; i < 6; i++) {
        CHECK(a[i]->data.size() > 0 && a[i]->data.size() == b[i]->data.size());
        differ += memcmp(a[i]->data.data(), b[i]->data.data(), a[i]->data.size()) != 0 ? 1 : 0;
      }
      for (uint8_t v : out[0].backMask.data) {
        marked += v != 0 ? 1 : 0;
      }
    }
    printf("mirrored, step %d, scaled by (%g, %g, %g): %d of 36 outputs differ from the mesh made so; %llu pixels of back "
           "faces; the same call again writes %llu bytes\n",
           step++, s.by[0], s.by[1], s.by[2], differ, (unsigned long long)marked, (unsigned long long)again);
    CHECK(differ == 0 && marked > 50 && again == 0);
  }
}

} // namespace

bool runBackFaceCase(const char *which, Renderer &r)
{
  if (strcmp(which, "mirrored") == 0) {
    testMirrored(r);
    return true;
  }
  if (strcmp(which, "back_faces") != 0) {
    return false;
  }
  testBackFaces(r);
  return true;
}

} // namespace rtest
