#pragma once

/* The shader nodes' code (source/forgedcc/render/shaders/nodes.slang) in C++, in floats as the GPU computes it,
 * for the network tests (C4 N5). A change to either is a change to both. */

#include <cstdint>
#include <vector>

namespace nref {

struct V3 {
  float x = 0, y = 0, z = 0;
  float operator[](int i) const
  {
    return i == 0 ? x : (i == 1 ? y : z);
  }
};

float nodeMath(float a, float b, int op);
V3 vectorMathVector(V3 a, V3 b, float scale, int op);
float vectorMathValue(V3 a, V3 b, int op);
V3 mixColor(float factor, V3 a, V3 b, int blend, bool clampResult);

struct RampStop {
  float position;
  V3 color;
  float alpha;
};
/* @p stops sorted by position; returns rgb and alpha. */
void colorRamp(const std::vector<RampStop> &stops, float factor, int interpolation, V3 *color, float *alpha);

float perlin(V3 p);
float fbm(V3 p, float detail, float roughness);
/* Factor in @p factor, Color in @p color. */
void noiseTexture(V3 vector, float scale, float detail, float roughness, float *factor, V3 *color);

struct V4 {
  float r = 0, g = 0, b = 0, a = 0;
};

/* An image as the GPU holds its first level: linear rgba from the top row, multiplied by alpha when `premultiplied`. */
struct RefImage {
  int width = 0, height = 0;
  std::vector<V4> texels;
  bool premultiplied = false;
};

/* imageRead at the first level, with the sampler's address mode and filter. `edge` is set when a closest read is
 * within a fiftieth of a texel of the next, where the GPU may take either. */
V4 imageRead(const RefImage &image, float u, float v, int extension, bool closest, bool present, bool *edge);
V3 boxWeights(V3 n, float blend);
V4 imageBox(const RefImage &image, V3 p, V3 n, float blend, int extension, bool closest, bool present, bool *edge);

} // namespace nref
