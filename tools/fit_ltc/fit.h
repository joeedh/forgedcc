#pragma once

/** \file
 * The fit behind the area lights' table (stage 6b of docs/plans/2026-12-17-renderer-pipeline-implementation.md):
 * linearly transformed cosines (Heitz and others, 2016) for the lobe of render/shaders/brdf.slang, the GGX
 * distribution with height-correlated Smith visibility and the cosine, Fresnel left out. Double precision, no GPU.
 *
 * A fitted lobe is the clamped cosine z/π sent through a matrix M = B·C. With the surface's normal along +z and the
 * view in the plane y = 0 (x positive):
 * - C = [[m11, 0, m13], [0, m22, 0], [0, 0, 1]], the lobe's two widths and its skew;
 * - B's columns are the lobe's frame, its z axis at an angle `acos(NoV) + past` from the normal, away from the view.
 *
 * The table holds those four numbers rather than M's inverse, because they vary slowly and interpolate well.
 * `tools/fit_ltc` writes the table, tests/render/test_area_table.cc checks the committed one against a fresh fit.
 */

#include <cstdint>
#include <vector>

namespace forgedcc::ltc {

struct Vec3 {
  double x = 0.0, y = 0.0, z = 0.0;
};

inline Vec3 operator+(const Vec3 &a, const Vec3 &b)
{
  return {a.x + b.x, a.y + b.y, a.z + b.z};
}
inline Vec3 operator-(const Vec3 &a, const Vec3 &b)
{
  return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline Vec3 operator*(const Vec3 &a, double s)
{
  return {a.x * s, a.y * s, a.z * s};
}
inline double dot(const Vec3 &a, const Vec3 &b)
{
  return a.x * b.x + a.y * b.y + a.z * b.z;
}
inline Vec3 cross(const Vec3 &a, const Vec3 &b)
{
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 normalized(const Vec3 &a);

/** roughnessToAlpha in brdf.slang. */
double alphaOf(double roughness);
/** D·V·cos for unit view @p v and light @p l, without Fresnel; @p fresnel gets (1 − v·h)^5. */
double lobe(const Vec3 &v, const Vec3 &l, double alpha, double *fresnel = nullptr);
/** The density with which sampleLight() picks @p l. */
double lightDensity(const Vec3 &v, const Vec3 &l, double alpha);
/** The light direction for sample (@p u, @p w) in [0, 1)², by the GGX distribution of half vectors. */
Vec3 sampleLight(const Vec3 &v, double u, double w, double alpha);
/** The 32-bit radical inverse in base 2. */
double radicalInverse(uint32_t bits);
/** The unit view for @p NoV. */
Vec3 viewFor(double NoV);

/** The split sum's scale and bias, whose sum is the lobe's integral, and the lobe's mean direction (y is 0). */
struct Albedo {
  double scale = 0.0, bias = 0.0;
  Vec3 mean;
};
Albedo albedo(const Vec3 &v, double alpha, int samples);

/** A lobe's four numbers, as a texel stores them. */
struct Params {
  double m11 = 1.0, m22 = 1.0, m13 = 0.0;
  /** How far past the mirror direction the lobe's axis is, in radians, away from the normal. */
  double past = 0.0;
};

constexpr int kTableSize = 64;

/** The roughness and NoV of texel (@p x, @p y): x is the roughness, y is √(1 − NoV), both from 0 to 1. */
double roughnessAt(int x);
double cosineAt(int y);

/**
 * Fits one texel. @p neighbour is the same row's texel one step rougher, as stored (rounded), or null at the last
 * one: the search starts there, and once more from a width of alpha. So any texel can be fitted alone.
 */
Params fitTexel(int x, int y, const Params *neighbour);

/** @p d rounded to a half float, and its bits. */
double roundToHalf(double d);
uint16_t halfBits(double d);
double fromHalfBits(uint16_t h);

/** The whole table, each value rounded to a half float: kTableSize² texels, row by row. On @p threads threads. */
std::vector<Params> fitTable(int threads);

/** @p table between its texels, as the renderer's sampler reads it. */
Params sampleTable(const std::vector<Params> &table, double roughness, double NoV);

/**
 * The fitted lobe's integral over polygon @p corners (relative to the point, wound either way), from 0 to 1: the
 * corners go through M's inverse and the part above the lobe's own horizon is integrated exactly.
 */
double polygonIntegral(const Params &p, double NoV, const std::vector<Vec3> &corners);

} // namespace forgedcc::ltc
