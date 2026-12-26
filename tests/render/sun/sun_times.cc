/* What the sun's split shadow map is worth and what it costs, on the hardware adapter. Run by hand (docs/building.md):
 *
 *   forgedcc_sun_times errors [folder]   how far the shadows on a tile of 2 km are from rays, with pictures in the folder
 *   forgedcc_sun_times poles             how dark the shadows of poles 0.15 m thick are
 *   forgedcc_sun_times moving            how much the shadows change while the camera moves
 *   forgedcc_sun_times fit [rounds]      the fit alone on the CPU, and the first after an edit (needs no GPU)
 *   forgedcc_sun_times frames [rounds]   whole frames, in turns
 *   forgedcc_sun_times wide [rounds]     the same with 16 samples of a sun 5 degrees wide
 *   forgedcc_sun_times pictures <folder> [warp|hardware]
 *                                        pictures, maps and matrices of scenes with the map split, as files to compare before
 *                                        and after a change with forgedcc_render_dump */
#include "bench.h"

#include "forgedcc/gpu/loader.h"
#include "forgedcc/render/lights/light_points.h"
#include "forgedcc/render/lights/sun_maps.h"
#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <random>

using namespace forgedcc;
using namespace forgedcc::render;
using namespace sunTests;

namespace {

using Clock = std::chrono::steady_clock;

double since(Clock::time_point start)
{
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

double median(std::vector<double> v)
{
  std::sort(v.begin(), v.end());
  return v.empty() ? 0.0 : v[v.size() / 2];
}

/* A sun about 5 degrees wide, and how many samples are drawn of it. */
constexpr float kWide = 0.0873f;
constexpr uint32_t kSamples = 16;

constexpr SunShadowSplit kModes[] = {SunShadowSplit::Never, SunShadowSplit::Auto};
const char *nameOf(SunShadowSplit s)
{
  return s == SunShadowSplit::Never ? "one map" : "split";
}

/* A floor of @p n boxes. */
RenderWorld makeBoxes(int n)
{
  RenderWorld w;
  w.meshes.append(testing::makeBox(1, float3(0.4f, 0.4f, 0.4f)));
  int across = 1;
  while (across * across < n) {
    across++;
  }
  for (int i = 0; i < n; i++) {
    RenderObject o;
    o.id = uint32_t(i) + 1;
    o.mesh = 1;
    o.world = Mat4d::translation(double3(i % across, i / across, 0.4));
    w.objects.append(o);
  }
  w.lights.sun.direction = float3(0.35f, 0.5f, -1.0f);
  look(&w, double3(-3, -3, 4), double3(across * 0.4, across * 0.4, 0));
  w.camera.nearClip = 0.1;
  w.camera.farClip = 4000.0;
  return w;
}

void runErrors(Bench &b, const std::string &folder)
{
  const auto table = [&](const char *what, Scene *s) {
    b.prepare(s);
    printf("%s\n  %-10s %8s %8s %8s %8s %6s\n", what, "", "dark %", "leaks %", "mean %", "visible", "maps");
    for (const SunShadowSplit m : kModes) {
      FrameOutputs out;
      const Errors e = b.errors(*s, b.settings(m), &out);
      printf("  %-10s %8.2f %8.2f %8.2f %8.2f %6u\n", nameOf(m), e.dark, e.leak, e.mean, e.visible, out.counts.shadowMaps);
    }
    fflush(stdout);
  };
  for (const double elevation : {5.0, 10.0, 20.0}) {
    TileOptions o;
    o.elevation = elevation;
    Scene s;
    s.world = makeTile(o);
    const char *names[] = {"at the bend", "from 60 m above", "all of it"};
    int k = 0;
    for (const View view : {View::Bend, View::Down, View::All}) {
      placeCamera(&s.world, o, view);
      table(("the tile, sun at " + std::to_string(int(elevation)) + " degrees, " + names[k++]).c_str(), &s);
      if (!folder.empty() && view == View::Bend) {
        const std::string start = folder + "/tile_" + std::to_string(int(elevation));
        for (const SunShadowSplit m : kModes) {
          b.picture(start + (m == SunShadowSplit::Never ? "_one.png" : "_split.png"), s, b.settings(m));
        }
        b.picture(start + "_rays.png", s, s.seen.truth);
      }
    }
  }
  Scene tower, gap, forest;
  tower.world = makeTower();
  table("the tower", &tower);
  gap.world = makeGap();
  table("the gap", &gap);
  forest.world = makeForest(100);
  table("10,000 trees as copies", &forest);
}

void runPoles(Bench &b)
{
  for (const double elevation : {10.0, 20.0}) {
    TileOptions o;
    o.poles = true;
    o.elevation = elevation;
    Scene s;
    s.world = makeTile(o);
    placeCamera(&s.world, o, View::Bend);
    b.prepare(&s);
    for (const SunShadowSplit m : kModes) {
      const std::vector<float> v = visibilityOf(b.radiance(s.world, b.settings(m)), s.open, s.sky);
      double sum = 0;
      int n = 0;
      for (size_t i = 0; i < v.size(); i++) {
        if (s.seen.shadedBy[i] > 0 && v[i] >= 0.0f && s.seen.truth[i] == 0.0f) {
          sum += 1.0 - v[i];
          n++;
        }
      }
      printf("sun at %g degrees, %s: the poles' shadows are %.1f %% dark, over %d pixels\n", elevation, nameOf(m),
             100.0 * sum / std::max(1, n), n);
    }
  }
}

/* The shader's lookup (lighting.slang, sunVisibility), on a map read back. */
double lookUp(const FrameOutputs &o, const double3 &point)
{
  const double size = o.sunMap.width, side = o.shadow.split ? std::floor(size / kSunQuarterSide) : size;
  double3 p = o.shadow.viewProjection.point(point);
  int which = o.shadow.split ? -1 : 0;
  for (int i = 0; i < int(kSunQuarters) && which < 0; i++) {
    p = o.shadow.quarters[i].viewProjection.point(point);
    const double in = 1.0 - 5.0 / side;
    which = o.shadow.quarters[i].valid && std::fabs(p[0]) < in && std::fabs(p[1]) < in && p[2] >= 0.0 ? i : -1;
  }
  if (which < 0) {
    return 1.0;
  }
  const double u = (p[0] * 0.5 + 0.5) * side - 0.5, v = (0.5 - p[1] * 0.5) * side - 0.5;
  const auto lit = [&](int x, int y) {
    x = std::clamp(x + which % 2 * int(side), 0, int(size) - 1);
    y = std::clamp(y + which / 2 * int(side), 0, int(size) - 1);
    float d = 0.0f;
    std::memcpy(&d, o.sunMap.data.data() + (size_t(y) * o.sunMap.width + size_t(x)) * 4, 4);
    return float(p[2]) >= d ? 1.0 : 0.0;
  };
  const int x0 = int(std::floor(u)), y0 = int(std::floor(v));
  const double fx = u - x0, fy = v - y0;
  double sum = 0.0;
  for (int j = -1; j <= 1; j++) {
    for (int i = -1; i <= 1; i++) {
      sum += (1 - fy) * ((1 - fx) * lit(x0 + i, y0 + j) + fx * lit(x0 + i + 1, y0 + j)) +
             fy * ((1 - fx) * lit(x0 + i, y0 + j + 1) + fx * lit(x0 + i + 1, y0 + j + 1));
    }
  }
  return sum / 9.0;
}

void runMoving(Bench &b)
{
  TileOptions o;
  o.poles = true;
  Scene s;
  s.world = makeTile(o);
  placeCamera(&s.world, o, View::Bend);
  b.prepare(&s);
  std::vector<size_t> places;
  for (size_t i = 0; i < s.seen.hit.size(); i += 23) {
    if (s.seen.hit[i] && s.open[i * 3 + 1] - s.sky[i * 3 + 1] > 0.01f) {
      places.push_back(i);
    }
  }
  const Mat4d start = s.world.camera.world;
  constexpr int kSteps = 24;
  printf("%zu places, the camera moves %d times by 0.10 m along the road and turns by 0.1 degrees\n", places.size(), kSteps);
  for (const SunShadowSplit m : kModes) {
    std::vector<double> last(places.size());
    double change = 0, jumps = 0, off = 0;
    for (int step = 0; step <= kSteps; step++) {
      s.world.camera.world = Mat4d::translation(double3(0.08 * step, 0.06 * step, 0.0)) * start *
                             Mat4d::rotation(double3(0, 1, 0), 0.001745 * step);
      FrameSettings f = b.settings(m);
      f.outputs.sunMap = true;
      FrameOutputs out;
      const Image picture = b.radiance(s.world, f, &out);
      const double3 origin = viewMatrices(s.world.camera, f.width, f.height).origin;
      const std::vector<float> v = visibilityOf(picture, s.open, s.sky);
      for (size_t i = 0; i < places.size(); i++) {
        const double now = lookUp(out, s.seen.point[places[i]] - origin);
        if (step == 0) {
          off += std::fabs(now - v[places[i]]) > 0.1 ? 1 : 0;
        }
        else {
          change += std::fabs(now - last[i]);
          jumps += std::fabs(now - last[i]) > 0.25 ? 1 : 0;
        }
        last[i] = now;
      }
    }
    const double n = double(places.size()) / 100.0;
    printf("  %-10s mean change a step %.3f %%, jumps over 0.25: %.3f %% (this lookup differs from the picture's at %.2f %%)\n",
           nameOf(m), change / kSteps / n, jumps / kSteps / n, off / n);
  }
}

void runFit(int rounds)
{
  TileOptions flat, bumpy;
  bumpy.bumpy = true;
  RenderWorld worlds[] = {makeTile(flat),  makeTile(bumpy), makeBoxes(10000),
                          makeBoxes(16), makeForest(100), makeForest(316)};
  const char *names[] = {"tile", "bumpy tile", "10,000 boxes", "16 boxes", "10,000 copies", "99,856 copies"};
  placeCamera(&worlds[0], flat, View::Bend);
  placeCamera(&worlds[1], bumpy, View::Bend);
  for (int i = 0; i < 6; i++) {
    RenderWorld &w = worlds[i];
    TriangleGroups groups;
    const Mat4d start = w.camera.world;
    std::vector<double> one, split, whole, part, wide;
    bool is = false;
    double sink = 0.0;
    for (int round = 0; round < rounds; round++) {
      w.camera.world = Mat4d::translation(double3(0.01 * round, 0, 0)) * start;
      const ViewMatrices v = viewMatrices(w.camera, 900, 900);
      const bool alternate = round % 2 == 0;
      for (int turn = 0; turn < 2; turn++) {
        const bool plain = (turn == 0) == alternate;
        const Clock::time_point t = Clock::now();
        const ShadowView s = plain ? fitShadow(w, v, 2048) : fitSun(w, v, 2048, SunShadowSplit::Auto, &groups);
        if (round > 0) {
          (plain ? one : split).push_back(since(t));
        }
        is = plain ? is : s.split;
        sink += s.texelWorld;
      }
      if (is) {
        /* What the samples of a wide sun add. */
        SunSlices slices;
        ShadowView s = fitSun(w, v, 2048, SunShadowSplit::Auto, &groups, &slices);
        SunLight sun = w.lights.sun;
        sun.angle = kWide;
        const Clock::time_point t = Clock::now();
        for (uint32_t k = 0; k < kSamples; k++) {
          fitQuarters(&s, slices, v, 2048, sunPlace(sun, k));
        }
        wide.push_back(since(t));
        sink += s.quarters[0].texelWorld[0];
      }
      if (round % 8 == 0) {
        RenderMesh &m = w.meshes[0];
        for (const bool told : {false, true}) {
          m.version++;
          m.changedVertices.clear();
          if (told) {
            m.changedVertices.append({m.vertexCount() / 2, 1});
          }
          const Clock::time_point t = Clock::now();
          groups.of(m);
          (told ? part : whole).push_back(since(t));
        }
        m.changedVertices.clear();
      }
    }
    printf("%-14s one map %.3f ms, the default %.3f ms (%s), %u samples of a wide sun %.3f ms more; boxes of its first mesh's %u triangles %.2f ms, after an edit that "
           "says what moved %.2f ms\n",
           names[i], median(one), median(split), is ? "split" : "one map", kSamples, median(wide), w.meshes[0].triangleCount(), median(whole),
           median(part));
    if (sink == 1.25) {
      printf("impossible\n");
    }
  }
}

void runFrames(Bench &b, int rounds, bool wide)
{
  TileOptions o;
  RenderWorld worlds[] = {makeTile(o), makeBoxes(10000), makeForest(100), makeForest(316)};
  placeCamera(&worlds[0], o, View::Bend);
  const char *names[] = {"tile", "10,000 boxes", "10,000 copies", "99,856 copies"};
  for (int i = 0; i < 4; i++) {
    RenderWorld &w = worlds[i];
    w.lights.sun.angle = wide ? kWide : 0.0f;
    FrameCounts counts[2];
    const Mat4d start = w.camera.world;
    std::vector<double> moving[2], still[2];
    std::unique_ptr<RenderCache> cache = std::make_unique<RenderCache>(b.renderer.device());
    for (int round = 0; round < rounds; round++) {
      for (int k = 0; k < 2; k++) {
        FrameSettings s = b.settings(kModes[k]);
        s.accumulate = wide ? kSamples : 1;
        for (int n = 0; n < 5; n++) {
          if (n < 4) {
            w.camera.world = Mat4d::translation(double3(0.01 * round, 0.01 * n, 0)) * start;
          }
          FrameOutputs out;
          const Clock::time_point t = Clock::now();
          const coredcc::Status done = b.renderer.render(*cache, w, s, &out);
          if (!done.ok()) {
            printf("a frame: %s\n", done.message());
            std::exit(1);
          }
          if (round > 0 && n > 0) {
            (n < 4 ? moving : still)[k].push_back(since(t));
          }
          counts[k] = out.counts;
        }
      }
    }
    printf("%-14s at %u: one map %.2f ms, split %.2f ms; with nothing moving %.2f and %.2f; %u groups of casters, drawn %u "
           "casters in %u maps and %u in %u\n",
           names[i], b.size, median(moving[0]), median(moving[1]), median(still[0]), median(still[1]), counts[1].castGroups,
           counts[0].castersDrawn, counts[0].shadowMaps, counts[1].castersDrawn, counts[1].shadowMaps);
  }
}

/* Boxes of all sizes, some hidden and some without a shadow, above ground, before any camera. */
RenderWorld makeMixed(uint32_t seed)
{
  std::mt19937 rng(seed);
  const auto between = [&rng](double a, double b) { return a + (b - a) * (double(rng()) / 4294967296.0); };
  RenderWorld w = makePlaneAndBox(400.0);
  for (int i = 0; i < 300; i++) {
    const double size = std::exp(between(-2.0, 2.0));
    addBox(&w, double3(0, 0, 0), double3(size, size * between(0.2, 1.0), size * between(0.2, 3.0)), float3(0.5f, 0.4f, 0.3f));
    RenderObject &o = w.objects.last();
    o.world = Mat4d::translation(double3(between(-150, 150), between(-150, 150), between(0, 20))) *
              Mat4d::rotation(double3(between(-1, 1), between(-1, 1), 1), between(0, 3));
    o.visible = between(0, 1) > 0.1;
    o.castsShadows = between(0, 1) > 0.2;
  }
  look(&w, double3(between(-60, 60), between(-60, 60), between(3, 40)), double3(0, 0, 0), between(0.4, 1.4));
  if (seed % 3 == 2) {
    w.camera.projection = Projection::Orthographic;
    w.camera.orthoHeight = between(5, 80);
  }
  setSun(&w, between(4, 80), between(0, 360));
  return w;
}

void writeBytes(const std::string &path, const void *data, size_t bytes)
{
  FILE *f = fopen(path.c_str(), "wb");
  if (f == nullptr || fwrite(data, 1, bytes, f) != bytes) {
    printf("cannot write %s\n", path.c_str());
    std::exit(1);
  }
  fclose(f);
}

void runPictures(Bench &b, const std::string &folder)
{
  std::filesystem::create_directories(folder);
  const auto write = [&](const std::string &name, const RenderWorld &w, SunShadowSplit split, uint32_t samples) {
    FrameSettings s = b.settings(split);
    s.accumulate = samples;
    s.outputs.display = s.outputs.hdr = s.outputs.sunMap = true;
    FrameOutputs out;
    b.draw(w, s, &out);
    const std::string start = folder + "/" + name + (split == SunShadowSplit::Always ? "_always" : "_auto") +
                              (samples > 1 ? "_samples" : "");
    writeBytes(start + "_display.bin", out.display.data.data(), out.display.data.size());
    writeBytes(start + "_hdr.bin", out.hdr.data.data(), out.hdr.data.size());
    writeBytes(start + "_sun_map.bin", out.sunMap.data.data(), out.sunMap.data.size());
    std::vector<double> fit(out.shadow.viewProjection.m, out.shadow.viewProjection.m + 16);
    for (const SunQuarter &q : out.shadow.quarters) {
      fit.insert(fit.end(), q.viewProjection.m, q.viewProjection.m + 16);
    }
    writeBytes(start + "_fit.bin", fit.data(), fit.size() * sizeof(double));
    printf("%s: %s, %u maps, %u casters drawn\n", start.c_str(), out.shadow.split ? "split" : "one map",
           out.counts.shadowMaps, out.counts.castersDrawn);
  };
  const auto both = [&](const std::string &name, RenderWorld w) {
    b.forget();
    for (const SunShadowSplit split : {SunShadowSplit::Auto, SunShadowSplit::Always}) {
      write(name, w, split, 1);
    }
    w.lights.sun.angle = kWide;
    write(name, w, SunShadowSplit::Auto, kSamples);
    /* With the same cache: an object and the camera moved, and a mesh edited. */
    w.lights.sun.angle = 0.0f;
    RenderObject &o = w.objects.last();
    o.world = Mat4d::translation(double3(1.5, -2.0, 4.0)) * o.world;
    w.camera.world = Mat4d::translation(double3(0.3, 0.2, 0.1)) * w.camera.world;
    write(name + "_moved", w, SunShadowSplit::Auto, 1);
    RenderMesh &m = w.meshes.last();
    for (float &p : m.positions) {
      p *= 1.5f;
    }
    m.computeBounds();
    m.version++;
    if (w.placements.size() == 0) {
      write(name + "_edited", w, SunShadowSplit::Auto, 1);
    }
  };
  TileOptions o;
  o.poles = true;
  RenderWorld tile = makeTile(o);
  placeCamera(&tile, o, View::Bend);
  both("tile", tile);
  placeCamera(&tile, o, View::Down);
  both("tile_down", tile);
  both("tower", makeTower());
  both("gap", makeGap());
  both("forest", makeForest(100));
  both("boxes", makeBoxes(10000));
  both("small", makePlaneAndBox(3.0));
  for (uint32_t seed = 1; seed <= 8; seed++) {
    both("mixed" + std::to_string(seed), makeMixed(seed));
  }
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const std::string which = argc > 1 ? argv[1] : "", more = argc > 2 ? argv[2] : "";
  const int rounds = more.empty() ? 41 : std::max(2, atoi(more.c_str()));
  if (which == "fit") {
    runFit(rounds);
    return 0;
  }
  if (which != "errors" && which != "poles" && which != "moving" && which != "frames" && which != "wide" &&
      (which != "pictures" || more.empty()))
  {
    printf("usage: forgedcc_sun_times errors [folder]|poles|moving|fit [rounds]|frames [rounds]|wide [rounds]|"
           "pictures <folder> [warp|hardware]\n");
    return 1;
  }
  const bool warp = argc > 3 && strcmp(argv[3], "warp") == 0;
  coredcc::Status s = gpu::loadLibraries();
  gpu::Device dev;
  s = s.ok() ? dev.init(warp ? gpu::AdapterChoice::Warp : gpu::AdapterChoice::Hardware) : s;
  if (!s.ok()) {
    printf("the device: %s\n", s.message());
    return 1;
  }
  printf("on %s\n", dev.adapter().toString().c_str());
  Renderer r(dev);
  s = r.init();
  if (!s.ok()) {
    printf("the renderer: %s\n", s.message());
    return 1;
  }
  Bench b(r, which == "pictures" ? 512 : 900);
  if (which == "errors") {
    runErrors(b, more);
  }
  else if (which == "poles") {
    runPoles(b);
  }
  else if (which == "moving") {
    runMoving(b);
  }
  else if (which == "pictures") {
    runPictures(b, more);
  }
  else {
    runFrames(b, rounds, which == "wide");
  }
  return 0;
}
