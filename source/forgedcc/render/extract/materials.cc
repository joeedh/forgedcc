#include "forgedcc/render/extract/materials.h"

#include "coredcc/graph/provider.h"
#include "coredcc/lib/library.h"

#include "renderkit/renderkit.h"

#include <cmath>
#include <cstdio>

namespace forgedcc::render::extract {

using coredcc::BlockHandle;
using coredcc::Library;

namespace {

/* A value in [lo, hi]: one outside is clamped, one that isn't a number is `fallback`; either is reported. */
float drawable(float v, float lo, float hi, float fallback, const char *what, const char *material,
               ExtractCounts *counts)
{
  if (v >= lo && v <= hi) {
    return v;
  }
  const float drawn = std::isfinite(v) ? (v < lo ? lo : hi) : fallback;
  char text[256];
  snprintf(text, sizeof(text), "Material '%s': its %s, %g, is outside %g to %g; drew it as %g.", material, what,
           double(v), double(lo), double(hi), double(drawn));
  counts->warnings.append(litestl::util::string(text));
  return drawn;
}

void warn(ExtractCounts *counts, const char *material, const char *text, const char *after = "")
{
  counts->warnings.append(litestl::util::string("Material '") + material + "': " + text + after);
}

} // namespace

const NetworkEntry &Networks::of(const Library &lib, BlockHandle net, RenderWorld *world)
{
  const uint64_t key = net.computeHash();
  const NetworkEntry *have = entries.lookup_ptr(key);
  if (have != nullptr) {
    return *have;
  }
  if (kept->lookup_ptr(key) == nullptr) {
    kept->insert(key, Extractor::KeptEntry());
  }
  Extractor::KeptEntry &k = *kept->lookup_ptr(key);
  k.lastUsed = extract;
  switch (network::updateNetwork(*coredcc::graphDefOf(lib, net), &k.kept)) {
    case network::NetworkUpdate::Kept:
      counts->networksKept++;
      break;
    case network::NetworkUpdate::Refilled:
      counts->networksRefilled++;
      break;
    case network::NetworkUpdate::Compiled:
      counts->networksCompiled++;
      break;
  }
  NetworkEntry e;
  if (k.kept.error.ok()) {
    RenderShader sh;
    sh.source = k.kept.compiled.source;
    sh.values = k.kept.compiled.values;
    sh.scatters = k.kept.compiled.scatters;
    /* A changed path or color space changes no network, so the blocks are read every time. A deleted one has no
     * path: the image is then magenta, with a warning (images/world_images.h). */
    for (const network::NetworkImage &ni : k.kept.compiled.images) {
      RenderImage image;
      image.flagsAt = ni.flagsAt;
      if (const renderkit::Image *block = renderkit::imageOf(lib, lib.find(ni.block))) {
        image.path = block->path;
        image.colorSpace = block->colorSpace;
      }
      sh.images.append(std::move(image));
    }
    sh.uvSets = k.kept.compiled.uvSets;
    sh.averageBaseColor = k.kept.compiled.averageBaseColor;
    sh.averageEmission = k.kept.compiled.averageEmission;
    world->shaders.append(std::move(sh));
    e.shader = int32_t(world->shaders.size()) - 1;
    e.notes = k.kept.compiled.notes;
  }
  else {
    e.error = k.kept.error.message();
  }
  entries.insert(key, std::move(e));
  return *entries.lookup_ptr(key);
}

RenderMaterial materialFor(const Library &lib, BlockHandle block, ExtractCounts *counts, Networks &networks,
                           RenderWorld *world)
{
  RenderMaterial out;
  const renderkit::Material *m = renderkit::materialOf(lib, block);
  if (m == nullptr) {
    return out;
  }
  const char *name = lib.get(block)->name().c_str();
  const renderkit::Material def;
  for (int c = 0; c < 3; c++) {
    out.baseColor[c] = drawable(m->baseColor[c], 0.0f, 1.0f, def.baseColor[c], "base color", name, counts);
  }
  out.metallic = drawable(m->metallic, 0.0f, 1.0f, def.metallic, "metallic", name, counts);
  out.roughness = drawable(m->roughness, 0.0f, 1.0f, def.roughness, "roughness", name, counts);
  const float strength =
      drawable(m->emissionStrength, 0.0f, 3.0e38f, def.emissionStrength, "emission strength", name, counts);
  for (int c = 0; c < 3; c++) {
    out.emission[c] = drawable(m->emission[c], 0.0f, 1.0f, def.emission[c], "emission color", name, counts) *
                      strength;
  }
  out.subsurface = drawable(m->subsurface, 0.0f, 1.0f, def.subsurface, "subsurface", name, counts);
  float3 radius;
  for (int c = 0; c < 3; c++) {
    radius[c] = drawable(m->subsurfaceRadius[c], 0.0f, 3.0e38f, def.subsurfaceRadius[c], "subsurface radius", name,
                         counts);
  }
  out.scatterDistance = scatterDistanceOf(
      radius, drawable(m->subsurfaceScale, 0.0f, 3.0e38f, def.subsurfaceScale, "subsurface scale", name, counts));
  /* A network draws the main pass; the fields above stay for the other passes, and for a program that fails. */
  renderkit::NetworkState state = renderkit::NetworkState::None;
  const BlockHandle net = renderkit::materialNetwork(lib, block, &state);
  if (state == renderkit::NetworkState::WrongKind) {
    warn(counts, name, "its network isn't a shading network (a graph of kind render.shader); drew its own values.");
  }
  else if (state == renderkit::NetworkState::Network) {
    const NetworkEntry &e = networks.of(lib, net, world);
    out.shader = e.shader;
    if (e.shader < 0) {
      warn(counts, name, e.error.c_str(), "; drew its own values.");
    }
    for (const litestl::util::string &note : e.notes) {
      warn(counts, name, note.c_str());
    }
  }
  return out;
}

} // namespace forgedcc::render::extract
