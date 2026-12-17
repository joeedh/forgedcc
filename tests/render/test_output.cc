/* The readable outputs (render/output/readable.h; renderer pipeline, stage 2a). No GPU.
 *
 *   forgedcc_output_tests id_colors|depth_png
 *
 * - id_colors: the background is black; ids 1 to 64 differ from each other by at least 27 in some channel; ids 1 to
 *   4,096 all differ; a color depends only on its id.
 * - depth_png: white and black are the nearest and farthest depths, the steps between are even, and the background
 *   is transparent black.
 * Exits 0 on success, 1 on a failure. */
#include "forgedcc/render/output/readable.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

using namespace forgedcc::render::output;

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

int channel(uint32_t rgb, int c)
{
  return int((rgb >> (16 - 8 * c)) & 0xff);
}

void testIdColors()
{
  CHECK(idColor(0) == 0);
  int closest = 256;
  for (uint32_t a = 1; a <= 64; a++) {
    for (uint32_t b = a + 1; b <= 64; b++) {
      int apart = 0;
      for (int c = 0; c < 3; c++) {
        apart = std::max(apart, std::abs(channel(idColor(a), c) - channel(idColor(b), c)));
      }
      closest = std::min(closest, apart);
    }
  }
  std::set<uint32_t> colors;
  for (uint32_t id = 1; id <= 4096; id++) {
    colors.insert(idColor(id));
  }
  printf("ids 1 to 64: at least %d apart in some channel; ids 1 to 4096: %d colors; id 1 is #%06x\n", closest,
         int(colors.size()), idColor(1));
  CHECK(closest >= 27);
  CHECK(colors.size() == 4096 && colors.count(0) == 0);

  const uint32_t ids[4] = {0, 7, 3, 7};
  const litestl::util::Vector<uint8_t> rgba = idColorPixels(ids, 4);
  CHECK(rgba.size() == 16);
  for (int i = 0; i < 4; i++) {
    const uint32_t rgb = uint32_t(rgba[i * 4]) << 16 | uint32_t(rgba[i * 4 + 1]) << 8 | rgba[i * 4 + 2];
    CHECK(rgb == idColor(ids[i]) && rgba[i * 4 + 3] == 255);
  }
}

void testDepthPng()
{
  /* 256 depths evenly from 2 to 7, a background pixel, and the ramp again backwards. */
  float depth[513];
  for (int i = 0; i < 256; i++) {
    depth[i] = 2.0f + 5.0f * float(i) / 255.0f;
    depth[512 - i] = depth[i];
  }
  depth[256] = 0.0f;
  const DepthGrey g = depthGrey(depth, 513);
  printf("white at %g, black at %g\n", g.nearDepth, g.farDepth);
  CHECK(g.nearDepth == 2.0f && g.farDepth == 7.0f);
  CHECK(g.pixels.size() == 513 * 2);
  bool even = true;
  for (int i = 0; i < 256; i++) {
    even = even && g.pixels[i * 2] == 255 - i && g.pixels[i * 2 + 1] == 255;
    even = even && g.pixels[(512 - i) * 2] == 255 - i;
  }
  CHECK(even);
  CHECK(g.pixels[256 * 2] == 0 && g.pixels[256 * 2 + 1] == 0);

  const float flat[3] = {0.0f, 4.0f, 4.0f};
  const DepthGrey f = depthGrey(flat, 3);
  CHECK(f.nearDepth == 4.0f && f.farDepth == 4.0f && f.pixels[2] == 255 && f.pixels[4] == 255);
  const float none[2] = {0.0f, 0.0f};
  const DepthGrey e = depthGrey(none, 2);
  CHECK(e.nearDepth == 0.0f && e.farDepth == 0.0f && e.pixels[1] == 0 && e.pixels[3] == 0);
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const char *which = argc > 1 ? argv[1] : "";
  if (strcmp(which, "id_colors") == 0) {
    testIdColors();
  }
  else if (strcmp(which, "depth_png") == 0) {
    testDepthPng();
  }
  else {
    printf("usage: forgedcc_output_tests id_colors|depth_png\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
