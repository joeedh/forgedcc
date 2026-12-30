/* How far apart a Bump reads its Height, against heights whose slope is known: straight on and at flat angles, with the
 * camera level and rolled, close up and from place to place (section 5 of the plan). */
#include "bump_bench.h"
#include "cases.h"

namespace {

/* One image covers a unit of the box. The typical slope is about 0.6 with each image, well above what the readback rounds. */
struct Heights {
  Waves waves;
  int texels;
  double distance;
};

/* The top face seen at @p tilt degrees with the camera rolled by @p roll, and the image turned by @p turn on it; the place
 * (@p x, @p y) of the face in the middle. */
Mat4d seen(double tilt, double roll, double turn, double x, double y)
{
  const double k = kTurn / 360.0;
  return Mat4d::rotation(double3(0, 0, 1), roll * k) * Mat4d::rotation(double3(1, 0, 0), tilt * k) *
         Mat4d::rotation(double3(0, 0, 1), turn * k) * Mat4d::translation(double3(-x, -y, -2.0));
}

/* The typical slope over the whole image. */
double typicalSlope(const Heights &heights)
{
  double sum = 0.0;
  for (const Waves::Wave &wave : heights.waves.list) {
    const double s = kTurn * wave.size * std::hypot(wave.across, wave.up) * heights.distance;
    sum += s * s / 2.0;
  }
  return std::sqrt(sum);
}

/* The largest difference between neighbours in the picture, over the typical slope. */
double largestJump(const Bench &b, const Linear &img, double typical)
{
  double most = 0.0;
  for (uint32_t py = 0; py + 1 < kSize; py++) {
    for (uint32_t px = 0; px + 1 < kSize; px++) {
      const Hit h = placeOf(b, px, py);
      const double3 s = slopeOf(h.normal, normalAt(img, px, py));
      for (const double3 &n : {normalAt(img, px + 1, py), normalAt(img, px, py + 1)}) {
        const double3 d = slopeOf(h.normal, n) - s;
        const double l = std::sqrt(d.dot(d));
        most = std::isfinite(l) ? std::max(most, l) : 1e30;
      }
    }
  }
  return most / typical;
}

/* The limits are those of the model that the rule was chosen by: off by 6% with waves of 8 texels and longer, and no jump
 * above 2.6% of the typical slope between places 1/50 of a texel apart. The jumps are measured on three tall waves of an
 * image with few texels, where the GPU's half-float heights and the position's rounding don't show. */
void testAngles(Bench &b)
{
  if (!startImages(b, "relief_angles")) {
    return;
  }
  const Heights many = {manyWaves(32), 256, 0.08};
  const Heights tall = {{{{4, 0, 0.21, 0.3}, {0, 4, 0.2, 1.9}, {3, 2, 0.08, 4.0}}}, 64, 0.1};
  writeHeights(b, "many.png", many.texels, many.texels, [&](double u, double v) { return many.waves.at(u, v); });
  writeHeights(b, "tall.png", tall.texels, tall.texels, [&](double u, double v) { return tall.waves.at(u, v); });
  const NodeId bump = showBump(b, 0.0);
  const NodeId manyImage = heightImage(b, "many.png", "Many"), tallImage = heightImage(b, "tall.png", "Tall");
  const double places[4][2] = {{0.41, 0.63}, {1.37, 0.28}, {0.86, 1.52}, {1.61, 1.19}};
  for (double tilt : {0.0, 60.0, 80.0}) {
    for (double roll : {0.0, 45.0}) {
      for (double turn : {0.0, 20.0, 45.0}) {
        const double longer = 1.0 / std::cos(tilt * kTurn / 360.0);
        /* Texels that the pixel's longer axis covers. */
        for (double covers : {0.02, 0.05, 0.3, 0.9}) {
          const Heights &heights = covers == 0.02 ? tall : many;
          b.link(covers == 0.02 ? tallImage : manyImage, "color", bump, "height");
          b.literal(bump, "distance", PropValue::ofFloat(heights.distance));
          const auto exact = [&](const Hit &h) {
            return onSurface(h, heights.waves.slope(h.object[0], h.object[1]) * heights.distance);
          };
          b.viewHeight = covers / longer / heights.texels * kSize;
          Slopes s;
          double jump = 0.0;
          for (const double *p : places) {
            b.placement = seen(tilt, roll, turn, p[0], p[1]);
            Linear img;
            if (!b.frame(0.0, &img)) {
              return;
            }
            s = against(b, img, exact, s);
            jump = std::max(jump, largestJump(b, img, typicalSlope(heights)));
          }
          char what[96];
          snprintf(what, sizeof(what), "%2.0f degrees, rolled %2.0f, image turned %2.0f, %.2f texels a pixel", tilt, roll, turn, covers);
          judge(s, what, covers == 0.02 ? 0.08 : 0.06);
          if (covers == 0.02) {
            printf("  the largest jump is %.2f%%\n", jump * 100);
            CHECK(jump <= 0.026);
          }
        }
      }
    }
  }
}

} // namespace

int runBumpStepCase(const char *which, bool hardware)
{
  struct Case {
    const char *name;
    void (*fn)(Bench &);
  };
  const Case cases[] = {{"angles", testAngles}};
  for (const Case &c : cases) {
    if (strcmp(c.name, which) == 0) {
      failures = 0;
      const std::unique_ptr<Bench> b = std::make_unique<Bench>();
      if (b->start(hardware)) {
        c.fn(*b);
      }
      return failures;
    }
  }
  return -1;
}
