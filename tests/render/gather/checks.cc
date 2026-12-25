#include "checks.h"

#include "chunks.h"
#include "gather.h"
#include "paths.h"
#include "worlds.h"

#include <cstdio>

namespace forgedcc::render::gather {

namespace {

double mean(const double3 &v)
{
  return (v[0] + v[1] + v[2]) / 3.0;
}

double at(Vector<double> &sorted, double share)
{
  return sorted.size() == 0 ? 0.0 : sorted[(std::min)(int(sorted.size()) - 1, int(share * double(sorted.size())))];
}

/** A closed box whose faces glow with 1 and reflect a: every point gets pi / (1 - a). */
bool glowingBoxes(int threads)
{
  bool right = true;
  printf("\nA closed box that glows with 1 and reflects a: each point against pi / (1 - a)\n");
  printf("| a | aimed rays | mean | median error | 95%% below | worst |\n|---|---|---|---|---|---|\n");
  for (const float a : {0.0f, 0.5f, 0.8f}) {
    const RenderWorld world = glowingBox(a);
    Scene scene;
    if (!scene.build(world, threads).ok()) {
      return false;
    }
    for (const int aimed : {8, 0}) {
      GatherSettings s;
      s.aimed = aimed;
      s.threads = threads;
      Gathered g;
      gather(scene, s, 512, 512, &g);
      const double exact = kPi / (1.0 - double(a));
      Vector<double> errors;
      double sum = 0.0;
      for (int i = 0; i < int(g.points.size()); i++) {
        if (g.points[i].triangle >= 0) {
          sum += g.light[i][0];
          errors.append(std::fabs(g.light[i][0] / exact - 1.0));
        }
      }
      std::sort(errors.data(), errors.data() + errors.size());
      const double whole = sum / double(errors.size()) / exact;
      right = right && errors.size() == g.points.size() && std::fabs(whole - 1.0) < 0.01;
      printf("| %.1f | %d | %.4f of it | %.2f%% | %.2f%% | %.2f%% |\n", double(a), aimed, whole, 100 * at(errors, 0.5),
             100 * at(errors, 0.95), 100 * at(errors, 1.0));
    }
  }
  return right;
}

struct Judged {
  double median = 0.0, most = 0.0, whole = 0.0;
};

/** Errors at @p places of the points, as shares of all light there; `whole` is all gathered light over the reference's. */
Judged judge(const Gathered &g, const Vector<int> &places, const Vector<double3> &reference, const Vector<double> &direct)
{
  Vector<double> errors;
  double got = 0.0, right = 0.0;
  for (int k = 0; k < int(places.size()); k++) {
    const litestl::math::Vec<float, 4> &v = g.light[places[k]];
    const double here = mean(double3(v[0], v[1], v[2])), there = mean(reference[k]);
    got += here;
    right += there;
    errors.append(std::fabs(here - there) / (there + direct[k]));
  }
  std::sort(errors.data(), errors.data() + errors.size());
  return {at(errors, 0.5), at(errors, 0.95), got / right};
}

void room(const char *name, const RenderWorld &world, int paths, int threads)
{
  Scene scene;
  if (!scene.build(world, threads).ok()) {
    printf("%s: not built\n", name);
    return;
  }
  GatherSettings now;
  now.threads = threads;
  GatherSettings unaimed = now;
  unaimed.aimed = 0;
  Gathered g;
  gather(scene, now, 512, 384, &g);
  Vector<int> places;
  for (int i = 0; i < int(g.points.size()); i += 25) { /* 25 and 128 share no factor, so they are spread */
    if (g.points[i].triangle >= 0 && scene.surface(g.points[i].triangle).glow == 0.0f) {
      places.append(i);
    }
  }
  Vector<double3> halves[2], reference;
  Vector<double> direct;
  halves[0].resize(places.size());
  halves[1].resize(places.size());
  inChunks(int(places.size()) * 2, 1, threads, [&](int first, int) {
    const int k = first / 2;
    halves[first % 2][k] = referenceAt(scene, g.points[places[k]], paths / 2, 0x5EED0000ull + uint64_t(first));
  });
  Vector<double> noise;
  for (int k = 0; k < int(places.size()); k++) {
    reference.append((halves[0][k] + halves[1][k]) * 0.5);
    direct.append(mean(directAt(scene, g.points[places[k]])));
    /* Half the difference of two halves is what the mean of both is off by, about. */
    noise.append(0.5 * std::fabs(mean(halves[0][k] - halves[1][k])) / (mean(reference[k]) + direct[k]));
  }
  std::sort(noise.data(), noise.data() + noise.size());
  const Judged j = judge(g, places, reference, direct);
  printf("| %s | %.1f%%, %.1f%% | %.3f | %.1f%%, %.1f%% | ", name, 100 * j.median, 100 * j.most, j.whole,
         100 * at(noise, 0.5), 100 * at(noise, 0.95));
  if (scene.glowing.size() > 0) {
    gather(scene, unaimed, 512, 384, &g);
    const Judged u = judge(g, places, reference, direct);
    printf("%.1f%%, %.1f%%, %.3f |", 100 * u.median, 100 * u.most, u.whole);
  }
  else {
    printf("- |");
  }
  printf(" %d |\n", int(places.size()));
  fflush(stdout);
}

} // namespace

bool runChecks(int threads)
{
  const bool right = glowingBoxes(threads);
  printf("\nRooms at 512 x 384 against long path tracing. Errors as shares of all light at the point: median, 95%% below\n");
  printf("| Room | Error | Gathered light in all, of the reference's | The reference's own noise | Without aimed rays: the same | Points |\n"
         "|---|---|---|---|---|---|\n");
  room("Window, sky", emptyRoom(RoomLight::Sky), 16384, threads);
  room("Window, sky and sun", emptyRoom(RoomLight::SkyAndSun), 16384, threads);
  room("Closed, lamp", emptyRoom(RoomLight::Lamp), 4096, threads);
  for (const double size : {1.2, 0.6, 0.3, 0.1}) {
    char name[64];
    snprintf(name, sizeof(name), "Closed, panel %.1f m", size);
    room(name, emptyRoom(RoomLight::Panel, size), size < 0.5 ? 65536 : 32768, threads);
  }
  room("Furnished house, 30,000", furnishedHouse(30000), 8192, threads);
  return right;
}

} // namespace forgedcc::render::gather
