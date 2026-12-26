#include "forgedcc/render/gather/gather.h"

#include "forgedcc/render/gather/blur.h"
#include "forgedcc/render/gather/cells.h"
#include "forgedcc/render/gather/chunks.h"
#include "forgedcc/render/gather/paths.h"
#include "forgedcc/render/gather/points.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>

namespace forgedcc::render::gather {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::Vector;

namespace {

/* Seconds since the last lap. */
class Clock {
public:
  double lap()
  {
    const auto now = std::chrono::steady_clock::now();
    const double part = std::chrono::duration<double>(now - last_).count();
    last_ = now;
    return part;
  }

private:
  std::chrono::steady_clock::time_point last_ = std::chrono::steady_clock::now();
};

/* The light that arrives at each group: the mean of its paths, each from another of its hits. */
void followPaths(const Scene &scene, const GatherSettings &settings, const Vector<Hit> &hits, const HitGroups &cache,
                 GatherCounts *counts, Vector<float3> *light)
{
  const int groups = int(cache.groups().size());
  light->resize(size_t(groups));
  std::atomic<int64_t> rays{0}, paths{0};
  inChunks(groups, 2, settings.threads, [&](int first, int last) {
    int64_t sent = 0, followed = 0;
    for (int g = first; g < last; g++) {
      const HitGroups::Run &group = cache.groups()[g];
      const int count = (std::min)(group.count, settings.pathsPerCell);
      followed += count;
      /* The first hit's number, not the group's: it stays when other cells change. */
      Random shift(uint64_t(cache.hit(group, 0)) << 32);
      const double shiftX = shift.next(), shiftY = shift.next();
      double3 sum(0.0, 0.0, 0.0);
      for (int k = 0; k < count; k++) {
        const int id = cache.hit(group, int(int64_t(k) * group.count / count));
        const double3 n = normalAt(scene, hits[id]);
        Random random(uint64_t(id) << 20 | 1);
        double x, y;
        evenPoint(k, shiftX, shiftY, &x, &y);
        const double3 start = wide(hits[id].position) + n * scene.offset();
        sum += pathLight(scene, settings, PathStart::Hit, settings.aimed > 0, start, n, x, y, random, &sent);
      }
      (*light)[g] = narrow(sum * (1.0 / count));
    }
    rays += sent;
    paths += followed;
  });
  counts->pathRays = rays;
  counts->paths = paths;
}

/* Adds to each point what its hits reflect. */
void addReflected(const Scene &scene, const GatherSettings &settings, const Vector<Hit> &hits, const HitGroups &cache,
                  const Vector<float3> &light, Gathered *out)
{
  Vector<int32_t> groupOfHit;
  groupOfHit.resize(hits.size());
  inChunks(int(cache.groups().size()), 64, settings.threads, [&](int first, int last) {
    for (int g = first; g < last; g++) {
      for (int i = 0; i < cache.groups()[g].count; i++) {
        groupOfHit[cache.hit(cache.groups()[g], i)] = g;
      }
    }
  });
  const int rays = settings.rays;
  inChunks(int(out->points.size()), 256, settings.threads, [&](int first, int last) {
    for (int i = first; i < last; i++) {
      float3 sum(0.0f, 0.0f, 0.0f);
      for (int k = i * rays; k < (i + 1) * rays; k++) {
        if (hits[k].triangle >= 0) {
          sum += scene.surface(hits[k]).reflects * light[groupOfHit[k]];
        }
      }
      for (int c = 0; c < 3; c++) {
        out->raw[i][c] += sum[c] / float(rays);
      }
    }
  });
}

Status refused(const char *what)
{
  return Status::error(StatusCode::InvalidArgument, what);
}

Status check(const GatherSettings &s, uint32_t width, uint32_t height)
{
  if (s.rays < 4 || s.rays > 256) {
    return refused("gathered light: from 4 to 256 rays");
  }
  if (s.threads < 1 || s.threads > 12) {
    return refused("gathered light: from 1 to 12 threads");
  }
  if (s.step < 1 || s.aimed < 0 || s.pathsPerCell < 1 || s.blur < 0 || s.maxBounces < 1 || !(s.cellPixels > 0.0) ||
      !(s.wallHeight > 0.0)) {
    return refused("gathered light: a setting out of its range");
  }
  if (width == 0 || height == 0) {
    return refused("gathered light: a picture without pixels");
  }
  /* Hits are numbered with 31 bits. */
  const uint64_t points = (uint64_t(width) + uint64_t(s.step) - 1) / uint64_t(s.step) *
                          ((uint64_t(height) + uint64_t(s.step) - 1) / uint64_t(s.step));
  if (points > uint64_t(INT32_MAX) / uint64_t(s.rays)) {
    return refused("gathered light: a picture too large for so many rays");
  }
  return Status();
}

} // namespace

litestl::util::string tooLarge(const RenderWorld &world, const MeshIndex &meshes)
{
  using Number = unsigned long long;
  char text[320];
  uint64_t copies = 0;
  for (const RenderObject &o : world.objects) {
    copies += hasGatheredCopies(o) ? meshes.placements(o.placements)->copyCount() : 0;
  }
  if (copies > kMostCopies) {
    snprintf(text, sizeof(text),
             "The picture has no bounced light: its objects draw %llu copies, and the most is %llu. Hide or isolate "
             "objects to draw fewer, or set bouncedLight.on to false.",
             Number(copies), Number(kMostCopies));
    return litestl::util::string(text);
  }
  const uint64_t triangles = tracedTriangles(world, meshes);
  if (triangles <= kMostTriangles) {
    return litestl::util::string();
  }
  if (!world.whole.empty() && world.wholeTriangles <= kMostTriangles) {
    snprintf(text, sizeof(text),
             "The picture has no bounced light because of the cut: each copy that it goes through gets a mesh of its own, "
             "which makes %llu triangles, and the most is %llu. Move the cut to go through fewer copies, hide some "
             "objects, or set bouncedLight.on to false.",
             Number(triangles), Number(kMostTriangles));
    return litestl::util::string(text);
  }
  snprintf(text, sizeof(text),
           "The picture has no bounced light: its objects have %llu triangles, and the most is %llu. Hide or isolate "
           "objects to draw fewer, or set bouncedLight.on to false.",
           Number(triangles), Number(kMostTriangles));
  return litestl::util::string(text);
}

Status LightGatherer::updateTree(const RenderWorld &world, const MeshIndex &meshes, const double3 &centre, int threads)
{
  if (trees_[0].current(world, meshes, centre)) {
    return Status();
  }
  std::swap(trees_[0], trees_[1]);
  if (trees_[0].current(world, meshes, centre)) {
    return Status();
  }
  built_++;
  return trees_[0].build(world, meshes, centre, threads);
}

Status LightGatherer::updateCopies(const RenderWorld &world, const MeshIndex &meshes, const double3 &centre, int threads)
{
  if (!hasCopies(world) || copies_[0].current(world, meshes, centre)) {
    return Status();
  }
  std::swap(copies_[0], copies_[1]);
  if (copies_[0].current(world, meshes, centre)) {
    return Status();
  }
  copiesBuilt_++;
  MeshTrees had;
  for (const CopyTrees &c : copies_) {
    for (const auto &t : c.meshTrees()) {
      had.append(t);
    }
  }
  return copies_[0].build(world, meshes, centre, threads, std::move(had));
}

int LightGatherer::meshTreesKept() const
{
  Vector<const MeshTree *> all;
  for (const CopyTrees &c : copies_) {
    for (const auto &t : c.meshTrees()) {
      all.append(t.get());
    }
  }
  std::sort(all.begin(), all.end());
  return int(std::unique(all.begin(), all.end()) - all.begin());
}

void LightGatherer::updatePicture(const Environment &e)
{
  if (e.kind != EnvironmentKind::Image) {
    return;
  }
  /* Eight bytes at a time: a picture may have 100 MB. */
  uint64_t hash = mixed(uint64_t(e.width) << 32 | e.height);
  const char *data = reinterpret_cast<const char *>(e.image.data());
  const size_t size = e.image.size() * sizeof(float);
  for (size_t i = 0; i < size; i += sizeof(uint64_t)) {
    uint64_t part = 0;
    memcpy(&part, data + i, (std::min)(sizeof(part), size - i));
    hash = mixed(hash ^ part);
  }
  if (hash != pictureHash_) {
    picture_.build(e);
    pictureHash_ = hash;
  }
}

void LightGatherer::clear()
{
  trees_[0].clear();
  trees_[1].clear();
  copies_[0].clear();
  copies_[1].clear();
  picture_ = EnvironmentPoints();
  pictureHash_ = 0;
}

Status LightGatherer::gather(const RenderWorld &world, const GatherSettings &settings, uint32_t width, uint32_t height,
                             Gathered *out)
{
  *out = Gathered();
  const Status valid = check(settings, width, height);
  if (!valid.ok()) {
    return valid;
  }
  Clock whole, clock;
  const MeshIndex meshes(world);
  out->warning = tooLarge(world, meshes);
  if (out->warning.size() > 0) {
    return Status();
  }
  GatherTimes &t = out->times;
  const double3 centre = sceneCentre(world);
  CDCC_TRY(updateTree(world, meshes, centre, settings.threads));
  t.tree = clock.lap();
  CDCC_TRY(updateCopies(world, meshes, centre, settings.threads));
  t.copies = clock.lap();
  updatePicture(world.lights.environment);
  const Scene scene(world, meshes, trees_[0], copies_[0], picture_);
  out->flatCopies = hasCopies(world) ? copies_[0].flatCopies() : 0;
  out->glowingInCopies = scene.glowingInCopies();
  t.scene = clock.lap();

  findPoints(scene, settings, width, height, out);
  t.camera = clock.lap();
  Vector<Hit> hits;
  castFirst(scene, settings, out, &hits);
  t.first = clock.lap();
  HitGroups cache(scene, settings, height, hits);
  cache.sort(&out->counts);
  t.sort = clock.lap();
  cache.divide(&out->counts);
  t.walls = clock.lap();
  Vector<float3> light;
  followPaths(scene, settings, hits, cache, &out->counts, &light);
  t.paths = clock.lap();
  addReflected(scene, settings, hits, cache, light, out);
  t.sum = clock.lap();
  blurLight(scene, settings, out);
  t.blur = clock.lap();
  t.gather = t.camera + t.first + t.sort + t.walls + t.paths + t.sum + t.blur;
  t.total = whole.lap();
  return Status();
}

uint64_t Gathered::hash() const
{
  uint64_t h = 0xCBF29CE484222325ull;
  for (int i = 0; i < int(points.size()); i++) {
    float v[8];
    for (int k = 0; k < 4; k++) {
      v[k] = light[i][k];
    }
    for (int k = 0; k < 3; k++) {
      v[4 + k] = points[i].normal[k];
    }
    v[7] = points[i].depth;
    for (size_t k = 0; k < sizeof(v); k++) {
      h = (h ^ reinterpret_cast<const uint8_t *>(v)[k]) * 0x100000001B3ull;
    }
  }
  return h;
}

} // namespace forgedcc::render::gather
