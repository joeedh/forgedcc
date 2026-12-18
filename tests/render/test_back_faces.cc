/* render_back_faces (stage 2b of docs/plans/2026-12-17-renderer-pipeline-implementation.md): back faces marked.
 * - A box with its top left out, and one with a face turned over, mark the pixels where rays cast in C++ meet a back
 *   face first (away from edges); the display is magenta exactly where the mask has a whole 2×2 square, and
 *   output::backFacesDrawn counts those pixels.
 * - A closed box, a 1° wedge and a box with T-junctions draw the same display bytes as with back faces hidden. */
#include "test_frame.h"

#include "harness.h"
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

} // namespace

bool runBackFaceCase(const char *which, Renderer &r)
{
  if (strcmp(which, "back_faces") != 0) {
    return false;
  }
  testBackFaces(r);
  return true;
}

} // namespace rtest
