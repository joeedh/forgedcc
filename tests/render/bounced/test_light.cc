#include "bounced_cases.h"

#include <cmath>
#include <cstdio>

namespace bounced {

using gather::HouseLight;
using gather::RoomLight;

namespace {

bool anywhere(const Pixels &, int)
{
  return true;
}

/* A box of the world. */
struct Room {
  double3 low, high;
  bool has(const double3 &p) const
  {
    return p[0] > low[0] && p[1] > low[1] && p[2] > low[2] && p[0] < high[0] && p[1] < high[1] && p[2] < high[2];
  }
};

/* The most that bounced light adds anywhere in a dark room, and the mean of what it adds elsewhere. */
void darkRoom(Bench &b, const RenderWorld &world, uint32_t size, const Room &dark, double *most, double *lit, int *pixels)
{
  RenderWorld lamps = world;
  lamps.lights.environment.intensity = 0.0f;
  const FrameOutputs on = draw(b, world, frameOf(size, size, true)), off = draw(b, lamps, frameOf(size, size, false));
  const Pixels seen = pixelsOf(world, size, size);
  *most = *lit = 0.0;
  *pixels = 0;
  int others = 0;
  for (int i = 0; i < int(seen.object.size()); i++) {
    if (seen.object[i] < 0) {
      continue;
    }
    const uint32_t x = uint32_t(i) % size, y = uint32_t(i) / size;
    const double3 added = radianceAt(on, x, y) - radianceAt(off, x, y);
    const double light = (added[0] + added[1] + added[2]) / 3.0;
    if (dark.has(seen.place(i))) {
      ++*pixels;
      *most = std::fmax(*most, light);
    }
    else {
      others++;
      *lit += light;
    }
  }
  *lit /= others;
}

} // namespace

void testRooms(Bench &b)
{
  const Judged lamp = judge(b, gather::emptyRoom(RoomLight::Lamp), 512, 384, 400, 4096, anywhere);
  print("a room with a lamp", lamp);
  within("  median", lamp.median, 0.02);
  within("  95% below", lamp.most, 0.08);
  within("  all light", std::fabs(lamp.whole - 1.0), 0.02);
  const Judged window = judge(b, gather::emptyRoom(RoomLight::SkyAndSun), 512, 384, 200, 16384, anywhere);
  print("a room with a window", window);
  within("  median", window.median, 0.04);
  within("  95% below", window.most, 0.15);
  within("  all light", std::fabs(window.whole - 1.0), 0.03);
  const Judged house = judge(b, gather::furnishedHouse(20000), 512, 384, 300, 4096, anywhere);
  print("a furnished house", house);
  within("  median", house.median, 0.05);
  within("  95% of the mean light", house.ofMean, 0.2);
  within("  all light", std::fabs(house.whole - 1.0), 0.05);
}

void testRailings(Bench &b)
{
  int thin = 0;
  const RenderWorld world = railings(&thin);
  const Judged on = judge(b, world, 512, 384, 500, 4096, [&](const Pixels &p, int i) { return p.object[i] >= thin; });
  print("railings of 1 cm", on);
  printPointsAlone(world, 512, 384, thin, 2048);
  const Judged behind = judge(b, world, 512, 384, 300, 4096, [&](const Pixels &p, int i) { return p.object[i] < thin; });
  print("what is behind them", behind);
  within("the railings, median", on.median, 0.05);
  within("  95% below", on.most, 0.3);
  within("  all light", std::fabs(on.whole - 1.0), 0.05);
  within("behind them, median", behind.median, 0.03);
  within("  95% below", behind.most, 0.1);
}

void testBlinds(Bench &b)
{
  int thin = 0;
  const RenderWorld world = blinds(&thin);
  const Judged on = judge(b, world, 512, 384, 500, 4096, [&](const Pixels &p, int i) { return p.object[i] >= thin; });
  print("slats of 3 mm", on);
  printPointsAlone(world, 512, 384, thin, 1024);
  for (const bool edges : {false, true}) {
    print(edges ? "  their edges" : "  their undersides", judge(b, world, 512, 384, 300, 2048, [&](const Pixels &p, int i) {
      return p.object[i] >= thin && (p.seen.points[i].flat[2] > -0.7f) == edges;
    }));
  }
  const Judged behind = judge(b, world, 512, 384, 200, 16384, [&](const Pixels &p, int i) { return p.object[i] < thin; });
  print("what is around them", behind);
  /* Light changes a lot across a slat 2.5 cm deep, which is 3 pixels: half of the error is the library's own. */
  within("the slats, median", on.median, 0.2);
  within("  95% of the mean light", on.ofMean, 0.8);
  within("  all light", std::fabs(on.whole - 1.0), 0.08);
  within("around them, median", behind.median, 0.05);
}

/* A closed dark room beside a lit one, and one outdoors: what is added there must be 0. The camera moves by a pixel at a
 * time, so that the 5 cm walls, 3 pixels wide, fall on points as well as between them; and it looks in at an angle. */
void testWalls(Bench &b)
{
  constexpr uint32_t kSize = 512;
  constexpr double kPixel = 9.0 / kSize, kThick = 0.05;
  const double3 in(0.001, 0.001, 0.001);
  const Room right{double3(kThick / 2, 0.0, 0.0) + in * -1.0 + double3(0.002, 0.002, 0.0), double3(3.999, 3.999, 2.699)};
  const Room outdoor{double3(0.001, 0.001, -0.001), double3(3.999, 3.499, 2.699)};
  double worst = 0.0;
  for (const int view : {0, 1, 2, 4, 5}) {
    RenderWorld rooms = gather::roomsFromAbove(kThick), outdoors = gather::darkRoomOutdoors(kThick);
    for (RenderWorld *w : {&rooms, &outdoors}) {
      if (view < 4) {
        w->camera.world.m[12] += view * kPixel;
        w->camera.world.m[13] += w == &outdoors ? view * kPixel : 0.0;
        continue;
      }
      w->camera.projection = Projection::Perspective;
      w->camera.fovY = 0.7;
      const double x = view == 4 ? 6.0 : -4.0;
      w->camera.world = lookAt({x, -3.0, 10.0}, {0.5, 2.0, 0.5}, {0.0, 0.0, 1.0});
    }
    double most, lit;
    int pixels;
    darkRoom(b, rooms, kSize, right, &most, &lit, &pixels);
    CHECK(pixels > 10000 && lit > 0.01);
    printf("view %d: beside a lit room %.3g%% ", view, 100.0 * most / lit);
    worst = std::fmax(worst, most / lit);
    darkRoom(b, outdoors, kSize, outdoor, &most, &lit, &pixels);
    CHECK(pixels > 10000 && lit > 0.01);
    printf("outdoors %.3g%%\n", 100.0 * most / lit);
    worst = std::fmax(worst, most / lit);
  }
  within("the most bounced light in a dark room, of the mean outside it", worst, 0.0);

  /* The lit side keeps its own right up to the wall. */
  const Judged beside = judge(b, gather::roomsFromAbove(kThick), kSize, kSize, 300, 4096, [&](const Pixels &p, int i) {
    const double3 at = p.place(i);
    return at[0] > -0.1 && at[0] < -kThick / 2 && at[1] > 0.05 && at[1] < 3.95 && at[2] < 2.6;
  });
  print("the lit floor within 7.5 cm of the wall", beside);
  within("  median", beside.median, 0.05);
  within("  95% below", beside.most, 0.15);
}

/* A box whose inside glows evenly: every pixel has one and the same light, in a picture of any size. */
void testSizes(Bench &b)
{
  RenderWorld box = gather::glowingBox(0.5f);
  box.camera.nearClip = 0.001; /* a picture 17 pixels wide and 1 high sees nearly half of all directions */
  const uint32_t sizes[][2] = {{1, 1}, {2, 1}, {1, 3}, {4, 4}, {5, 5}, {3, 7}, {7, 9}, {17, 1}, {33, 21}, {130, 63}, {2, 256}};
  reference::Lut table;
  CHECK(rtest::readLut(*b.renderer, &table));
  for (const auto &size : sizes) {
    const Pixels p = pixelsOf(box, size[0], size[1]);
    const FrameOutputs f = draw(b, box, frameOf(size[0], size[1], true));
    double worst = 0.0;
    for (uint32_t y = 0; y < size[1]; y++) {
      for (uint32_t x = 0; x < size[0]; x++) {
        /* Each surface sends out 1, and half of what comes to it, so 2 arrives from all round; the highlight adds to that. */
        const int pixel = int(y * size[0] + x);
        CHECK(p.object[pixel] == 0);
        const double right = 2.0 + 2.0 * highlightAt(table, box, p, pixel);
        worst = std::fmax(worst, std::fabs(radianceAt(f, x, y)[1] / right - 1.0));
      }
    }
    char what[64];
    snprintf(what, sizeof(what), "%u x %u, the worst pixel", size[0], size[1]);
    within(what, worst, 0.08);
  }
  const Judged odd = judge(b, gather::emptyRoom(RoomLight::Lamp), 203, 149, 300, 4096, anywhere);
  print("a room at 203 x 149", odd);
  within("  median", odd.median, 0.03);
  within("  95% below", odd.most, 0.12);
  /* The right and bottom edges, beyond the last whole square of points. */
  const Judged edge = judge(b, gather::emptyRoom(RoomLight::Lamp), 203, 149, 200, 4096, [](const Pixels &p, int i) {
    return uint32_t(i) % p.width >= p.width - 3 || uint32_t(i) / p.width >= p.height - 3;
  });
  print("  its right and bottom edges", edge);
  within("  median", edge.median, 0.04);
}

/* One object in many materials, some of which glow, against an object for each. */
void testParts(Bench &b)
{
  const RenderWorld apart = gather::inPlace(gather::emptyRoom(RoomLight::Panel, 0.6, 0.5));
  const FrameSettings s = frameOf(320, 240, true);
  const FrameOutputs right = draw(b, apart, s);
  CHECK(!sameBytes(right, draw(b, apart, frameOf(320, 240, false))));
  for (const bool shattered : {false, true}) {
    CHECK(sameBytes(right, draw(b, gather::inOne(apart, shattered), s)));
  }
}

} // namespace bounced
