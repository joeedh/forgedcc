#pragma once

/** \file
 * What the tests of bounced light in the renderer share: a device with a renderer, the part of a picture that bounced light
 * makes, and path tracing at the picture's own pixels to judge it by.
 */

#include "../gather/maker.h"
#include "../gather/worlds.h"
#include "../harness.h"
#include "forgedcc/render/cache.h"
#include "forgedcc/render/gather/gather.h"

#include <functional>
#include <memory>

namespace bounced {

using namespace forgedcc;
using namespace forgedcc::render;
using gather::Maker;
using litestl::util::Vector;

struct Bench {
  gpu::Device dev;
  std::unique_ptr<Renderer> renderer;
  /** 0, or what the program exits with: 77 on a machine without a hardware adapter, 1 for any other failure. */
  int start(bool hardware);
};

/** @p width by @p height, one sample a pixel and the radiance before the tone map, with bounced light if @p on. */
FrameSettings frameOf(uint32_t width, uint32_t height, bool on);

/** Draws, and fails the test if that fails or the frame has a problem to tell, other than coarse shadows of a lamp. */
FrameOutputs draw(Renderer &r, RenderCache &cache, const RenderWorld &world, const FrameSettings &s);
/** With a cache of its own. */
FrameOutputs draw(Bench &b, const RenderWorld &world, const FrameSettings &s);

/** The radiance of a pixel. */
double3 radianceAt(const FrameOutputs &f, uint32_t x, uint32_t y);
/** The largest difference between two pictures' radiance. */
double mostDifference(const FrameOutputs &a, const FrameOutputs &b);
bool sameBytes(const FrameOutputs &a, const FrameOutputs &b);

/** What the camera sees at each pixel's centre, in the world, and which object: -1 for none. */
struct Pixels {
  uint32_t width = 0, height = 0;
  gather::Gathered seen;
  Vector<int> object;
  double3 place(int pixel) const
  {
    return seen.points[pixel].position + seen.centre;
  }
};
Pixels pixelsOf(const RenderWorld &world, uint32_t width, uint32_t height);

/** The share of evenly arriving light that the highlight of a pixel's surface reflects, from the renderer's @p table: its
 * material isn't metal and has no parts. */
double highlightAt(const reference::Lut &table, const RenderWorld &world, const Pixels &p, int pixel);

/** Whether a pixel and those up to 2 from it show one flat part of one object. */
bool flatAt(const Pixels &p, int pixel);
/** The most that two pictures differ at such pixels, as a share of the first's radiance there; `*pixels` is how many. */
double mostOnFlat(const Pixels &p, const std::function<double3(uint32_t, uint32_t)> &a,
                  const std::function<double3(uint32_t, uint32_t)> &b, int *pixels);

/** Prints @p error and @p limit, and records a failure if @p error exceeds @p limit. */
void within(const char *what, double error, double limit);

/** Errors of the picture against path tracing at some pixels, as shares of all light at the pixel, and of the mean light
 * of all the pixels judged. `noise` is the reference's own error, from its two halves, in the measure
 * of `most`, and `noiseMedian` in that of `median`. */
struct Judged {
  double median = 0.0, most = 0.0, ofMean = 0.0, whole = 0.0, noiseMedian = 0.0, noise = 0.0;
  int pixels = 0;
};
/**
 * Judges what bounced light adds to @p world's picture at up to @p count pixels, spread evenly over those that @p wanted
 * takes, with @p paths paths each. The world's environment has one color. Pixels that glow don't count.
 */
Judged judge(Bench &b, const RenderWorld &world, uint32_t width, uint32_t height, int count, int paths,
             const std::function<bool(const Pixels &, int)> &wanted);
void print(const char *what, const Judged &j);
/** The median error, and what 95% are below, of the light that the library gathers at its own points on the objects from
 * @p first on, as shares of the point's light: what no reading can be better than. */
void printPointsAlone(const RenderWorld &world, uint32_t width, uint32_t height, int first, int paths);

/** A closed room with a lamp and a row of balusters 1 cm wide with a rail, 1 or 2 pixels each at 512 x 384. The balusters and
 * the rail are the objects from `thin` on. */
RenderWorld railings(int *thin);
/** A room lit through a window, with slats 3 mm thick and 2.5 cm deep in it. The slats are the objects from `thin` on. */
RenderWorld blinds(int *thin);

/** A closed room under a sky and a sun, with a table in it, opened by a cut 2.2 m above the floor, which leaves the ceiling
 * out. The cut's own faces are the objects from `faces` on. */
RenderWorld openedRoom(int *faces);
RenderWorld closedRoom();

/* test_light.cc: pictures against path tracing. */
void testRooms(Bench &b);
void testRailings(Bench &b);
void testBlinds(Bench &b);
void testWalls(Bench &b);
void testSizes(Bench &b);
void testParts(Bench &b);
/* test_kept.cc: what is kept, and between whom. */
void testUnchanged(Bench &b);
void testChanges(Bench &b);
void testDocuments(Bench &b);
void testViews(Bench &b);
void testLimits(Bench &b);
/* test_copies.cc: copies of a mesh. */
void testCopies(Bench &b);
void testCopiesCentre(Bench &b);
void testCopiesWarned(Bench &b);
/* test_with.cc: with the renderer's other parts. */
void testAccumulated(Bench &b);
void testSky(Bench &b);
void testAo(Bench &b);
void testScatter(Bench &b);
void testNetwork(Bench &b);
void testTransparent(Bench &b);
void testSoft(Bench &b);
void testCut(Bench &b);
void testShare(Bench &b);

} // namespace bounced
