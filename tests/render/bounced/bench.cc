#include "bounced_cases.h"

#include "../gather/reference.h"
#include "forgedcc/gpu/disk_cache.h"
#include "forgedcc/render/cut/cut.h"
#include "forgedcc/render/gather/chunks.h"
#include "forgedcc/render/gather/points.h"
#include "forgedcc/render/output/files.h"
#include "forgedcc/render/view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

using rtest::checkOk;

namespace bounced {

using gather::Errors;
using gather::GatherPoint;
using gather::GatherSettings;
using gather::kPi;
using gather::meanOf;
using gather::Traced;
using gather::wide;

int Bench::start(bool hardware)
{
  const coredcc::Status s = dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp, gpu::processDiskCache());
  if (!s.ok()) {
    printf("no device: %s\n", s.message());
    return hardware ? 77 : 1;
  }
  if (hardware && dev.adapter().type == WGPUAdapterType_CPU) {
    printf("no graphics card: the adapter is %s\n", dev.adapter().toString().c_str());
    return 77;
  }
  renderer = std::make_unique<Renderer>(dev);
  return checkOk(renderer->init(), "the renderer") ? 0 : 1;
}

FrameSettings frameOf(uint32_t width, uint32_t height, bool on)
{
  FrameSettings s;
  s.width = width;
  s.height = height;
  s.samples = 1;
  s.outputs.hdr = true;
  s.bouncedLight.on = on;
  return s;
}

FrameOutputs draw(Renderer &r, RenderCache &cache, const RenderWorld &world, const FrameSettings &s)
{
  FrameOutputs f;
  checkOk(r.render(cache, world, s, &f), "a frame");
  for (const auto &p : f.problems) {
    /* The house's lamp casts shadows of small things: nothing to do with bounced light. */
    if (strncmp(p.c_str(), "The shadows of a point light", 28) == 0) {
      continue;
    }
    printf("FAILED: a frame says: %s\n", p.c_str());
    rtest::failures++;
  }
  return f;
}

FrameOutputs draw(Bench &b, const RenderWorld &world, const FrameSettings &s)
{
  RenderCache cache(b.dev);
  return draw(*b.renderer, cache, world, s);
}

double3 radianceAt(const FrameOutputs &f, uint32_t x, uint32_t y)
{
  const size_t at = (size_t(y) * f.hdr.width + x) * f.hdr.bytesPerTexel;
  double3 out(0.0, 0.0, 0.0);
  for (int k = 0; k < 3; k++) {
    if (f.hdr.bytesPerTexel == 8) {
      uint16_t half;
      memcpy(&half, f.hdr.data.data() + at + size_t(k) * 2, 2);
      out[k] = double(output::halfToFloat(half)) * double(f.hdrScale);
    }
    else {
      float v;
      memcpy(&v, f.hdr.data.data() + at + size_t(k) * 4, 4);
      out[k] = double(v) * double(f.hdrScale);
    }
  }
  return out;
}

double mostDifference(const FrameOutputs &a, const FrameOutputs &b)
{
  double most = 0.0;
  CHECK(a.hdr.width == b.hdr.width && a.hdr.height == b.hdr.height && a.hdr.width > 0);
  for (uint32_t y = 0; y < a.hdr.height; y++) {
    for (uint32_t x = 0; x < a.hdr.width; x++) {
      const double3 d = radianceAt(a, x, y) - radianceAt(b, x, y);
      most = std::fmax(most, std::fmax(std::fabs(d[0]), std::fmax(std::fabs(d[1]), std::fabs(d[2]))));
    }
  }
  return most;
}

bool sameBytes(const FrameOutputs &a, const FrameOutputs &b)
{
  return a.hdr.data.size() > 0 && a.hdr.data.size() == b.hdr.data.size() &&
         memcmp(a.hdr.data.data(), b.hdr.data.data(), a.hdr.data.size()) == 0 &&
         a.display.data.size() == b.display.data.size() &&
         memcmp(a.display.data.data(), b.display.data.data(), a.display.data.size()) == 0;
}

double highlightAt(const reference::Lut &table, const RenderWorld &world, const Pixels &p, int pixel)
{
  double3 toEye = world.camera.world.point(double3(0.0, 0.0, 0.0)) - p.place(pixel);
  toEye.normalize();
  const double facing = std::fmin(1.0, std::fmax(0.0, wide(p.seen.points[pixel].normal).dot(toEye)));
  double scale, bias;
  table.sample(facing, world.objects[p.object[pixel]].material.roughness, &scale, &bias);
  return 0.04 * scale + bias;
}

bool flatAt(const Pixels &p, int pixel)
{
  const int w = int(p.width), h = int(p.height), x = pixel % w, y = pixel / w;
  if (p.object[pixel] < 0 || x < 2 || y < 2 || x + 2 >= w || y + 2 >= h) {
    return false;
  }
  for (int dy = -2; dy <= 2; dy++) {
    for (int dx = -2; dx <= 2; dx++) {
      const int q = pixel + dy * w + dx;
      if (p.object[q] != p.object[pixel] || p.seen.points[q].flat.dot(p.seen.points[pixel].flat) < 0.999f) {
        return false;
      }
    }
  }
  return true;
}

double mostOnFlat(const Pixels &p, const std::function<double3(uint32_t, uint32_t)> &a,
                  const std::function<double3(uint32_t, uint32_t)> &b, int *pixels)
{
  double most = 0.0;
  *pixels = 0;
  for (int i = 0; i < int(p.object.size()); i++) {
    if (!flatAt(p, i)) {
      continue;
    }
    ++*pixels;
    const uint32_t x = uint32_t(i) % p.width, y = uint32_t(i) / p.width;
    const double3 one = a(x, y), other = b(x, y);
    most = std::fmax(most, std::fabs(meanOf(one - other)) / meanOf(one));
  }
  return most;
}

void within(const char *what, double error, double limit)
{
  const bool ok = error <= limit;
  printf("%s%s: %.4g%% (limit %.4g%%)\n", ok ? "" : "FAILED: ", what, 100.0 * error, 100.0 * limit);
  rtest::failures += ok ? 0 : 1;
}

namespace {

Pixels pixelsOf(const Traced &traced, uint32_t width, uint32_t height)
{
  Pixels p;
  p.width = width;
  p.height = height;
  GatherSettings each;
  each.step = 1;
  gather::findPoints(traced.scene(), each, width, height, &p.seen);
  for (const GatherPoint &at : p.seen.points) {
    p.object.append(at.triangle < 0 ? -1 : int(traced.scene().object(at)));
  }
  return p;
}

RenderWorld withoutSky(const RenderWorld &world)
{
  RenderWorld w = world;
  w.lights.environment.intensity = 0.0f;
  return w;
}

/* Adds the objects of slabs, all made of the box that is the first mesh in both worlds. Returns the first one's place. */
int addSlabs(const RenderWorld &slabs, RenderWorld *room)
{
  const int first = int(room->objects.size());
  for (RenderObject o : slabs.objects) {
    o.id += 1000;
    room->objects.append(o);
  }
  return first;
}

} // namespace

Pixels pixelsOf(const RenderWorld &world, uint32_t width, uint32_t height)
{
  return pixelsOf(Traced(world), width, height);
}

Judged judge(Bench &b, const RenderWorld &world, uint32_t width, uint32_t height, int count, int paths,
             const std::function<bool(const Pixels &, int)> &wanted)
{
  const Traced traced(world);
  const gather::Scene &scene = traced.scene();
  const Pixels pixels = pixelsOf(traced, width, height);
  Vector<int> all, places;
  for (int i = 0; i < int(pixels.object.size()); i++) {
    if (pixels.object[i] >= 0 && scene.surface(pixels.seen.points[i]).glow == 0.0f && wanted(pixels, i)) {
      all.append(i);
    }
  }
  const double every = std::fmax(1.0, double(all.size()) / count);
  for (double at = 0.0; int(at) < int(all.size()); at += every) {
    places.append(all[int(at)]);
  }
  Vector<double3> halves[2];
  halves[0].resize(places.size());
  halves[1].resize(places.size());
  gather::inChunks(int(places.size()) * 2, 1, 8, [&](int first, int) {
    const GatherPoint &p = pixels.seen.points[places[first / 2]];
    halves[first % 2][first / 2] = gather::referenceAt(scene, p, paths / 2, 0x5EED0000ull + uint64_t(first), true);
  });

  /* The picture, less one of the lamps and the sun alone. Under a sky of one color its highlight and that of the other
   * light add up to the table's share of all light that arrives. */
  FrameSettings with = frameOf(width, height, true);
  FrameSettings without = with;
  without.bouncedLight.on = false;
  const FrameOutputs on = draw(b, world, with), direct = draw(b, withoutSky(world), without);
  reference::Lut table;
  CHECK(rtest::readLut(*b.renderer, &table));
  Vector<double> got, right, light;
  double mean = 0.0, sumGot = 0.0, sumRight = 0.0;
  Errors noise, errors, ofMean;
  for (int k = 0; k < int(places.size()); k++) {
    const GatherPoint &p = pixels.seen.points[places[k]];
    const uint32_t x = uint32_t(places[k]) % width, y = uint32_t(places[k]) / width;
    double3 added = radianceAt(on, x, y) - radianceAt(direct, x, y);
    const double highlight = highlightAt(table, world, pixels, places[k]);
    const float3 &reflects = scene.surface(p).reflects;
    for (int c = 0; c < 3; c++) {
      added[c] *= kPi / (double(reflects[c]) + highlight);
    }
    got.append(meanOf(added));
    right.append(meanOf(halves[0][k] + halves[1][k]) * 0.5);
    light.append(right[k] + meanOf(gather::directAt(scene, p)));
    noise.add(light[k] > 0.0 ? 0.5 * std::fabs(meanOf(halves[0][k] - halves[1][k])) / light[k] : 0.0);
    mean += light[k] / double(places.size());
    sumGot += got[k];
    sumRight += right[k];
  }
  for (int k = 0; k < int(places.size()); k++) {
    const double off = std::fabs(got[k] - right[k]);
    ofMean.add(off / mean);
    if (light[k] > 0.0) {
      errors.add(off / light[k]);
    }
  }
  noise.sort();
  errors.sort();
  ofMean.sort();
  Judged j;
  j.median = errors.at(0.5);
  j.most = errors.at(0.95);
  j.ofMean = ofMean.at(0.95);
  j.whole = sumGot / sumRight;
  j.noise = noise.at(0.95);
  j.noiseMedian = noise.at(0.5);
  j.pixels = int(places.size());
  return j;
}

void print(const char *what, const Judged &j)
{
  printf("%s, %d pixels: median %.3g%%, 95%% below %.3g%%, or %.3g%% of the mean light; in all %.4g of the right light; the "
         "reference's own error: median %.2g%%, 95%% below %.2g%%\n",
         what, j.pixels, 100.0 * j.median, 100.0 * j.most, 100.0 * j.ofMean, j.whole, 100.0 * j.noiseMedian, 100.0 * j.noise);
}

void printPointsAlone(const RenderWorld &world, uint32_t width, uint32_t height, int first, int paths)
{
  const Traced traced(world);
  gather::LightGatherer gatherer;
  gather::Gathered g;
  checkOk(gatherer.gather(world, GatherSettings(), width, height, &g), "gathering");
  /* Every fifth: this is told, not checked. */
  Vector<int> places;
  int found = 0;
  for (int i = 0; i < int(g.points.size()); i++) {
    if (g.points[i].triangle >= 0 && int(traced.scene().object(g.points[i])) >= first && found++ % 5 == 0) {
      places.append(i);
    }
  }
  Vector<double> off;
  off.resize(places.size());
  gather::inChunks(int(places.size()), 1, 8, [&](int k, int) {
    const GatherPoint &p = g.points[places[k]];
    const double right = meanOf(gather::referenceAt(traced.scene(), p, paths, 0x90000ull + uint64_t(k), true));
    off[k] = std::fabs(gather::lightAt(g, places[k]) - right) / (right + meanOf(gather::directAt(traced.scene(), p)));
  });
  Errors errors;
  for (const double e : off) {
    errors.add(e);
  }
  errors.sort();
  printf("  the library's own points there, %d of them: median %.3g%%, 95%% below %.3g%%\n", int(places.size()),
         100.0 * errors.at(0.5), 100.0 * errors.at(0.95));
}

RenderWorld railings(int *thin)
{
  RenderWorld room = gather::emptyRoom(gather::RoomLight::Lamp);
  Maker m;
  for (int i = 0; i < 40; i++) {
    const double x = 1.6 + 0.09 * i;
    m.slab({x, 3.0, 0.1}, {x + 0.01, 3.01, 0.95}, gather::kWood);
  }
  m.slab({1.5, 2.985, 0.95}, {5.3, 3.025, 0.97}, gather::kWood);
  *thin = addSlabs(m.done(), &room);
  return room;
}

RenderWorld blinds(int *thin)
{
  RenderWorld room = gather::emptyRoom(gather::RoomLight::SkyAndSun);
  Maker m;
  for (int i = 0; i < 28; i++) {
    const double z = 0.92 + 0.05 * i;
    m.slab({2.0, -0.05, z}, {4.0, -0.025, z + 0.003}, gather::kWall,
           Mat4d::translation({0.0, -0.0375, z}) * Mat4d::rotation({1.0, 0.0, 0.0}, 0.5) *
               Mat4d::translation({0.0, 0.0375, -z}));
  }
  *thin = addSlabs(m.done(), &room);
  /* Towards the window. */
  room.camera.world = lookAt({3.6, 3.2, 1.6}, {2.9, 0.0, 1.4}, {0.0, 0.0, 1.0});
  return room;
}

RenderWorld closedRoom()
{
  RenderWorld room = gather::emptyRoom(gather::RoomLight::Lamp);
  room.lights.points.clear();
  Maker m;
  m.slab({2.0, 1.5, 0.72}, {4.0, 2.7, 0.76}, gather::kWood);
  for (const double x : {2.05, 3.89}) {
    for (const double y : {1.55, 2.59}) {
      m.slab({x, y, 0.0}, {x + 0.06, y + 0.06, 0.73}, gather::kWood);
    }
  }
  addSlabs(m.done(), &room);
  room.lights.environment.color = float3(0.6f, 0.75f, 1.0f);
  room.lights.environment.intensity = 1.0f;
  room.lights.sun.direction = float3(0.45f, 0.5f, -0.7f);
  room.lights.sun.intensity = 3.0f;
  room.camera.world = lookAt({3.0, -4.6, 8.4}, {3.0, 2.3, 0.6}, {0.0, 0.0, 1.0});
  room.camera.fovY = 0.75;
  return room;
}

/* As host/render/cut.cc does for one frame. */
RenderWorld openedRoom(int *faces)
{
  RenderWorld w = closedRoom();
  cut::WorldCut kept;
  cut::CutResult result;
  const coredcc::Result<cut::CutPlane> plane = cut::planeThrough({0.0, 0.0, 2.2}, {0.0, 0.0, 1.0});
  checkOk(plane.status(), "the plane");
  checkOk(kept.cut(w, *plane, &result), "the cut");
  w.whole = w.bounds();
  *faces = int(w.objects.size());
  uint32_t id = 5000;
  const auto addFace = [&](int of, uint64_t mesh) {
    RenderObject o = w.objects[of];
    o.id = id++;
    o.mesh = mesh;
    o.material = RenderMaterial();
    o.material.baseColor = float3(0.8f, 0.25f, 0.1f);
    o.material.roughness = 1.0f;
    w.objects.append(o);
  };
  for (int i = 0; i < *faces; i++) {
    const cut::CutObject &c = result.objects[i];
    if (c.state == cut::CutState::LeftOut) {
      w.objects[i].visible = false;
    }
    if (c.state != cut::CutState::Cut) {
      continue;
    }
    w.objects[i].visible = c.mesh != 0;
    if (c.mesh != 0) {
      w.objects[i].mesh = c.mesh;
    }
    if (c.face != 0) {
      addFace(i, c.face);
    }
  }
  for (const cut::CutShared &s : result.shared) {
    addFace(s.object, s.mesh);
  }
  for (const RenderMesh &m : kept.meshes) {
    w.meshes.append(m);
  }
  return w;
}

} // namespace bounced
