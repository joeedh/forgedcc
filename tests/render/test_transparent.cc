/* The transparent background and the radiance for an `.hdr` file, on WARP or the hardware adapter (see
 * docs/renderer/readable-data.md).
 * - transparent_edge: a slanted edge's alpha against its pixels' true coverage, with MSAA and with 64 samples; the
 *   color of a white surface is white wherever there is any, and 0 where there is none.
 * - transparent_paths: single frames, MSAA, accumulated frames and soft shadows. Laid over the background, the
 *   transparent picture is the opaque one; where a surface covers the whole pixel they are the same bytes, also
 *   with AO, lines, sharpening and back faces marked.
 * - transparent_lines: black outlines stay black in the edge's thinly covered pixels, and sharpening adds no fringe.
 * - transparent_none: an empty picture is 0 everywhere, and so is the color where the 8-bit alpha rounds to 0.
 * - hdr_mean: FrameOutputs::hdr times its scale is the mean radiance on every path, and asking for it changes no byte
 *   of the picture.
 * - hdr_file: random radiance written as a Radiance `.hdr` from halves and from sums, and read back within 1% of each
 *   pixel's largest channel; NaN and values below 0 come back as 0, and those at the limit are counted. */
#include "test_transparent.h"

#include "forgedcc/render/environment.h"
#include "forgedcc/render/output/files.h"
#include "forgedcc/render/testing/meshes.h"
#include "harness.h"
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace forgedcc;
using namespace forgedcc::render;

namespace rtest {

namespace {

constexpr uint32_t kEdgeSize = 64;
constexpr uint32_t kFrame = 128;

bool draw(Renderer &r, const RenderWorld &w, const FrameSettings &s, FrameOutputs *out, const char *label = nullptr)
{
  RenderCache cache(r.device());
  if (!checkOk(r.render(cache, w, s, out), "rendering")) {
    return false;
  }
  if (const char *dir = getenv("FORGEDCC_TEST_OUT"); dir != nullptr && label != nullptr) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.png", dir, label);
    checkOk(output::writeDisplay(path, out->display, true), path);
  }
  return true;
}

const uint8_t *displayAt(const FrameOutputs &out, uint32_t x, uint32_t y)
{
  return out.display.data.data() + (size_t(y) * out.display.width + x) * 4;
}

/* FrameOutputs::hdr's channel @p c, scaled. */
double hdrAt(const FrameOutputs &out, uint32_t x, uint32_t y, int c)
{
  if (out.hdr.bytesPerTexel == 8) {
    return halfAt(out.hdr, x, y, c) * out.hdrScale;
  }
  float v;
  memcpy(&v, out.hdr.data.data() + (size_t(y) * out.hdr.width + x) * 16 + c * 4, 4);
  return double(v) * out.hdrScale;
}

/* average_edge's scene (test_average.cc): a plane that shines 1 and ends in a line 20° from upright, no light. */
RenderWorld edgeWorld(std::vector<double> *coverage)
{
  constexpr double kAngle = 20.0 * 3.14159265358979323846 / 180.0;
  RenderWorld w;
  w.meshes.append(testing::makePlane(1, 10.0f, 10.0f));
  RenderObject plane = object(1, 1, Mat4d::rotation(double3(0, 0, 1), kAngle) * Mat4d::translation(double3(10, 0, 0)),
                              float3(0.0f, 0.0f, 0.0f), 0.0f, 1.0f);
  plane.material.emission = float3(1.0f, 1.0f, 1.0f);
  w.objects.append(plane);
  w.lights.sun.intensity = 0.0f;
  w.lights.environment.intensity = 0.0f;
  w.camera.projection = Projection::Orthographic;
  w.camera.orthoHeight = 4.0;
  w.camera.world = lookAt(double3(0, 0, 10), double3(0, 0, 0), double3(0, 1, 0));
  w.camera.nearClip = 1.0;
  w.camera.farClip = 100.0;
  Mat4d toPlane;
  w.objects[0].world.inverted(&toPlane);
  coverage->resize(size_t(kEdgeSize) * kEdgeSize);
  for (uint32_t y = 0; y < kEdgeSize; y++) {
    for (uint32_t x = 0; x < kEdgeSize; x++) {
      constexpr int kRays = 32;
      int in = 0;
      for (int k = 0; k < kRays * kRays; k++) {
        const Ray ray = pixelRay(w.camera, kEdgeSize, kEdgeSize, x + (k % kRays + 0.5) / kRays,
                                 y + (k / kRays + 0.5) / kRays);
        const double3 q = toPlane.point(ray.origin - ray.direction * (ray.origin[2] / ray.direction[2]));
        in += std::fabs(q[0]) <= 10.0 && std::fabs(q[1]) <= 10.0;
      }
      (*coverage)[size_t(y) * kEdgeSize + x] = double(in) / (kRays * kRays);
    }
  }
  return w;
}

FrameSettings edgeSettings(uint32_t accumulate)
{
  FrameSettings s;
  s.width = s.height = kEdgeSize;
  s.toneMap = ToneMap::Plain;
  s.accumulate = accumulate;
  s.transparent = true;
  return s;
}

void testEdge(Renderer &r)
{
  std::vector<double> coverage;
  const RenderWorld w = edgeWorld(&coverage);
  for (uint32_t n : {1u, 64u}) {
    FrameOutputs out;
    if (!draw(r, w, edgeSettings(n), &out, n == 1 ? "transparent_edge_msaa" : "transparent_edge_64")) {
      return;
    }
    double sum = 0.0, worst = 0.0, flat = 0.0, color = 0.0;
    int edge = 0, wrongZero = 0;
    for (uint32_t y = 0; y < kEdgeSize; y++) {
      for (uint32_t x = 0; x < kEdgeSize; x++) {
        const double c = coverage[size_t(y) * kEdgeSize + x], a = halfAt(out.toneMapped, x, y, 3);
        const double off = std::fabs(a - c);
        const bool partly = c > 0.0 && c < 1.0;
        edge += partly;
        sum += partly ? off : 0.0;
        (partly ? worst : flat) = std::fmax(partly ? worst : flat, off);
        const uint8_t *d = displayAt(out, x, y);
        for (int k = 0; k < 3; k++) {
          const double v = halfAt(out.toneMapped, x, y, k);
          if (a > 0.0) {
            color = std::fmax(color, std::fabs(v - 1.0));
            wrongZero += d[k] != 255;
          }
          else {
            wrongZero += v != 0.0 || d[k] != 0 || d[3] != 0;
          }
        }
        wrongZero += std::abs(d[3] - int(std::lround(a * 255.0))) > 1;
      }
    }
    const double mean = sum / edge;
    printf("%s: %d pixels on the edge, their alpha off by %.4f on average and %.4f at worst, the others' by %.4f; the "
           "color off white by %.5f; %d wrong bytes\n",
           n == 1 ? "4 samples" : "64 accumulated", edge, mean, worst, flat, color, wrongZero);
    CHECK(edge >= 64 && flat <= 1e-3 && color <= 2e-3 && wrongZero == 0);
    if (n == 1) {
      CHECK(worst <= 0.25);
    }
    else {
      /* average_edge's two bounds: no sequence of 64 points is within 0.03 in every pixel. */
      CHECK(mean <= 0.03 && worst <= 0.08);
    }
  }
}

/* The test scene under a bright, even environment, dim enough that the plain tone map cuts nothing. */
RenderWorld pathWorld(bool soft)
{
  RenderWorld w = makeScene();
  w.lights.sun.shadowed = true;
  w.lights.environment.color = float3(0.5f, 0.35f, 0.2f);
  if (soft) {
    w.lights.points[0].shape = LightShape::Sphere;
    w.lights.points[0].radius = 0.3f;
    w.lights.points[0].intensity = 20.0f;
    w.lights.points[0].shadowed = true;
  }
  return w;
}

struct Path {
  const char *name;
  uint32_t samples, accumulate;
  bool soft;
};
constexpr Path kPaths[] = {{"one sample", 1, 1, false},
                           {"4 samples", 4, 1, false},
                           {"7 accumulated", 1, 7, false},
                           {"8 accumulated", 1, 8, false},
                           {"7 with soft shadows", 1, 7, true}};

FrameSettings pathSettings(const Path &p)
{
  FrameSettings s;
  s.width = s.height = kFrame;
  s.toneMap = ToneMap::Plain;
  s.exposure = 0.2f;
  s.samples = p.samples;
  s.accumulate = p.accumulate;
  s.shadowMapSize = 512; /* the pictures are only compared with each other */
  s.pointShadowSize = 128;
  return s;
}

void testPaths(Renderer &r)
{
  for (const Path &p : kPaths) {
    const RenderWorld w = pathWorld(p.soft);
    /* 8 samples with effects take the passes that 7 do. */
    for (int effects = 0; effects < (p.accumulate == 8 ? 1 : 2); effects++) {
      FrameSettings s = pathSettings(p);
      s.outputs.id = s.outputs.depth = true;
      if (effects == 1) {
        s.toneMap = ToneMap::Aces;
        s.exposure = 1.0f;
        s.ao.on = s.outline.on = s.cavity.on = s.sharpen.on = s.backFaces = true;
      }
      FrameOutputs opaque, clear;
      if (!draw(r, w, s, &opaque)) {
        return;
      }
      s.transparent = true;
      char label[64];
      snprintf(label, sizeof(label), "transparent_%u_%u%s%s", p.samples, p.accumulate, p.soft ? "_soft" : "",
               effects ? "_effects" : "");
      if (!draw(r, w, s, &clear, label)) {
        return;
      }
      int whole = 0, partly = 0, none = 0, differ = 0, bad = 0, notOpaque = 0;
      double over = 0.0;
      for (uint32_t y = 0; y < kFrame; y++) {
        for (uint32_t x = 0; x < kFrame; x++) {
          const double a = halfAt(clear.toneMapped, x, y, 3);
          const uint8_t *o = displayAt(opaque, x, y), *t = displayAt(clear, x, y);
          notOpaque += o[3] != 255;
          for (int c = 0; c < 4; c++) {
            const double v = halfAt(clear.toneMapped, x, y, c);
            bad += !(v >= 0.0 && v <= 1.0) || (a == 0.0 && (v != 0.0 || t[c] != 0));
          }
          whole += a == 1.0;
          partly += a > 0.0 && a < 1.0;
          none += a == 0.0;
          /* Sharpening reads the neighbours, whose color is another where they are partly covered. */
          bool compare = a == 1.0;
          for (int k = 0; compare && effects == 1 && k < 4; k++) {
            const int nx = int(x) + (k == 0) - (k == 1), ny = int(y) + (k == 2) - (k == 3);
            compare = nx < 0 || ny < 0 || nx >= int(kFrame) || ny >= int(kFrame) ||
                      halfAt(clear.toneMapped, uint32_t(nx), uint32_t(ny), 3) == 1.0;
          }
          differ += compare && memcmp(o, t, 4) != 0;
          if (effects == 0) {
            for (int c = 0; c < 3; c++) {
              const double background = double(w.lights.environment.color[c]) * s.exposure;
              const double laid = halfAt(clear.toneMapped, x, y, c) * a + background * (1.0 - a);
              over = std::fmax(over, std::fabs(laid - halfAt(opaque.toneMapped, x, y, c)));
            }
          }
        }
      }
      const bool data = opaque.id.data.size() == clear.id.data.size() &&
                        memcmp(opaque.id.data.data(), clear.id.data.data(), clear.id.data.size()) == 0 &&
                        memcmp(opaque.depth.data.data(), clear.depth.data.data(), clear.depth.data.size()) == 0;
      printf("%s%s: %d pixels covered, %d partly, %d empty; %d of the covered differ from the opaque picture, which "
             "has %d pixels with another alpha than 1; %d values out of range; laid over the background, off by %.5f\n",
             p.name, effects ? ", with the effects" : "", whole, partly, none, differ, notOpaque, bad, over);
      CHECK(whole > 1000 && none > 1000 && (partly > 50) == (p.samples * p.accumulate > 1));
      CHECK(differ == 0 && bad == 0 && notOpaque == 0 && data && over <= 1e-3);
    }
  }
}

void testLines(Renderer &r)
{
  std::vector<double> coverage;
  const RenderWorld w = edgeWorld(&coverage);
  FrameSettings s = edgeSettings(64);
  s.outline.on = true;
  s.outline.strength = 1.0f;
  s.outline.width = 8.0f; /* a pixel at this height */
  FrameOutputs lined;
  if (!draw(r, w, s, &lined, "transparent_lines")) {
    return;
  }
  /* Every sample in a pixel covered by less than half lies within a pixel of the edge: in the line, so black. */
  double brightest = 0.0;
  int thin = 0, white = 0;
  for (uint32_t y = 1; y + 1 < kEdgeSize; y++) {
    for (uint32_t x = 1; x + 1 < kEdgeSize; x++) {
      const double a = halfAt(lined.toneMapped, x, y, 3), v = halfAt(lined.toneMapped, x, y, 0);
      if (a > 0.0 && a < 0.5) {
        thin++;
        brightest = std::fmax(brightest, v);
      }
      white += a == 1.0 && v > 0.99;
    }
  }
  printf("black outlines: %d pixels covered by less than half, the brightest %.4f; %d white ones inside\n", thin,
         brightest, white);
  CHECK(thin > 20 && brightest <= 0.01 && white > 1000);

  /* The sharpened picture against the same sum in C++ from the picture without it: a neighbour counts by its alpha, so
   * the black of an empty pixel brightens nothing. A band darker than the rest, a pixel and a half wide, lies along the
   * edge: on an even surface, keeping to the neighbours' range would hide the difference. */
  RenderWorld band = w;
  band.objects[0].material.emission = float3(0.2f, 0.2f, 0.2f);
  RenderObject inner = band.objects[0];
  inner.id = 10;
  inner.source = 1010;
  inner.world = inner.world * Mat4d::translation(double3(1.5 * 4.0 / kEdgeSize, 0.0, 0.01));
  inner.material.emission = float3(0.3f, 0.3f, 0.3f);
  band.objects.append(inner);
  for (uint32_t n : {1u, 7u}) {
    const FrameSettings soft = edgeSettings(n);
    FrameSettings sharp = soft;
    sharp.sharpen.on = true;
    sharp.sharpen.strength = 1.0f;
    FrameOutputs before, after;
    if (!draw(r, band, soft, &before) || !draw(r, band, sharp, &after)) {
      return;
    }
    int edge = 0, alpha = 0, worst = 0;
    for (uint32_t y = 1; y + 1 < kEdgeSize; y++) {
      for (uint32_t x = 1; x + 1 < kEdgeSize; x++) {
        const uint8_t *c = displayAt(before, x, y), *got = displayAt(after, x, y);
        const uint8_t *around[4] = {displayAt(before, x - 1, y), displayAt(before, x + 1, y),
                                    displayAt(before, x, y - 1), displayAt(before, x, y + 1)};
        alpha += got[3] != c[3];
        bool open = false;
        for (int k = 0; k < 3; k++) {
          double sum = 0.0, lo = c[k], hi = c[k];
          for (const uint8_t *t : around) {
            const double v = c[k] + (t[k] - c[k]) * (t[3] / 255.0);
            open = open || t[3] < 255;
            sum += v;
            lo = std::min(lo, v);
            hi = std::max(hi, v);
          }
          const double want = std::clamp(2.0 * c[k] - 0.25 * sum, lo, hi);
          worst = std::max(worst, int(std::lround(std::fabs(got[k] - want))));
        }
        edge += open && c[3] > 0;
      }
    }
    printf("sharpened, %u samples: off by %d of 255 at worst, %d pixels beside an open one; %d alphas changed\n",
           n == 1 ? 4u : n, worst, edge, alpha);
    CHECK(worst <= 1 && edge > 60 && alpha == 0);
  }
}

/* A strip 0.006 of a pixel wide, so that some pixels are covered in 1 of 512 samples: their 8-bit alpha is 0. */
void testThin(Renderer &r)
{
  std::vector<double> coverage;
  RenderWorld w = edgeWorld(&coverage);
  w.meshes[0] = testing::makePlane(1, 0.003f * 4.0f / float(kEdgeSize), 10.0f);
  w.objects[0].world = Mat4d::rotation(double3(0, 0, 1), 20.0 * 3.14159265358979323846 / 180.0);
  FrameSettings s = edgeSettings(512);
  s.outputs.hdr = true;
  FrameOutputs out;
  if (!draw(r, w, s, &out)) {
    return;
  }
  int thin = 0, shown = 0, wrong = 0;
  for (uint32_t y = 0; y < kEdgeSize; y++) {
    for (uint32_t x = 0; x < kEdgeSize; x++) {
      const double a = hdrAt(out, x, y, 3);
      const uint8_t *d = displayAt(out, x, y);
      thin += a > 0.0 && a < 0.5 / 255.0;
      shown += d[3] > 0;
      wrong += d[3] == 0 ? d[0] != 0 || d[1] != 0 || d[2] != 0 : d[0] != 255;
    }
  }
  printf("a strip of 0.006 pixels: %d pixels covered by less than half of 1/255, %d by more; %d with a wrong color\n",
         thin, shown, wrong);
  CHECK(thin > 0 && shown > 0 && wrong == 0);
}

void testNone(Renderer &r)
{
  RenderWorld w = pathWorld(false);
  for (RenderObject &o : w.objects) {
    o.visible = false;
  }
  for (const Path &p : kPaths) {
    if (p.soft) {
      continue;
    }
    FrameSettings s = pathSettings(p);
    s.transparent = s.outline.on = s.cavity.on = s.sharpen.on = s.ao.on = true;
    FrameOutputs out;
    if (!draw(r, w, s, &out)) {
      return;
    }
    int set = 0;
    for (int i = 0; i < int(out.display.data.size()); i++) {
      set += out.display.data[i] != 0;
    }
    printf("%s of nothing: %d bytes aren't 0\n", p.name, set);
    CHECK(out.display.data.size() == size_t(kFrame) * kFrame * 4 && set == 0);
  }
}

void testHdr(Renderer &r)
{
  for (const Path &p : kPaths) {
    const RenderWorld w = pathWorld(p.soft);
    FrameSettings s = pathSettings(p);
    FrameOutputs without, with;
    if (!draw(r, w, s, &without)) {
      return;
    }
    s.outputs.hdr = true;
    if (!draw(r, w, s, &with)) {
      return;
    }
    /* The plain tone map only multiplies by the exposure, as nothing here reaches 1 but highlights. */
    double worst = 0.0;
    int compared = 0;
    for (uint32_t y = 0; y < kFrame; y++) {
      for (uint32_t x = 0; x < kFrame; x++) {
        for (int c = 0; c < 3; c++) {
          const double shown = halfAt(with.toneMapped, x, y, c);
          if (shown < 0.999) {
            compared++;
            worst = std::fmax(worst, std::fabs(hdrAt(with, x, y, c) * s.exposure - shown));
          }
        }
      }
    }
    const bool same = without.display.data.size() == with.display.data.size() &&
                      memcmp(without.display.data.data(), with.display.data.data(), with.display.data.size()) == 0 &&
                      memcmp(without.toneMapped.data.data(), with.toneMapped.data.data(),
                             with.toneMapped.data.size()) == 0;
    printf("%s: the radiance off by %.6f in %d values; the picture %s\n", p.name, worst, compared,
           same ? "the same bytes" : "differs");
    CHECK(same && compared > 40000 && worst <= 5e-4);
  }
}

/* Flat scanlines (under 8 pixels) and run-length ones, from halves and from sums of 5 samples. */
void testFile()
{
  for (uint32_t width : {5u, 200u}) {
    for (uint32_t texel : {8u, 16u}) {
      const uint32_t height = 40;
      const float scale = texel == 16 ? 0.2f : 1.0f;
      gpu::Readback b;
      b.width = width;
      b.height = height;
      b.bytesPerTexel = texel;
      b.data.resize(int(width * height * texel));
      std::vector<float> want;
      uint32_t random = 12345;
      for (uint32_t i = 0; i < width * height; i++) {
        for (int c = 0; c < 4; c++) {
          random = random * 1664525u + 1013904223u;
          /* From 2^-10 to 2^10; the first pixels are the odd ones. */
          float v = std::exp2(float(random >> 12) / float(1u << 20) * 20.0f - 10.0f);
          v = i == 0 ? -v : i == 1 ? NAN : i == 2 ? INFINITY : i == 3 ? 65200.0f : i == 4 ? 0.0f : v;
          if (c < 3) {
            want.push_back(i < 2 ? 0.0f : i == 2 ? kHalfMax : v);
          }
          const float stored = v / scale;
          const uint16_t h = floatToHalf(stored);
          memcpy(&b.data[int(i * texel + c * texel / 4)], texel == 16 ? (const void *)&stored : &h, texel / 4);
        }
      }
      uint64_t limited = 0;
      const coredcc::Status s = output::writeHdr("hdr_file.hdr", b, scale, &limited);
      const auto image = readHdrFile("hdr_file.hdr");
      CHECK(s.ok() && image.ok());
      if (!s.ok() || !image.ok()) {
        return;
      }
      CHECK(image->width == width && image->height == height);
      double worst = 0.0;
      for (size_t i = 0; i < want.size(); i += 3) {
        const double largest = std::max({want[i], want[i + 1], want[i + 2]});
        for (int c = 0; c < 3; c++) {
          const double off = std::fabs(double(image->rgb[int(i) + c]) - want[i + c]);
          worst = std::max(worst, largest > 0.0 ? off / largest : off);
        }
      }
      printf("%u wide, %u bytes a texel: off by %.3f%% of the largest channel at worst; %d pixels at the limit\n",
             width, texel, worst * 100.0, int(limited));
      CHECK(worst <= 0.01 && limited == 3);
    }
  }
  gpu::Readback none;
  uint64_t limited = 0;
  CHECK(!output::writeHdr("hdr_file.hdr", none, 1.0f, &limited).ok());
}

/* FNV-1a over the bytes of transparent frames with AO and outlines: one sample, 16, and 16 with a soft shadow. Run by
 * hand on two builds, to see that a change leaves these frames alone. */
uint64_t hashOfFrames(Renderer &r)
{
  uint64_t h = 0xcbf29ce484222325ull;
  for (int kind = 0; kind < 3; kind++) {
    RenderWorld w = makeScene();
    if (kind == 2) {
      PointLight ball;
      ball.position = double3(1.0, -1.5, 3.0);
      ball.shape = LightShape::Sphere;
      ball.radius = 0.3f;
      ball.intensity = 20.0f;
      ball.shadowed = true;
      w.lights.points.append(ball);
    }
    FrameSettings s;
    s.width = s.height = kFrame;
    s.accumulate = kind == 0 ? 1 : 16;
    s.transparent = s.ao.on = s.outline.on = true;
    s.outputs.hdr = true;
    FrameOutputs out;
    if (!draw(r, w, s, &out)) {
      return 0;
    }
    for (const gpu::Readback *b : {&out.display, &out.toneMapped, &out.hdr}) {
      for (size_t i = 0; i < b->data.size(); i++) {
        h = (h ^ b->data[int(i)]) * 0x100000001b3ull;
      }
    }
  }
  return h;
}

} // namespace

bool runTransparentCase(const char *which, Renderer &r)
{
  if (strcmp(which, "transparent_edge") == 0) {
    testEdge(r);
  }
  else if (strcmp(which, "transparent_paths") == 0) {
    testPaths(r);
  }
  else if (strcmp(which, "transparent_lines") == 0) {
    testLines(r);
  }
  else if (strcmp(which, "transparent_none") == 0) {
    testNone(r);
    testThin(r);
  }
  else if (strcmp(which, "hdr_mean") == 0) {
    testHdr(r);
  }
  else if (strcmp(which, "hdr_file") == 0) {
    testFile();
  }
  else if (strcmp(which, "transparent_hash") == 0) {
    printf("hash %016llx\n", (unsigned long long)hashOfFrames(r));
  }
  else {
    return false;
  }
  return true;
}

} // namespace rtest
