#include "forgedcc/render/bounced_light.h"

#include "forgedcc/gpu/textures.h"
#include "forgedcc/render/cache.h"
#include "forgedcc/render/environment.h"
#include "forgedcc/render/gather/gather.h"
#include "forgedcc/render/gather/sampling.h"
#include "forgedcc/render/gather/scene.h"
#include "forgedcc/render/pipeline/handles.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace forgedcc::render {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;
using namespace pipeline;

namespace {

using float4 = litestl::math::Vec<float, 4>;

constexpr WGPUTextureFormat kLightFormat = WGPUTextureFormat_RGBA16Float;
constexpr WGPUTextureFormat kPointsFormat = WGPUTextureFormat_RGBA32Float;

class Hash {
public:
  template <typename T> void add(const T &value)
  {
    static_assert(sizeof(float3) == 12 && sizeof(double3) == 24, "no bytes between that nobody sets");
    bytes(&value, sizeof(T));
  }
  void bytes(const void *data, size_t size)
  {
    for (size_t i = 0; i < size; i += sizeof(uint64_t)) {
      uint64_t part = 0;
      memcpy(&part, static_cast<const char *>(data) + i, (std::min)(sizeof(part), size - i));
      h_ = gather::mixed(h_ ^ part);
    }
  }
  uint64_t value() const
  {
    return h_;
  }

private:
  uint64_t h_ = 0x9E3779B97F4A7C15ull;
};

void addColor(Hash *h, const RenderShader &shader, const AverageColor &average)
{
  h->add(int(average.known));
  h->add(average.color);
  if (average.image < 0 || average.image >= int32_t(shader.images.size())) {
    return;
  }
  const RenderImage &image = shader.images[average.image];
  h->bytes(image.path.c_str(), image.path.size());
  h->add(image.colorSpace);
  h->add(image.generation);
  h->add(int(image.pixels != nullptr));
}

/* What gather/material.h reads of a material. Its roughness, say, changes no gathered light. */
void addMaterial(Hash *h, const RenderWorld &world, const RenderMaterial &m)
{
  h->add(m.baseColor);
  h->add(m.emission);
  h->add(int(m.shader >= 0));
  if (m.shader >= 0) {
    addColor(h, world.shaders[m.shader], world.shaders[m.shader].averageBaseColor);
    addColor(h, world.shaders[m.shader], world.shaders[m.shader].averageEmission);
  }
}

void addLight(Hash *h, const PointLight &l)
{
  h->add(l.position);
  h->add(l.color);
  h->add(l.intensity);
  h->add(l.shape);
  h->add(l.right);
  h->add(l.up);
  h->add(l.radius);
  h->add(l.spotAngle);
  h->add(l.spotBlend);
  h->add(l.direction);
  h->add(int(l.shadowed));
}

uint64_t hashOf(const RenderWorld &world, const FrameSettings &settings, uint32_t environment)
{
  Hash h;
  h.add(settings.width);
  h.add(settings.height);
  h.add(settings.bouncedLight.rays);
  h.add(world.camera.projection);
  h.add(world.camera.world);
  h.add(world.camera.fovY);
  h.add(world.camera.orthoHeight);
  h.add(world.camera.nearClip);
  h.add(world.camera.farClip);
  h.add(world.shading.exposure);
  const SunLight &sun = world.lights.sun;
  h.add(sun.direction);
  h.add(sun.color);
  h.add(sun.intensity);
  h.add(int(sun.shadowed));
  h.add(sun.angle);
  h.add(environment);
  h.add(world.lights.environment.intensity);
  h.add(uint64_t(world.lights.points.size()));
  for (const PointLight &l : world.lights.points) {
    addLight(&h, l);
  }
  if (hasCopies(world)) {
    /* With a cut it depends on what the cut left out, which nothing else here has. */
    h.add(gather::sceneCentre(world));
  }
  const MeshIndex meshes(world);
  for (const RenderObject &o : world.objects) {
    if (!o.visible) {
      continue;
    }
    const auto addPart = [&](const RenderMaterial &m, int part) {
      h.add(part);
      addMaterial(&h, world, m);
    };
    const RenderMesh *mesh = meshes.find(o.mesh);
    const RenderPlacements *copies = meshes.placements(o.placements);
    h.add(o.mesh);
    h.add(o.placements);
    h.add(o.world);
    h.add(int(o.castsShadows));
    if (mesh != nullptr) {
      h.add(mesh->version);
      forEachMaterial(world, o, mesh, addPart);
    }
    if (copies == nullptr) {
      continue;
    }
    h.add(copies->version);
    h.add(copies->meshVersion);
    for (const RenderPlacements::Group &g : copies->groups) {
      const RenderMesh *copied = meshes.find(g.mesh);
      h.add(g.mesh);
      h.add(copied->version);
      forEachGroupMaterial(world, o, g, copied, addPart);
    }
  }
  return h.value();
}

/* What the user should know of light that was gathered all the same. */
void addProblems(uint32_t flat, uint64_t glowing, Vector<string> *problems)
{
  char text[320];
  if (flat > 0) {
    snprintf(text, sizeof(text),
             "Bounced light leaves out %u %s scaled to nothing along an axis: %s no light and %s none.", flat,
             flat == 1 ? "copy that is" : "copies that are", flat == 1 ? "it blocks" : "they block",
             flat == 1 ? "gives" : "give");
    problems->append(string(text));
  }
  if (glowing > gather::kMostGlowingInCopies) {
    snprintf(text, sizeof(text),
             "The copies have %llu glowing triangles, and bounced light aims rays at no more than %llu. So it finds these "
             "only by chance, which gives the same light on average but more noise. Let fewer copies glow, or raise "
             "bouncedLight.rays.",
             static_cast<unsigned long long>(glowing), static_cast<unsigned long long>(gather::kMostGlowingInCopies));
    problems->append(string(text));
  }
}

/* A unit vector on an octahedron unfolded into a square, 8 bits each way: within a degree. */
uint32_t packNormal(const float3 &n)
{
  const float size = std::fabs(n[0]) + std::fabs(n[1]) + std::fabs(n[2]);
  float x = n[0] / size, y = n[1] / size;
  if (n[2] < 0.0f) {
    const float turned = (1.0f - std::fabs(y)) * (x < 0.0f ? -1.0f : 1.0f);
    y = (1.0f - std::fabs(x)) * (y < 0.0f ? -1.0f : 1.0f);
    x = turned;
  }
  const auto byte = [](float v) { return uint32_t(std::lround((v * 0.5f + 0.5f) * 255.0f)); };
  return byte(x) | byte(y) << 8;
}

/* Between a point and the next: 15 linked, 1 to 14 where the wall is, 0 two surfaces. gathered.slang reads it. */
uint32_t packLink(bool linked, float wall)
{
  return linked ? 15 : wall < 0.0f ? 0 : 1 + (std::min)(uint32_t(wall * 14.0f), 13u);
}

} // namespace

BouncedLight::~BouncedLight()
{
  for (Texture *t : {&light_, &points_, &noLight_, &noPoints_}) {
    drop(t);
  }
}

void BouncedLight::make(Texture *t, const char *label, uint32_t width, uint32_t height, WGPUTextureFormat format)
{
  t->texture = makeTexture(device_, label, width, height, format,
                           WGPUTextureUsage(WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst));
  t->view = wgpuTextureCreateView(t->texture, nullptr);
}

void BouncedLight::drop(Texture *t)
{
  release(t->view, wgpuTextureViewRelease);
  destroyTexture(t->texture);
}

Status BouncedLight::init()
{
  device_.pushErrorScopes();
  make(&noLight_, "no bounced light", 1, 1, kLightFormat);
  make(&noPoints_, "no gathered points", 1, 1, kPointsFormat);
  return device_.popErrorScopes("bounced light's stand-ins");
}

Status BouncedLight::check(const BouncedLightSettings &settings)
{
  if (settings.rays < 4 || settings.rays > 256) {
    char buf[96];
    snprintf(buf, sizeof(buf), "bouncedLight.rays is %d: it must be from 4 to 256", settings.rays);
    return Status::error(StatusCode::InvalidArgument, buf);
  }
  return Status();
}

string BouncedLight::refusal(const RenderWorld &world)
{
  return gather::tooLarge(world, MeshIndex(world));
}

Status BouncedLight::update(RenderCache &cache, const RenderWorld &world, const FrameSettings &settings,
                            uint32_t environment, FrameCounts *counts, bool *remade)
{
  const uint64_t hash = hashOf(world, settings, environment);
  if (document_ == cache.serial() && hash_ == hash) {
    return Status();
  }
  gather::GatherSettings gs;
  gs.rays = settings.bouncedLight.rays;
  gather::Gathered g;
  Status s = cache.gatherer().gather(world, gs, settings.width, settings.height, &g);
  if (s.ok() && g.warning.size() > 0) {
    s = Status::error(StatusCode::Internal, g.warning); /* refusal() comes first */
  }
  if (!s.ok()) {
    return s;
  }
  counts->gatherMilliseconds = g.times.total * 1000.0;
  counts->gatherRays = uint64_t(g.counts.rays());
  problems_.clear();
  addProblems(g.flatCopies, g.glowingInCopies, &problems_);

  const int count = int(g.points.size());
  Vector<uint16_t> light;
  Vector<float4> points;
  light.resize(size_t(count) * 4);
  points.resize(size_t(count));
  const double3 toOrigin = g.centre - world.camera.world.point(double3(0.0, 0.0, 0.0));
  for (int i = 0; i < count; i++) {
    const gather::GatherPoint &p = g.points[i];
    for (int k = 0; k < 4; k++) {
      light[i * 4 + k] = floatToHalf((std::min)(g.light[i][k], 65000.0f));
    }
    const double3 at = p.position + toOrigin;
    const uint32_t bits = packNormal(p.normal) | packLink(g.links[i] & gather::kLinkRight, g.walls[i][0]) << 16 |
                          packLink(g.links[i] & gather::kLinkDown, g.walls[i][1]) << 20;
    points[i] = p.triangle < 0 ? float4(0.0f, 0.0f, 0.0f, -1.0f) :
                                 float4(float(at[0]), float(at[1]), float(at[2]), float(bits));
  }

  /* From here on the textures may hold a part of each: they hold nothing until all is written. */
  document_ = 0;
  if (g.width > width_ || g.height > height_) {
    const uint32_t w = (std::max)(g.width, width_), h = (std::max)(g.height, height_);
    *remade = true;
    width_ = height_ = 0;
    drop(&light_);
    drop(&points_);
    device_.pushErrorScopes();
    make(&light_, "bounced light", w, h, kLightFormat);
    make(&points_, "gathered points", w, h, kPointsFormat);
    s = device_.popErrorScopes("bounced light's textures");
    if (!s.ok()) {
      drop(&light_);
      drop(&points_);
      return s;
    }
    width_ = w;
    height_ = h;
  }
  gpu::TextureRegion region;
  region.width = g.width;
  region.height = g.height;
  region.texture = light_.texture;
  s = gpu::uploadTexture(device_, region, light.data(), light.size() * sizeof(uint16_t));
  if (s.ok()) {
    region.texture = points_.texture;
    s = gpu::uploadTexture(device_, region, points.data(), points.size() * sizeof(float4));
  }
  if (!s.ok()) {
    return s;
  }
  counts->bytesUploaded += light.size() * sizeof(uint16_t) + points.size() * sizeof(float4);
  document_ = cache.serial();
  hash_ = hash;
  return Status();
}

} // namespace forgedcc::render
