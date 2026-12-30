#include "gather_cases.h"

namespace forgedcc::render::gather {

namespace {

/** The light in the dark room, whose floor and walls lie between two corners, against that outside of it. */
struct Leak {
  /** The most at a dark point, and the mean of the others. */
  double most = 0.0, lit = 0.0;
  int dark = 0;
};
Leak leakInto(const Gathered &g, const double3 &low, const double3 &high)
{
  Leak leak;
  int lights = 0;
  for (int i = 0; i < int(g.points.size()); i++) {
    if (g.points[i].triangle < 0) {
      continue;
    }
    const double3 p = g.points[i].position + g.centre;
    const double light = lightAt(g, i);
    if (p[0] > low[0] && p[1] > low[1] && p[0] < high[0] && p[1] < high[1] && p[2] < high[2]) {
      leak.dark++;
      leak.most = std::fmax(leak.most, light);
    }
    else {
      leak.lit += light;
      lights++;
    }
  }
  leak.lit /= lights;
  return leak;
}

const double3 kInset(0.001, 0.001, 0.0);

Leak rightRoom(const Gathered &g, double thick)
{
  return leakInto(g, double3(thick / 2, 0.0, 0.0) + kInset, double3(4.0, 4.0, 2.7) - kInset);
}

} // namespace

/* No light gets into a closed room, so gathered light must be 0 there. The camera moves by a pixel at a time, so that each
 * wall falls between two points as well as on one. */
void testWalls()
{
  constexpr int kStep = 2, kSize = 512;
  constexpr double kPixel = 9.0 / kSize;
  for (const double thick : {0.05, 0.1, 0.2}) {
    double most = 0.0;
    for (int shift = 0; shift < kStep; shift++) {
      RenderWorld rooms = roomsFromAbove(thick), outdoors = darkRoomOutdoors(thick);
      rooms.camera.world.m[12] += shift * kPixel;
      outdoors.camera.world.m[12] += shift * kPixel;
      outdoors.camera.world.m[13] += shift * kPixel;
      const Leak a = rightRoom(gathered(rooms, kSize, kSize), thick);
      const Leak b = leakInto(gathered(outdoors, kSize, kSize), kInset, double3(4.0, 3.5, 2.7) - kInset);
      CHECK(a.dark > 2000 && b.dark > 1500);
      CHECK(a.lit > 0.1 && b.lit > 0.1);
      most = std::fmax(most, std::fmax(a.most / a.lit, b.most / b.lit));
    }
    printf("walls of %g cm: ", thick * 100.0);
    within("the most light in a dark room, of the mean outside it", most, 0.0);
  }
}

/* The wall between the two rooms ends 1 cm above the floor. Little light comes through, and no more must seem to. */
void testGap()
{
  const RenderWorld world = roomsFromAbove(0.05, 0.01);
  const Traced traced(world);
  const Gathered g = gathered(world, 512, 512);
  const double lit = rightRoom(g, 0.05).lit;
  double most = 0.0, brightest = 0.0;
  const Reference reference(traced.scene(), g, 11, 2048, true, 8);
  for (int k = 0; k < int(reference.places().size()); k++) {
    const int i = reference.places()[k];
    const double3 p = g.points[i].position + g.centre;
    if (p[0] > 0.026 && p[0] < 3.999 && p[2] < 2.699) {
      const double right = meanOf(reference.light(k));
      most = std::fmax(most, lightAt(g, i) - right);
      brightest = std::fmax(brightest, right);
    }
  }
  printf("the most that comes through is %.2g%% of the mean light beside it\n", 100.0 * brightest / lit);
  within("the most light too much in the dark room, of the mean beside it", most / lit, 0.05);
}

} // namespace forgedcc::render::gather
