#include "forgedcc/render/extract/materials.h"

#include "coredcc/graph/provider.h"
#include "coredcc/lib/library.h"

#include <cmath>
#include <cstdio>

namespace forgedcc::render::extract {

using coredcc::BlockHandle;
using coredcc::Library;
using litestl::util::string;
using litestl::util::Vector;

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

Extractor::KeptEntry &Networks::updated(const Library &lib, BlockHandle net)
{
  const uint64_t key = net.computeHash();
  if (kept_->lookup_ptr(key) == nullptr) {
    kept_->insert(key, Extractor::KeptEntry());
  }
  Extractor::KeptEntry &k = *kept_->lookup_ptr(key);
  if (updates_.lookup_ptr(key) == nullptr) {
    updates_.insert(key, network::updateNetwork(*coredcc::graphDefOf(lib, net), &k.kept));
  }
  return k;
}

const Vector<string> &Networks::uvSets(const Library &lib, BlockHandle net)
{
  static const Vector<string> none;
  const Extractor::KeptEntry &k = updated(lib, net);
  return k.kept.error.ok() ? k.kept.compiled.uvSets : none;
}

const NetworkEntry &Networks::of(const Library &lib, BlockHandle net)
{
  const uint64_t key = net.computeHash();
  const NetworkEntry *have = entries_.lookup_ptr(key);
  if (have != nullptr) {
    return *have;
  }
  Extractor::KeptEntry &k = updated(lib, net);
  k.lastUsed = extract_;
  switch (*updates_.lookup_ptr(key)) {
    case network::NetworkUpdate::Kept:
      counts_->networksKept++;
      break;
    case network::NetworkUpdate::Refilled:
      counts_->networksRefilled++;
      break;
    case network::NetworkUpdate::Compiled:
      counts_->networksCompiled++;
      break;
  }
  NetworkEntry e;
  if (k.kept.error.ok()) {
    RenderShader sh;
    sh.source = k.kept.compiled.source;
    sh.values = k.kept.compiled.values;
    sh.scatters = k.kept.compiled.scatters;
    e.notes = k.kept.compiled.notes;
    /* A changed path or color space changes no network, so the blocks are read every time. A deleted one has no
     * path: the image is then magenta, with a warning (images/world_images.h). */
    for (const network::NetworkImage &ni : k.kept.compiled.images) {
      RenderImage image;
      image.flagsAt = ni.flagsAt;
      if (const renderkit::Image *block = renderkit::imageOf(lib, lib.find(ni.block))) {
        image.path = block->path;
        image.colorSpace = block->colorSpace;
        /* The color space can change without the network, so this isn't one of the compile's notes. */
        if (ni.numbersFor.size() > 0 && block->colorSpace == int32_t(renderkit::ImageColorSpace::Srgb)) {
          e.notes.append(string("the image '") + lib.get(lib.find(ni.block))->name() + "' is open as srgb, but " + ni.numbersFor +
                         " reads its numbers, so the relief is wrong. Open it with colorSpace='data'.");
        }
      }
      sh.images.append(std::move(image));
    }
    sh.uvSets = k.kept.compiled.uvSets;
    sh.averageBaseColor = k.kept.compiled.averageBaseColor;
    sh.averageEmission = k.kept.compiled.averageEmission;
    world_->shaders.append(std::move(sh));
    e.shader = int32_t(world_->shaders.size()) - 1;
  }
  else {
    e.error = k.kept.error.message();
  }
  entries_.insert(key, std::move(e));
  return *entries_.lookup_ptr(key);
}

RenderMaterial FrameMaterials::of(BlockHandle block)
{
  const uint64_t key = block.computeHash();
  if (converted_.lookup_ptr(key) == nullptr) {
    converted_.insert(key, convert(block));
  }
  return *converted_.lookup_ptr(key);
}

RenderMaterial FrameMaterials::convert(BlockHandle block)
{
  RenderMaterial out;
  const renderkit::Material *m = renderkit::materialOf(lib_, block);
  if (m == nullptr) {
    return out;
  }
  ExtractCounts *counts = counts_;
  const char *name = lib_.get(block)->name().c_str();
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
  const BlockHandle net = renderkit::materialNetwork(lib_, block, &state);
  if (state == renderkit::NetworkState::WrongKind) {
    warn(counts, name, "its network isn't a shading network (a graph of kind render.shader); drew its own values.");
  }
  else if (state == renderkit::NetworkState::Network) {
    const NetworkEntry &e = networks_.of(lib_, net);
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

const renderkit::MaterialsByName &FrameMaterials::byName()
{
  if (!byName_) {
    byName_.emplace(lib_);
  }
  return *byName_;
}

NamedMaterials FrameMaterials::meaningOf(BlockHandle object, BlockHandle data, const MeshNames &names)
{
  NamedMaterials out;
  for (const string &name : names.names) {
    out.byName.append(renderkit::materialForName(lib_, object, data, std::string_view(name.c_str(), size_t(name.size())), byName()));
  }
  out.rest = renderkit::materialForName(lib_, object, data, std::string_view(), byName());
  return out;
}

void FrameMaterials::addUvSets(BlockHandle block, Vector<string> *sets)
{
  renderkit::NetworkState state = renderkit::NetworkState::None;
  const BlockHandle net = block ? renderkit::materialNetwork(lib_, block, &state) : BlockHandle();
  if (state != renderkit::NetworkState::Network) {
    return;
  }
  for (const string &set : networks_.uvSets(lib_, net)) {
    bool had = false;
    for (const string &s : *sets) {
      had = had || s == set;
    }
    if (!had) {
      sets->append(set);
    }
  }
}

void FrameMaterials::addUvSets(const NamedMaterials &m, const NamedMesh &mesh, bool partsKnown, Vector<string> *sets)
{
  if (partsKnown && mesh.tooMany == 0) {
    for (const NamedMesh::Part &part : mesh.parts) {
      addUvSets(m.of(part.name).material, sets);
    }
    return;
  }
  for (int i = 0; !partsKnown && i < int(m.byName.size()); i++) {
    addUvSets(m.byName[i].material, sets);
  }
  addUvSets(m.rest.material, sets);
}

void FrameMaterials::place(NamedMaterials *m, const NamedMesh &mesh)
{
  if (m->placed) {
    return;
  }
  m->placed = true;
  /* Each block that is used, in the order of its first part, with the area of all its parts. */
  struct Used {
    BlockHandle block;
    double area = 0.0;
  };
  Vector<Used> used;
  for (const NamedMesh::Part &part : mesh.parts) {
    const BlockHandle block = m->of(part.name).material;
    int at = 0;
    while (at < int(used.size()) && !(used[at].block == block)) {
      at++;
    }
    if (at == int(used.size())) {
      used.append({block, 0.0});
    }
    used[at].area += part.area;
  }
  if (used.size() < 2) {
    m->material = of(used.size() == 0 ? m->rest.material : used[0].block);
    return;
  }
  m->partMaterials = int32_t(world_->partMaterials.size());
  for (const NamedMesh::Part &part : mesh.parts) {
    world_->partMaterials.append(of(m->of(part.name).material));
  }
  int largest = 0;
  for (int i = 1; i < int(used.size()); i++) {
    largest = used[i].area > used[largest].area ? i : largest;
  }
  m->material = of(used[largest].block);
}

} // namespace forgedcc::render::extract
