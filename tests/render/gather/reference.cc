#include "reference.h"

#include "forgedcc/render/gather/chunks.h"
#include "forgedcc/render/gather/paths.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace forgedcc::render::gather {

namespace {

RayTree treeOf(const RenderWorld &world, const MeshIndex &meshes)
{
  RayTree tree;
  if (!tree.build(world, meshes, sceneCentre(world), 8).ok()) {
    fprintf(stderr, "a world's tree can't be built\n");
    exit(1);
  }
  return tree;
}

CopyTrees copiesOf(const RenderWorld &world, const MeshIndex &meshes)
{
  CopyTrees copies;
  if (!copies.build(world, meshes, sceneCentre(world), 8, MeshTrees()).ok()) {
    fprintf(stderr, "the trees of a world's copies can't be built\n");
    exit(1);
  }
  return copies;
}

EnvironmentPoints pictureOf(const RenderWorld &world)
{
  EnvironmentPoints picture;
  picture.build(world.lights.environment);
  return picture;
}

} // namespace

Traced::Traced(const RenderWorld &world)
    : meshes_(world), tree_(treeOf(world, meshes_)), copies_(copiesOf(world, meshes_)), picture_(pictureOf(world)),
      scene_(world, meshes_, tree_, copies_, picture_)
{
}

double3 referenceAt(const Scene &scene, const GatherPoint &point, int paths, uint64_t seed, bool aimed)
{
  GatherSettings settings;
  settings.maxBounces = 1 << 20;
  settings.oneLamp = false;
  Random random(seed);
  const double shiftX = random.next(), shiftY = random.next();
  const double3 n = wide(point.normal), p = point.position + wide(point.flat) * scene.offset();
  double3 sum(0.0, 0.0, 0.0);
  int64_t rays = 0;
  for (int i = 0; i < paths; i++) {
    double x, y;
    evenPoint(i, shiftX, shiftY, &x, &y);
    sum += pathLight(scene, settings, PathStart::Point, aimed, p, n, x, y, random, &rays);
  }
  return sum * (1.0 / paths);
}

double3 directAt(const Scene &scene, const GatherPoint &point)
{
  const double3 n = wide(point.normal), p = point.position + wide(point.flat) * scene.offset();
  double3 light(0.0, 0.0, 0.0);
  if (scene.sunward.dot(n) > 0.0 && (!scene.world().lights.sun.shadowed || scene.open(p, scene.sunward))) {
    light += scene.sunLight * scene.sunward.dot(n);
  }
  constexpr int kPlaces = 64;
  for (const Lamp &lamp : scene.lamps) {
    const int count = lamp.sized() ? kPlaces : 1;
    for (int i = 0; i < count; i++) {
      LampAim aim;
      double x, y;
      evenPoint(i, 0.5, 0.5, &x, &y);
      if (aimAtLamp(lamp, p, n, x, y, &aim) && (!lamp.shadowed || !scene.blocked(p, aim.to))) {
        light += aim.light * ((aim.chance > 0.0 ? aim.cosHere / aim.chance : 1.0) / count);
      }
    }
  }
  return light;
}

void Errors::sort()
{
  std::sort(all.data(), all.data() + all.size());
}

double Errors::at(double share) const
{
  return all.size() == 0 ? 0.0 : all[(std::min)(int(all.size()) - 1, int(share * double(all.size())))];
}

Reference::Reference(const Scene &scene, const Gathered &g, int every, int paths, bool aimed, int threads)
{
  for (int i = 0; i < int(g.points.size()); i += every) {
    if (g.points[i].triangle >= 0 && scene.surface(g.points[i]).glow == 0.0f) {
      places_.append(i);
    }
  }
  Vector<double3> halves[2];
  halves[0].resize(places_.size());
  halves[1].resize(places_.size());
  inChunks(int(places_.size()) * 2, 1, threads, [&](int first, int) {
    halves[first % 2][first / 2] =
        referenceAt(scene, g.points[places_[first / 2]], paths / 2, 0x5EED0000ull + uint64_t(first), aimed);
  });
  for (int k = 0; k < int(places_.size()); k++) {
    light_.append((halves[0][k] + halves[1][k]) * 0.5);
    direct_.append(meanOf(directAt(scene, g.points[places_[k]])));
    /* Half the difference of two halves is what the mean of both is off by, about. */
    if (meanOf(light_[k]) + direct_[k] > 0.0) {
      noise_.add(0.5 * std::fabs(meanOf(halves[0][k] - halves[1][k])) / (meanOf(light_[k]) + direct_[k]));
    }
  }
  noise_.sort();
}

double lightAt(const Gathered &g, int point)
{
  const litestl::math::Vec<float, 4> &v = g.light[point];
  return (double(v[0]) + double(v[1]) + double(v[2])) / 3.0;
}

Judged Reference::judge(const Gathered &g) const
{
  Errors errors, ofMean;
  double got = 0.0, right = 0.0, mean = 0.0;
  for (int k = 0; k < int(places_.size()); k++) {
    mean += (meanOf(light_[k]) + direct_[k]) / double(places_.size());
  }
  for (int k = 0; k < int(places_.size()); k++) {
    const double here = lightAt(g, places_[k]), there = meanOf(light_[k]);
    got += here;
    right += there;
    ofMean.add(std::fabs(here - there) / mean);
    if (there + direct_[k] > 0.0) {
      errors.add(std::fabs(here - there) / (there + direct_[k]));
    }
  }
  errors.sort();
  ofMean.sort();
  return {errors.at(0.5), errors.at(0.95), ofMean.at(0.95), ofMean.at(1.0),
          got / right,    noise_.at(0.5),  noise_.at(0.95), int(places_.size())};
}

} // namespace forgedcc::render::gather
