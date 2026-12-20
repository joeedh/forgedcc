/* Where the cut view's pixels are, against rays worked out in C++ (cut_view/parts.h): ids, isCut, depths and normals. */
#include "parts.h"

#include <algorithm>

namespace cutview {

namespace {

std::vector<Part> caseAndLid()
{
  std::vector<Part> p = {tray("Case", {-1.2, -0.8, 0}, {1.2, 0.8, 0.9}, 0.12),
                         box("Lid", {-1.2, -0.8, 0.9}, {1.2, 0.8, 1.05}),
                         hollow("Tank", {-0.5, -0.3, -0.3}, {0.5, 0.3, 0.2}, 0.06),
                         box("Wedge", {-0.4, -0.6, 0.3}, {0.3, 0.6, 0.7})};
  p[2].move = double3(0.3, 0.1, 0.5);
  p[2].turn = double3(0, 0, 0.5);
  p[3].turn = double3(0.4, 0, 0);
  p[3].scale = double3(1.3, 0.8, 0.7);
  return p;
}

} // namespace

/* Four planes and five views: every pixel shows what the rays near it meet, at their depth. */
void testRays()
{
  const std::vector<Part> parts = caseAndLid();
  Host h;
  if (!addAll(h, parts)) {
    return;
  }
  const Plane planes[] = {{{0, 0.05, 0}, {0, -1, 0}},
                          {{0.1, 0, 0.5}, {0.3, -2, 0.4}},
                          {{0, 0, 0.55}, {0, 0, 1}},
                          {{0.2, 0.1, 0.4}, {1, 1, 1}}};
  for (const Plane &p : planes) {
    for (const char *view : {"front", "iso", "right", "top", "bottom", ""}) {
      RenderSettings s = dataSettings(160, 120);
      s.view = view;
      s.picture = false;
      setPlane(&s, p);
      const RenderResult r = draw(h, s, view);
      const Compared c = compare(h, r, parts, &p);
      print(view, c);
      CHECK(c.wrong == 0 && c.stray == 0 && c.inside > c.pixels / 2);
      CHECK(c.worst < 1.0 / 64 && c.worstNormal < 1e-3);
    }
  }
}

namespace {

/* Cuts @p parts and looks for gaps: testGaps. */
void lookForGaps(const char *what, const std::vector<Part> &parts, bool overlapping)
{
  Host h;
  if (!addAll(h, parts)) {
    return;
  }
  for (const Part &p : parts) {
    paint(h, p.name, 0.0, 0.0, 1.0);
  }
  const Plane planes[] = {{{0, 0.05, 0}, {0, -1, 0}}, {{0.1, 0, 0.5}, {0.3, -2, 0.4}}};
  const double3 eyes[] = {{0.4, -4, 1.2}, {3, -3, 2.5}, {-5, -1.1, 0.9}, {0.5, -2.5, 3.5}};
  const struct {
    int width, height, samples, accumulate;
  } sizes[] = {{61, 47, 4, 1}, {160, 120, 1, 1}, {160, 120, 4, 1}, {333, 250, 4, 1}, {160, 120, 4, 16}};
  int checked = 0, among = 0, open = 0, mixed = 0, big = 0, worst = 0;
  for (const Plane &p : planes) {
    for (const double3 &eye : eyes) {
      for (const auto &size : sizes) {
        RenderSettings s = dataSettings(size.width, size.height);
        s.samples = size.samples;
        s.accumulate = size.accumulate;
        s.transparent = true;
        s.toneMap = "plain";
        s.lightsFrom = "settings";
        s.sunIntensity = 0.0;
        s.environmentColor = double3(1, 1, 1);
        s.environmentIntensity = 0.5;
        s.cut.color = s.cut.overlapColor = double3(1, 0, 0);
        s.lookFrom(eye[0], eye[1], eye[2], 0.0, 0.0, 0.5);
        setPlane(&s, p);
        const RenderResult r = draw(h, s, "gaps");
        if (r.displayPixels.size() == 0) {
          return;
        }
        const auto camera = cameraOf(r);
        std::vector<int> kinds(size_t(size.width * size.height));
        for (int y = 0; y < size.height; y++) {
          for (int x = 0; x < size.width; x++) {
            const Hit hit = cast(parts, &p, forgedcc::render::pixelRay(camera, uint32_t(size.width),
                                                                      uint32_t(size.height), x + 0.5, y + 0.5));
            kinds[size_t(y * size.width + x)] = hit.part < 0 ? -1 : hit.kind;
          }
        }
        /* Whether rays all over the pixel and its neighbours' near halves meet something, or cut faces only: a detail
         * thinner than a pixel can pass between the 9 rays. */
        auto dense = [&](int x, int y, bool cut) {
          for (int k = 0; k < 41 * 41; k++) {
            const Hit hit = cast(parts, &p, forgedcc::render::pixelRay(camera, uint32_t(size.width),
                                                                      uint32_t(size.height), x - 0.5 + (k % 41) / 20.0,
                                                                      y - 0.5 + (k / 41) / 20.0));
            if (hit.part < 0 || (cut && hit.kind == 0)) {
              return false;
            }
          }
          return true;
        };
        for (int y = 1; y + 1 < size.height; y++) {
          for (int x = 1; x + 1 < size.width; x++) {
            bool hit = true, cut = true;
            for (int k = 0; k < 9; k++) {
              const int kind = kinds[size_t((y + k / 3 - 1) * size.width + x + k % 3 - 1)];
              hit = hit && kind >= 0, cut = cut && kind > 0;
            }
            if (hit) {
              checked++;
              if (channel(r, x, y, 3) != 255 && dense(x, y, false)) {
                open++;
                big += channel(r, x, y, 3) < 190;
                printf("%dx%d, %d samples, %d accumulated, eye (%g, %g, %g): %d of 255 covered at %d, %d\n", size.width,
                       size.height, size.samples, size.accumulate, eye[0], eye[1], eye[2], channel(r, x, y, 3), x, y);
              }
            }
            if (cut) {
              among++;
              const int blue = channel(r, x, y, 2);
              if (blue > 70 && dense(x, y, true)) {
                mixed++;
                big += blue > 130;
                printf("%dx%d, %d samples, %d accumulated, eye (%g, %g, %g): blue %d at %d, %d\n", size.width, size.height,
                       size.samples, size.accumulate, eye[0], eye[1], eye[2], blue, x, y);
              }
              else if (blue <= 70) {
                worst = std::max(worst, blue);
              }
            }
          }
        }
      }
    }
  }
  printf("%s: %d pixels, %d of them not wholly covered; %d among cut faces, %d with blue in them; the others have at most %d of 255\n",
         what, checked, open, among, mixed, worst);
  CHECK(checked > 100000 && among > 25000 && big == 0 && open + mixed <= (overlapping ? checked / 20000 : 0));
}

} // namespace

/* Gaps between cut faces and the sides they close, and along overlaps: with the background left out, a pixel that every
 * ray near it hits must be covered wholly, and one among cut faces must show nothing of the parts, which are blue. At
 * several sizes and cameras, with 1 and 4 samples and accumulated. Without overlaps there are none. Where another
 * object's outline crosses a face's edge, the face has a corner there that the side next to it hasn't, and a single sample
 * can fall between them: 3 in 157,820 pixels when this was written. */
void testGaps()
{
  std::vector<Part> parts = caseAndLid();
  parts.push_back(box("Pin", {-0.9, -0.5, 0.05}, {-0.6, 0.4, 1.4}));
  parts[4].turn = double3(0.3, 0, 0);
  lookForGaps("apart or touching", {parts[0], parts[1], parts[2]}, false);
  lookForGaps("overlapping", parts, true);
}

/* 1 km from the origin, by the matrix and in the mesh itself; 5 mm across; and both. */
void testFar()
{
  const struct {
    const char *what;
    double size;
    double3 move, inMesh;
  } places[] = {{"1 km away, by the matrix", 1.0, {1000, -600, 300}, {0, 0, 0}},
                {"1 km away, in the mesh", 1.0, {0, 0, 0}, {1000, -600, 300}},
                {"5 mm across", 0.002, {0, 0, 0}, {0, 0, 0}},
                {"5 mm across, 1 km away", 0.002, {1000, -600, 300}, {0, 0, 0}}};
  for (const auto &place : places) {
    std::vector<Part> parts = caseAndLid();
    for (Part &p : parts) {
      p.scale = p.scale * place.size;
      p.move = p.move * place.size + place.move;
      p.inMesh = place.inMesh;
      if (place.inMesh[0] != 0.0) {
        p.turn = double3(0, 0, 0), p.scale = double3(1, 1, 1);
        p.move = p.move * 0.9; /* else the tops of Tank and Wedge are one plane */
      }
    }
    Host h;
    if (!addAll(h, parts)) {
      return;
    }
    const double3 at = place.move + place.inMesh;
    const Plane planes[] = {{at + double3(0, 0.05, 0.4) * place.size, {0, -1, 0}},
                            {at + double3(0.1, 0, 0.5) * place.size, {0.3, -2, 0.4}}};
    for (const Plane &p : planes) {
      for (const char *view : {"front", ""}) {
        RenderSettings s = dataSettings(160, 120);
        s.view = view;
        s.picture = false;
        setPlane(&s, p);
        const RenderResult r = draw(h, s, place.what);
        printWarnings(place.what, r);
        const Compared c = compare(h, r, parts, &p);
        print(place.what, c);
        CHECK(c.wrong == 0 && c.stray == 0 && c.cut > 300 && r.warningCount() == 0);
        CHECK(c.worst < 1.0 / 32 && c.worstNormal < 1e-3);
      }
    }
  }
}

/* A mirrored object's cut face shows. What the rest of it shows is printed and not judged: a mirrored object is drawn
 * inside out, cut or not, which is a fault of its own (docs/plans/2026-12-19-cut-view.md, "What can go wrong"). */
void testMirrored()
{
  std::vector<Part> parts = {tray("Case", {-1.2, -0.8, 0}, {1.0, 0.8, 0.9}, 0.12),
                             box("Block", {-0.5, -0.5, 0.2}, {0.2, 0.5, 0.6})};
  for (Part &p : parts) {
    p.scale = double3(-1, 1, 1);
  }
  Host h;
  if (!addAll(h, parts)) {
    return;
  }
  RenderSettings s = dataSettings(160, 120);
  s.picture = false;
  const Compared whole = compare(h, draw(h, s, "mirrored, whole"), parts, nullptr);
  print("mirrored, whole", whole);
  const Plane planes[] = {{{0, 0.05, 0}, {0, -1, 0}}, {{0.1, 0, 0.5}, {0.3, -2, 0.4}}};
  for (const Plane &p : planes) {
    setPlane(&s, p);
    const Compared c = compare(h, draw(h, s, "mirrored, cut"), parts, &p);
    print("mirrored, cut", c);
    printf("cut faces that should show and don't: %d\n", c.cutWrong);
    CHECK(c.cut > 300 && c.cutWrong == 0);
  }
}

} // namespace cutview
