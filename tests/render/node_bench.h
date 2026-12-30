#pragma once

/* What the node tests share (test_nodes.cc, test_image_nodes.cc): a box seen from above with a network, its frame and
 * the comparison against node_reference.cc. Each file that includes it has its own failure count. */


#include "node_gpu.h"
#include "node_reference.h"
#include "images/writers.h"

#include "forgedcc/gpu/disk_cache.h"
#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/host.h"
#include "forgedcc/render/extract/extract.h"
#include "forgedcc/render/images/world_images.h"
#include "forgedcc/render/network/compile.h"
#include "forgedcc/render/renderer.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/resolve.h"
#include "coredcc/command/executor.h"
#include "coredcc/graph/def.h"
#include "coredcc/graph/provider.h"
#include "coredcc/scene/commands.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <process.h>
#include <string>
#include <vector>
#include <functional>
#include <memory>

using namespace forgedcc;
using coredcc::BlockHandle;
using coredcc::GraphDef;
using coredcc::NodeId;
using coredcc::PropValue;
using coredcc::Status;
using nref::V3;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

bool checkOk(const Status &s, const char *what)
{
  if (!s.ok()) {
    printf("FAILED: %s: %s\n", what, s.toString().c_str());
    failures++;
  }
  return s.ok();
}

constexpr uint32_t kSize = 48;
/* The node's own error, and the readback's: the main pass's half-float target and the tone-mapped half-float
 * image each round to 2^-11 of the value, so a value is read to about 2^-10 of itself. */
constexpr double kTolerance = 1e-3;
constexpr double kReadback = 1.0 / 1024.0;
/* Keeps the tone-mapped values below 0.2, where undoing Reinhard magnifies a rounding by at most 1.25. */
constexpr double kPostExposure = 0.25;

float halfToFloat(uint16_t h)
{
  const uint32_t sign = uint32_t(h >> 15) << 31, exponent = (h >> 10) & 0x1f, mantissa = h & 0x3ff;
  if (exponent == 0) {
    const float v = std::ldexp(float(mantissa), -24);
    return sign ? -v : v;
  }
  if (exponent == 31) {
    return mantissa ? NAN : (sign ? -INFINITY : INFINITY);
  }
  const float v = std::ldexp(float(mantissa | 0x400), int(exponent) - 25);
  return sign ? -v : v;
}

/* The radiance of each pixel, the Reinhard tone map undone. */
struct Linear {
  std::vector<float> rgb;
  float at(uint32_t x, uint32_t y, int c) const
  {
    return rgb[(y * kSize + x) * 3 + c];
  }
};

/* One document with a box and its network, the GPU, the renderer and the document's cache. */
struct Bench {
  render::Renderer *renderer = nullptr; /* the process's, rtest::nodeGpu */
  std::unique_ptr<render::RenderCache> cache;
  Host host;
  render::extract::Extractor extractor;
  render::RenderWorld world;
  GraphDef *net = nullptr;
  NodeId principled, output;
  bool lit = false;
  /* Image Texture nodes (C4b): the files, their folder, warnings that may come, and the box's matrix if it is placed. */
  render::images::ImageFiles &files = rtest::imageFiles();
  std::string folder;
  std::vector<const char *> allowed;
  bool placed = false;
  render::Mat4d placement;
  render::FrameCounts counts;
  render::extract::ExtractCounts extracted;
  /* The view's height (the top face is 2 across) and the samples a pixel. */
  double viewHeight = 2.0;
  uint32_t samples = 1;
  /* More than 1: that many accumulated samples with a panel too dim to see, whose soft shadow has the main pass write four
   * targets (separateFragment). */
  uint32_t accumulate = 1;

  ~Bench()
  {
    cache.reset();
    if (!folder.empty()) {
      std::error_code ec;
      std::filesystem::remove_all(folder, ec);
    }
  }

  bool start(bool hardware)
  {
    if (!rtest::nodeGpu) {
      auto made = std::make_unique<rtest::NodeGpu>();
      if (!checkOk(gpu::loadLibraries(), "the GPU DLLs") ||
          !checkOk(made->dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp, gpu::processDiskCache()), "the device"))
      {
        return false;
      }
      made->renderer = std::make_unique<render::Renderer>(made->dev);
      if (!checkOk(made->renderer->init(), "the renderer")) {
        return false;
      }
      rtest::nodeGpu = std::move(made);
    }
    renderer = rtest::nodeGpu->renderer.get();
    cache = std::make_unique<render::RenderCache>(renderer->device());
    coredcc::Context &ctx = host.context();
    if (!checkOk(addBoxAt(host, "box", 2.0, -1.0, -1.0, -1.0), "the box") ||
        !checkOk(coredcc::invoke(ctx, "render.material.new(name='M')").status(), "the material"))
    {
      return false;
    }
    const BlockHandle m = named(renderkit::kMaterialType, "M");
    if (!runWith(renderkit::kAssignMaterialCommand, {{"target", named(coredcc::kObjectType, "box")}, {"material", m}}) ||
        !runWith(renderkit::kNewNetworkCommand, {{"material", m}}))
    {
      return false;
    }
    net = coredcc::graphDefOf(*ctx.library(), renderkit::materialNetwork(*ctx.library(), m));
    net->forEachNode([&](const coredcc::GraphNode &n) {
      (strcmp(n.typeName().c_str(), renderkit::kShaderOutputNode) == 0 ? output : principled) = n.id();
    });
    return checkOk(net->setLiteral(principled, "baseColor", PropValue::ofVec3(0.0, 0.0, 0.0)), "black") &&
           checkOk(net->setLiteral(principled, "emissionStrength", PropValue::ofFloat(1.0)), "strength 1");
  }

  BlockHandle named(const char *type, const char *name)
  {
    BlockHandle found;
    host.context().library()->forEach([&](BlockHandle b, const coredcc::Datablock &d) {
      found = d.type() == coredcc::TypeId::of(type) && strcmp(d.name().c_str(), name) == 0 ? b : found;
    });
    return found;
  }

  bool runWith(const char *id, std::initializer_list<std::pair<const char *, BlockHandle>> pointers)
  {
    coredcc::Context &ctx = host.context();
    const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(id);
    coredcc::PropertyBag in = def->newInputs();
    for (const auto &[name, b] : pointers) {
      CDCC_CHECK(in.set(name, coredcc::detail::pointerTo(*ctx.library(), b)).ok(), "a pointer input");
    }
    return checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), id);
  }

  NodeId add(const char *type)
  {
    coredcc::Result<NodeId> n = net->addNode(type);
    checkOk(n.status(), type);
    return n.ok() ? *n : NodeId();
  }

  void link(NodeId from, const char *out, NodeId to, const char *in)
  {
    checkOk(net->link({from, out}, {to, in}).status(), in);
  }

  Status unlink(NodeId n, const char *input)
  {
    const coredcc::GraphLink *l = net->node(n)->linkInto(input);
    return l ? net->unlink(l->id) : Status();
  }

  void set(NodeId n, const char *param, const PropValue &v)
  {
    checkOk(net->setParam(n, param, v), param);
  }

  void literal(NodeId n, const char *input, const PropValue &v)
  {
    checkOk(net->setLiteral(n, input, v), input);
  }

  /* The top face from (camX, 0, 5); without lights unless `lit`. */
  bool frame(double camX, Linear *out)
  {
    render::extract::ExtractCounts found;
    if (!checkOk(extractor.extract(host.context(), &world, &found), "extracting")) {
      return false;
    }
    if (placed) {
      world.objects[0].world = placement;
    }
    files.beginCall();
    renderer->imageTextures().beginCall();
    render::images::DecodeLimits limits;
    render::images::loadWorldImages(files, folder.c_str(), limits, &world, &found.warnings);
    int unexpected = 0;
    for (const litestl::util::string &w : found.warnings) {
      bool ok = false;
      for (const char *a : allowed) {
        ok = ok || strstr(w.c_str(), a) != nullptr;
      }
      printf("warning%s: %s\n", ok ? " (expected)" : "", w.c_str());
      unexpected += ok ? 0 : 1;
    }
    extracted = found;
    CHECK(unexpected == 0 && world.shaders.size() == 1);
    return draw(camX, out);
  }

  /* `world` as it is, seen so. */
  bool draw(double camX, Linear *out)
  {
    world.camera = render::RenderCamera();
    world.camera.projection = render::Projection::Orthographic;
    world.camera.orthoHeight = viewHeight;
    world.camera.world = render::Mat4d::translation(render::double3(camX, 0.0, 5.0));
    world.lights = render::RenderLights();
    world.lights.sun.intensity = lit ? 3.0f : 0.0f;
    world.lights.sun.direction = render::float3(-0.3f, -0.4f, -1.0f);
    world.lights.environment.color = lit ? render::float3(0.2f, 0.25f, 0.3f) : render::float3(0.0f, 0.0f, 0.0f);
    if (accumulate > 1) {
      render::PointLight panel;
      panel.shape = render::LightShape::Rectangle;
      panel.position = render::double3(0.0, 0.0, 4.0);
      panel.intensity = 1e-7f;
      panel.shadowed = true;
      world.lights.points.append(panel);
    }
    render::FrameSettings fs;
    fs.accumulate = accumulate;
    fs.width = fs.height = kSize;
    fs.samples = samples;
    fs.toneMap = render::ToneMap::Reinhard;
    fs.exposure = float(kPostExposure);
    fs.environmentSize = 64;
    fs.specularSize = 32;
    render::FrameOutputs o;
    if (!checkOk(renderer->render(*cache, world, fs, &o), "rendering")) {
      return false;
    }
    for (const litestl::util::string &p : o.problems) {
      printf("problem: %s\n", p.c_str());
    }
    CHECK(o.problems.size() == 0 && o.counts.programsFailed == 0);
    this->counts = o.counts;
    out->rgb.resize(kSize * kSize * 3);
    for (uint32_t i = 0; i < kSize * kSize; i++) {
      for (int c = 0; c < 3; c++) {
        uint16_t h;
        memcpy(&h, &o.toneMapped.data[int(i * 8 + c * 2)], 2);
        const float y = halfToFloat(h);
        out->rgb[i * 3 + c] = float(double(y) / (1.0 - double(y)) / kPostExposure);
      }
    }
    return o.problems.size() == 0;
  }
};

/* Each pixel well inside the top face against @p expected of its world point, clamped to 0 to 1: the largest
 * difference beyond what the readback rounds. A NaN expected skips the pixel (one on a step of a function). */
[[maybe_unused]] double compare(const Linear &img, double camX, const std::function<V3(V3)> &expected, const char *what,
               double tolerance = kTolerance)
{
  double worst = 0.0;
  int at[2] = {0, 0};
  for (uint32_t py = 0; py < kSize; py++) {
    for (uint32_t px = 0; px < kSize; px++) {
      const float x = float(camX - 1.0 + (px + 0.5) * 2.0 / kSize), y = float(1.0 - (py + 0.5) * 2.0 / kSize);
      if (std::fabs(x) > 0.9f || std::fabs(y) > 0.9f) {
        continue;
      }
      const V3 e = expected(V3{x, y, 1.0f});
      for (int c = 0; c < 3 && !std::isnan(e.x); c++) {
        const double want = std::min(std::max(double(e[c]), 0.0), 1.0);
        const double d = std::fabs(double(img.at(px, py, c)) - want) - kReadback * want;
        if (d > worst) {
          worst = d;
          at[0] = int(px);
          at[1] = int(py);
        }
      }
    }
  }
  printf("%s: the largest difference from the reference, beyond the readback's rounding, is %.2e (pixel %d, %d)\n", what, worst, at[0], at[1]);
  if (!(worst <= tolerance)) {
    printf("FAILED: %s\n", what);
    failures++;
  }
  return worst;
}


} // namespace
