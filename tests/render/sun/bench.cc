#include "bench.h"

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/render/output/files.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace forgedcc;
using namespace forgedcc::render;

namespace sun_experiment {

namespace {

void stopOn(const coredcc::Status &s, const char *what)
{
  if (!s.ok()) {
    printf("%s: %s\n", what, s.message());
    std::exit(1);
  }
}

} // namespace

double median(std::vector<double> v)
{
  std::sort(v.begin(), v.end());
  const size_t n = v.size();
  return n == 0 ? 0.0 : (n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]));
}

Mode today(uint32_t size, float slope)
{
  Mode m;
  m.name = "today, " + std::to_string(size);
  m.size = size;
  m.slope = slope;
  return m;
}

Mode fitted(const char *name, ClipTo clipTo, bool rect, uint32_t maps, float normalOffset, bool steady, uint32_t size)
{
  Mode m;
  m.name = name;
  m.size = size;
  m.fit.clip = true;
  m.fit.clipTo = clipTo;
  m.fit.rect = rect;
  m.fit.maps = maps;
  m.fit.normalOffset = normalOffset;
  m.fit.steady = steady;
  return m;
}

std::vector<Mode> fixes()
{
  std::vector<Mode> all{today(2048), today(4096), today(8192)};
  Mode offset = today(2048);
  offset.name = "today + offset";
  offset.fit.normalOffset = 2.0f;
  all.push_back(offset);
  Mode rect = today(2048);
  rect.name = "rect";
  rect.fit.rect = true;
  all.push_back(rect);
  const ClipTo boxes = ClipTo::Boxes, groups = ClipTo::Groups, triangles = ClipTo::Triangles;
  all.push_back(fitted("clip boxes", boxes, false, 1, 0.0f));
  all.push_back(fitted("clip boxes, rect", boxes, true, 1, 0.0f));
  all.push_back(fitted("clip triangles, rect", triangles, true, 1, 0.0f));
  all.push_back(fitted("clip triangles, rect + offset 2", triangles, true, 1, 2.0f));
  all.push_back(fitted("2 maps", boxes, true, 2, 0.0f, true));
  all.push_back(fitted("3 maps", boxes, true, 3, 0.0f, true));
  all.push_back(fitted("4 maps", boxes, true, 4, 0.0f, true));
  all.push_back(fitted("4 maps + offset 1", boxes, true, 4, 1.0f, true));
  all.push_back(fitted("4 maps + offset 2", boxes, true, 4, 2.0f, true));
  all.push_back(fitted("4 maps of 1024", boxes, true, 4, 0.0f, true, 1024));
  all.push_back(fitted("4 maps, not steady", boxes, true, 4, 0.0f));
  all.push_back(fitted("4 maps, by groups", groups, true, 4, 0.0f, true));
  all.push_back(fitted("4 maps, by triangles", triangles, true, 4, 0.0f, true));
  /* The maps' ends at even ratios: the pressure test's choice. */
  const std::vector<std::pair<uint32_t, uint32_t>> even{{4, 2048}, {3, 2048}, {4, 1024}, {4, 1536}};
  for (const auto &[maps, size] : even) {
    const std::string name = std::to_string(maps) + " of " + std::to_string(size) + ", even ratios";
    all.push_back(fitted(name.c_str(), boxes, true, maps, 0.0f, true, size));
    all.back().fit.ratio = 1.0;
  }
  return all;
}

bool Bench::init(bool hardware)
{
  coredcc::Status s = gpu::loadLibraries();
  if (s.ok()) {
    s = dev_.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp);
  }
  if (!s.ok()) {
    printf("the device: %s\n", s.message());
    return false;
  }
  printf("on %s\n", dev_.adapter().toString().c_str());
  return true;
}

Bench::Slot &Bench::slot(float slope)
{
  for (const std::unique_ptr<Slot> &s : slots_) {
    if (s->slope == slope) {
      return *s;
    }
  }
  slots_.push_back(std::make_unique<Slot>());
  Slot &s = *slots_.back();
  s.slope = slope;
  s.renderer = std::make_unique<Renderer>(dev_);
  s.renderer->tuning.sunSlopeBias = slope;
  stopOn(s.renderer->init(), "the renderer");
  return s;
}

Renderer &Bench::renderer(float slope)
{
  return *slot(slope).renderer;
}

void Bench::draw(const RenderWorld &w, const FrameSettings &settings, FrameOutputs *out, float slope)
{
  Slot &s = slot(slope);
  if (s.world != &w || s.cache == nullptr) {
    s.cache = std::make_unique<RenderCache>(dev_);
    s.world = &w;
  }
  stopOn(s.renderer->render(*s.cache, w, settings, out), "a frame");
}

FrameSettings Bench::settings(const Mode &m) const
{
  FrameSettings s;
  s.width = s.height = uint32_t(size);
  s.samples = 1;
  s.toneMap = ToneMap::Plain;
  s.shadowMapSize = m.size;
  s.sunFit = m.fit;
  s.outputs.toneMapped = false;
  return s;
}

Image Bench::radiance(const RenderWorld &w, FrameSettings s, float slope, FrameOutputs *out)
{
  FrameOutputs own;
  FrameOutputs &o = out != nullptr ? *out : own;
  s.outputs.hdr = true;
  /* Without the display picture an accumulated frame's `hdr` holds one sample only. */
  s.outputs.display = s.accumulate > 1;
  draw(w, s, &o, slope);
  Image image(size_t(o.hdr.width) * o.hdr.height * 3);
  for (size_t i = 0; i < image.size() / 3; i++) {
    for (size_t k = 0; k < 3; k++) {
      float v = 0.0f;
      if (o.hdr.bytesPerTexel == 16) {
        std::memcpy(&v, o.hdr.data.data() + i * 16 + k * 4, 4);
      }
      else {
        uint16_t h = 0;
        std::memcpy(&h, o.hdr.data.data() + i * 8 + k * 2, 2);
        v = output::halfToFloat(h);
      }
      image[i * 3 + k] = v * o.hdrScale;
    }
  }
  return image;
}

void Bench::prepare(const TileOptions &o, View view, bool exact, Ground *g)
{
  g->options = o;
  g->world = makeTileWorld(o);
  for (const std::unique_ptr<Slot> &s : slots_) {
    s->world = nullptr;
  }
  placeCamera(&g->world, o, view);
  g->rays = std::make_unique<Rays>(g->world);
  look(exact, g);
}

void Bench::prepareWorld(Ground *g)
{
  for (const std::unique_ptr<Slot> &s : slots_) {
    s->world = nullptr;
  }
  g->rays = std::make_unique<Rays>(g->world);
  look(false, g);
}

void Bench::look(bool exact, Ground *g)
{
  g->rays->see(g->options, size, size, exact, &g->seen);
  SunLight &sun = g->world.lights.sun;
  const SunLight kept = sun;
  sun.shadowed = false;
  g->open = radiance(g->world, settings(today(2048)));
  sun.intensity = 0.0f;
  g->sky = radiance(g->world, settings(today(2048)));
  sun = kept;
}

std::vector<float> Bench::visibility(const Ground &g, const Mode &m, FrameOutputs *out)
{
  FrameSettings s = settings(m);
  s.outputs.sunMap = out != nullptr;
  return visibilityOf(radiance(g.world, s, m.slope, out), g.open, g.sky);
}

void Bench::picture(const std::string &path, const Ground &g, const Mode &m)
{
  FrameSettings s = settings(m);
  s.samples = 4;
  s.toneMap = ToneMap::Aces;
  FrameOutputs out;
  draw(g.world, s, &out, m.slope);
  stopOn(output::writeDisplay(path.c_str(), out.display), "a picture");
}

void Bench::picture(const std::string &path, const Ground &g, const std::vector<float> &visible)
{
  std::vector<uint8_t> rgb(g.open.size());
  for (size_t i = 0; i < rgb.size(); i++) {
    const float v = visible[i / 3];
    const double l = g.sky[i] + (v < 0.0f ? 0.0 : double(v) * (g.open[i] - g.sky[i]));
    rgb[i] = uint8_t(std::lround(255.0 * std::pow(std::clamp(l, 0.0, 1.0), 1.0 / 2.2)));
  }
  stopOn(output::writePng(path.c_str(), uint32_t(size), uint32_t(size), 3, rgb.data()), "a picture");
}

} // namespace sun_experiment
