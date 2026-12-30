#include "gather_cases.h"

namespace forgedcc::render::gather {

namespace {

constexpr int kThreads = 8;

/* The picture that the plan's section 2 and stage 0 judged. 95 and the 128 points across share no factor, so the places
 * are spread. The tests that ctest runs take half the paths and a quarter of the places of the runs by hand (`long`), or
 * half of the places where a few beside a small panel get much of the light. */
constexpr uint32_t kWidth = 512, kHeight = 384;
constexpr int kEvery = 95, kEveryPanel = 47, kEveryLong = 25;
/* How far the camera moves from one view to the next, where a test takes the mean of several. */
constexpr double kStep = 0.0137;

void addShare(const Judged &one, int views, Judged *sum)
{
  sum->median += one.median / views;
  sum->most += one.most / views;
  sum->whole += one.whole / views;
  sum->noiseMedian += one.noiseMedian / views;
  sum->noiseMost += one.noiseMost / views;
}

/**
 * Judges @p world: @p median and @p most (95% are below) are shares of all light at a point, and `whole` is how far
 * all the light together may be off. The reference is random too. What it is off by itself, by its two halves, is
 * added to the limits. With several @p views, the camera moves a little and the errors are their means.
 */
struct Limits {
  double median, most, whole;
};
void judged(const char *name, const RenderWorld &world, int paths, bool aimed, const Limits &limits, int views = 1,
            int every = kEvery)
{
  Judged j;
  j.whole = 0.0;
  for (int view = 0; view < views; view++) {
    RenderWorld w = world;
    w.camera.world.m[12] += kStep * view;
    const Traced traced(w);
    const Gathered g = gathered(w, kWidth, kHeight);
    const Judged one = Reference(traced.scene(), g, every, paths, aimed, kThreads).judge(g);
    CHECK(one.places > 100);
    addShare(one, views, &j);
  }
  printf("%s, reference's own %.2g%% and %.2g%%, ", name, 100.0 * j.noiseMedian, 100.0 * j.noiseMost);
  within("median", j.median, limits.median + j.noiseMedian);
  within("  95% below", j.most, limits.most + j.noiseMost);
  within("  in all", std::fabs(j.whole - 1.0), limits.whole);
}

/* The errors of the plan's section 2. */
const Limits kSky{0.032, 0.15, 0.03}, kSkyAndSun{0.043, 0.14, 0.03}, kLamp{0.014, 0.054, 0.03};

/* Three kinds of lamps with a size in one closed room, and a sun as wide as a hand through a window. */
RenderWorld sizedLamps()
{
  RenderWorld w = emptyRoom(RoomLight::Lamp);
  PointLight l = w.lights.points[0];
  w.lights.points.clear();
  l.shape = LightShape::Rectangle;
  l.position = double3(4.5, 1.2, 2.6);
  l.intensity = 3.0f;
  l.right = float3(0.4f, 0.0f, 0.0f);
  l.up = float3(0.0f, 0.2f, 0.0f);
  w.lights.points.append(l);
  l.shape = LightShape::Disc;
  l.position = double3(5.9, 3.5, 1.5);
  l.right = float3(0.0f, 0.3f, 0.0f);
  l.up = float3(0.0f, 0.0f, 0.3f);
  l.intensity = 2.0f;
  w.lights.points.append(l);
  l.shape = LightShape::Sphere;
  l.position = double3(2.0, 3.0, 1.0);
  l.radius = 0.15f;
  l.intensity = 8.0f;
  w.lights.points.append(l);
  l.position = double3(3.0, 1.5, 2.2);
  l.direction = float3(0.3f, 0.2f, -1.0f);
  l.spotAngle = 1.0f;
  l.spotBlend = 0.5f;
  l.intensity = 20.0f;
  w.lights.points.append(l);
  return w;
}

} // namespace

void testWindows()
{
  judged("window, sky", emptyRoom(RoomLight::Sky), 4096, true, kSky);
  judged("window, sky and sun", emptyRoom(RoomLight::SkyAndSun), 4096, true, kSkyAndSun);
  judged("closed, lamp", emptyRoom(RoomLight::Lamp), 2048, true, kLamp);
}

/* A room lit by a glowing panel alone, set into the ceiling. */
void testPanels()
{
  judged("panel 1.2 m, reference without aimed rays", emptyRoom(RoomLight::Panel, 1.2), 4096, false, {0.02, 0.07, 0.03}, 1,
         kEveryPanel);
  judged("panel 1.2 m", emptyRoom(RoomLight::Panel, 1.2), 1024, true, {0.02, 0.07, 0.03}, 1, kEveryPanel);
  judged("panel 0.6 m", emptyRoom(RoomLight::Panel, 0.6), 1024, true, {0.03, 0.10, 0.05}, 1, kEveryPanel);
  judged("panel 0.3 m", emptyRoom(RoomLight::Panel, 0.3), 2048, true, {0.05, 0.15, 0.1}, 1, kEveryPanel);
}

/* The same panels 1 cm below the ceiling. The strip of ceiling around one gets most of the light, and is narrower than
 * the distance between two points, so the limits are wider. */
void testHanging()
{
  judged("hanging panel 1.2 m", emptyRoom(RoomLight::Panel, 1.2, 0.01), 1024, true, {0.03, 0.10, 0.05}, 1, kEveryPanel);
  judged("hanging panel 0.6 m", emptyRoom(RoomLight::Panel, 0.6, 0.01), 2048, true, {0.04, 0.15, 0.1}, 1, kEveryPanel);
  judged("hanging panel 0.3 m", emptyRoom(RoomLight::Panel, 0.3, 0.01), 2048, true, {0.08, 0.30, 0.15}, 1, kEveryPanel);
}

/* Panels of 0.1 m. The strip of ceiling beside one is very bright, and few rays find it. A single picture's light is up to
 * 11% off in all, to either side, and a reference of 8,192 paths a point mostly misses the strip, so it is too dark
 * without looking noisy. All the light of two views tells whether any is lost or made up; the long test judges the points of
 * four. */
constexpr int kSmallViews = 4;

void testSmallPanels()
{
  for (const double gap : {0.0, 0.01}) {
    double got = 0.0, right = 0.0;
    for (int view = 0; view < 2; view++) {
      RenderWorld w = emptyRoom(RoomLight::Panel, 0.1, gap);
      w.camera.world.m[12] += kStep * view;
      const Traced traced(w);
      const Gathered g = gathered(w, kWidth, kHeight);
      const Reference reference(traced.scene(), g, 5, 64, true, kThreads);
      for (int k = 0; k < int(reference.places().size()); k++) {
        got += lightAt(g, reference.places()[k]);
        right += meanOf(reference.light(k));
      }
    }
    printf("panel 0.1 m, %s: ", gap > 0.0 ? "hanging" : "in the ceiling");
    within("all light", std::fabs(got / right - 1.0), 0.05);
  }
}

/* Lights with a size, against paths that find them by chance alone. */
void testSizedLamps()
{
  judged("a panel, a disc, a sphere and a sphere with a cone", sizedLamps(), 4096, false, {0.02, 0.08, 0.03});
  RenderWorld wide = emptyRoom(RoomLight::SkyAndSun);
  wide.lights.sun.angle = 0.3f;
  judged("a wide sun", wide, 4096, true, kSkyAndSun);
}

namespace {

/* A world with every length @p times as long, that looks the same. */
RenderWorld scaled(RenderWorld w, double times)
{
  const Mat4d scale = Mat4d::scaling(double3(times, times, times));
  const auto placed = [&](Mat4d *m) {
    for (int k = 12; k < 15; k++) {
      m->m[k] *= times;
    }
  };
  for (RenderObject &o : w.objects) {
    o.world = scale * o.world;
  }
  for (PointLight &l : w.lights.points) {
    l.position = l.position * times;
    l.intensity *= float(times * times);
  }
  placed(&w.camera.world);
  w.camera.nearClip *= times;
  w.camera.farClip *= times;
  w.camera.orthoHeight *= times;
  return w;
}

} // namespace

/* The same room in metres and in millimetres, in perspective and from above without it. The metres' reference judges
 * both. Rounding moves a few hits to other cells, so the errors are others, but no larger. */
void testUnits()
{
  constexpr int kShifts = 1;
  for (const bool above : {false, true}) {
    Judged sums[2];
    for (int shift = 0; shift < kShifts; shift++) {
      RenderWorld metres = above ? roomsFromAbove(0.1) : emptyRoom(RoomLight::Lamp);
      metres.camera.world.m[12] += kStep * shift;
      const Traced traced(metres);
      const Gathered g = gathered(metres, kWidth, kHeight), h = gathered(scaled(metres, 1000.0), kWidth, kHeight);
      const Reference reference(traced.scene(), g, kEvery, 3072, true, kThreads);
      for (const bool small : {false, true}) {
        const Judged j = reference.judge(small ? h : g);
        addShare(j, kShifts, &sums[small ? 1 : 0]);
      }
      int apart = 0;
      for (int i = 0; i < int(g.points.size()); i++) {
        apart += (g.points[i].triangle < 0) != (h.points[i].triangle < 0) ? 1 : 0;
      }
      CHECK(apart == 0);
    }
    for (const Judged &j : sums) {
      printf("%s, %s: ", above ? "orthographic" : "perspective", &j == sums ? "metres" : "millimetres");
      within("median", j.median, kLamp.median + j.noiseMedian);
      within("  95% below", j.most, kLamp.most + j.noiseMost);
    }
  }
}

/* A furnished house. */
void testHouse()
{
  judged("house, one lamp", furnishedHouse(30000), 2048, true, {0.03, 0.2, 0.03});
  judged("house, six lamps", furnishedHouse(30000, HouseLight::SunAndSixLamps), 1024, true, {0.03, 0.2, 0.03});
}

/* With ten times the paths and more, so that the reference hides little: by hand, about 14 minutes. */
void testLongRooms()
{
  judged("window, sky", emptyRoom(RoomLight::Sky), 81920, true, kSky, 1, kEveryLong);
  judged("window, sky and sun", emptyRoom(RoomLight::SkyAndSun), 81920, true, kSkyAndSun, 1, kEveryLong);
  judged("closed, lamp", emptyRoom(RoomLight::Lamp), 40960, true, kLamp, 1, kEveryLong);
  judged("panel 0.1 m", emptyRoom(RoomLight::Panel, 0.1), 32768, true, {0.08, 0.25, 0.2}, kSmallViews, kEveryLong);
  judged("hanging panel 0.1 m", emptyRoom(RoomLight::Panel, 0.1, 0.01), 32768, true, {0.15, 0.50, 0.3}, kSmallViews, kEveryLong);
  judged("house, one lamp", furnishedHouse(30000), 16384, true, {0.03, 0.2, 0.03}, 1, kEveryLong);
  judged("house, six lamps", furnishedHouse(30000, HouseLight::SunAndSixLamps), 8192, true, {0.03, 0.2, 0.03}, 1, kEveryLong);
}

} // namespace forgedcc::render::gather
