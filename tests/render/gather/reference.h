#pragma once

/** \file
 * What gathered light is judged by: long path tracing, and errors against it.
 */

#include "forgedcc/render/gather/gather.h"
#include "forgedcc/render/gather/scene.h"

namespace forgedcc::render::gather {

using litestl::util::Vector;

/** A world with all that rays need of it. The caller must keep @p world alive, at the same address, for as long as the Traced
 * object exists. */
class Traced {
public:
  explicit Traced(const RenderWorld &world);
  const Scene &scene() const
  {
    return scene_;
  }

private:
  MeshIndex meshes_;
  RayTree tree_;
  CopyTrees copies_;
  EnvironmentPoints picture_;
  Scene scene_;
};

/** What gathering stands for at a visible point: the mean of @p paths paths, without a cache, a blur or a limit on
 * bounces, and with every lamp. Without @p aimed no ray is aimed at anything with a size, so that the rays aimed by
 * the library are judged by ones that aren't. */
double3 referenceAt(const Scene &scene, const GatherPoint &point, int paths, uint64_t seed, bool aimed);
/** The sun's and the lamps' own light at a visible point. */
double3 directAt(const Scene &scene, const GatherPoint &point);

/** Errors, sorted. */
struct Errors {
  Vector<double> all;
  void add(double error)
  {
    all.append(error);
  }
  void sort();
  /** The error that this share of them is below; sort() comes first. */
  double at(double share) const;
};

/** Gathered light at some of the points, against path tracing. Errors are shares of all light at the point. */
struct Judged {
  double median = 0.0, most = 0.0;
  /** Errors as shares of the mean light of all the places, so that dark ones count little: 95% below, and the worst. */
  double ofMeanMost = 0.0, ofMeanWorst = 0.0;
  /** All the gathered light over all of the reference's. */
  double whole = 0.0;
  /** Estimates the noise of the reference itself, as shares of the light, by comparing the reference's two halves. */
  double noiseMedian = 0.0, noiseMost = 0.0;
  int places = 0;
};

class Reference {
public:
  /** At every @p every-th point of @p g that doesn't glow, with @p paths paths each. */
  Reference(const Scene &scene, const Gathered &g, int every, int paths, bool aimed, int threads);
  Judged judge(const Gathered &g) const;

  const Vector<int> &places() const
  {
    return places_;
  }
  const double3 &light(int k) const
  {
    return light_[k];
  }
  double direct(int k) const
  {
    return direct_[k];
  }

private:
  Vector<int> places_;
  Vector<double3> light_;
  Vector<double> direct_;
  Errors noise_;
};

/** The mean of a point's light. */
double lightAt(const Gathered &g, int point);

} // namespace forgedcc::render::gather
