#include "forgedcc/render/extract/extract.h"

#include "coredcc/graph/provider.h"
#include "coredcc/graph/socket_type.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/capabilities.h"
#include "coredcc/scene/evaluated.h"
#include "coredcc/scene/scene.h"

#include "forgedcc/render/network/compile.h"

#include "renderkit/renderkit.h"

#include "litestl/util/alloc.h"

#include <cmath>
#include <cstdio>

namespace forgedcc::render::extract {

using coredcc::BlockHandle;
using coredcc::Library;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;

float exposureScale(double ev100)
{
  return float(1.0 / (1.2 * std::exp2(ev100)));
}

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

/* A network as the world has it this frame: its row of `shaders`, or -1 and why it can't be drawn. */
struct NetworkEntry {
  int32_t shader = -1;
  litestl::util::string error;
  Vector<litestl::util::string> notes;
};

/* What one frame draws, by network, so a network that several materials share is updated once. Each network's
 * compile is kept between frames (`kept`), so an unchanged one is neither flattened nor compiled (§7). */
struct Networks {
  litestl::util::Map<uint64_t, NetworkEntry> entries;
  litestl::util::Map<uint64_t, Extractor::KeptEntry> *kept = nullptr;
  uint64_t extract = 0;
  ExtractCounts *counts = nullptr;

  const NetworkEntry &of(const Library &lib, BlockHandle net, RenderWorld *world)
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
};

void warn(ExtractCounts *counts, const char *material, const char *text, const char *after = "")
{
  counts->warnings.append(litestl::util::string("Material '") + material + "': " + text + after);
}

/* The render material of `block` (a render.Material), or the default for a null handle. */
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

/* A mesh keeps UV sets nobody asks for any more, up to this many in all, so that going back to one builds nothing. */
constexpr size_t kKeptUvSets = 8;
/* The names a warning lists. */
constexpr int kListedUvSets = 8;

bool has(const Vector<string> &names, const string &name)
{
  for (const string &n : names) {
    if (n == name) {
      return true;
    }
  }
  return false;
}

/* What a person should know of UV set @p name, asked for by @p object's material. */
Vector<string> uvWarnings(const string &object, const string &name, const GeometrySource::BuildCounts &built,
                          const GeometrySource::BuildCounts::Uvs &uvs)
{
  Vector<string> out;
  const string who = string("'") + object + "'";
  if (!uvs.found) {
    string text = who + " has no UV set '" + name + "', so images placed by it show one color.";
    for (int i = 0; i < int(built.uvNames.size()) && i < kListedUvSets; i++) {
      text += string(i == 0 ? " It has '" : ", '") + built.uvNames[i] + "'";
    }
    if (built.uvNames.size() == 0) {
      text += " It has none.";
    }
    else {
      text += int(built.uvNames.size()) > kListedUvSets ? " and more." : ".";
    }
    out.append(text);
    return out;
  }
  char count[48];
  if (uvs.unset > 0) {
    snprintf(count, sizeof(count), "%u of %u faces of ", uvs.unset, built.faces);
    out.append(string(count) + who + " have no UVs in the set '" + name + "', so images placed by it show one color there.");
  }
  if (uvs.inner > 0) {
    snprintf(count, sizeof(count), "%u of %u faces of ", uvs.inner, built.faces);
    out.append(string(count) + who + " are curved or have points inside. Their UVs in the set '" + name +
               "' can't be drawn yet, so images placed by it show one color there. Use Box for them.");
  }
  return out;
}

} // namespace

Extractor::Extractor()
{
  sources_.append(newComplexSource());
}

Extractor::~Extractor()
{
  for (GeometrySource *s : sources_) {
    litestl::alloc::Delete(s);
  }
}

BlockHandle Extractor::objectOf(uint32_t id) const
{
  const uint64_t *key = objects_.lookup_ptr(id);
  BlockHandle h;
  if (key != nullptr) {
    h.index = uint32_t(*key);
    h.generation = uint32_t(*key >> 32);
  }
  return h;
}

BlockHandle Extractor::dataOf(uint32_t id) const
{
  const uint64_t *key = data_.lookup_ptr(id);
  BlockHandle h;
  if (key != nullptr) {
    h.index = uint32_t(*key);
    h.generation = uint32_t(*key >> 32);
  }
  return h;
}

coredcc::StableRef Extractor::faceRef(const Library &lib, BlockHandle data, uint32_t number) const
{
  const MeshEntry *entry = meshes_.lookup_ptr(data.computeHash());
  if (entry == nullptr || entry->source == nullptr || !lib.get(data)) {
    return coredcc::StableRef();
  }
  return entry->source->faceRef(lib, data, number);
}

Status Extractor::extract(coredcc::Context &ctx, RenderWorld *world, ExtractCounts *counts,
                          const ExtractOptions &options)
{
  *counts = ExtractCounts();
  if (!ctx.scene()) {
    return Status::error(StatusCode::FailedPrecondition, "the document has no scene to render");
  }
  CDCC_TRY(coredcc::evaluateScene(ctx));
  const coredcc::Scene *scene = coredcc::activeScene(ctx);
  const Library &lib = *ctx.library();
  const std::span<const coredcc::ObjectEval> results = scene->results();
  const Vector<BlockHandle> &handles = scene->evaluatedObjects();

  litestl::util::Map<uint64_t, int> used;
  litestl::util::Map<uint64_t, RenderMaterial> materials;
  litestl::util::Map<uint64_t, Asked> asked;
  Vector<Drawn> drawn;
  Networks networks;
  networks.kept = &networks_;
  networks.extract = ++extracts_;
  networks.counts = counts;
  world->objects.clear();
  world->shaders.clear();
  /* Exposure is the GPU's, so a network's computed emission gets it too (C4 §6); lights stay pre-exposed. */
  world->shading.exposure = options.exposure;
  const coredcc::LuminanceWeights lw = ctx.runtime().ext<coredcc::SocketTypeRegistry>().luminanceWeights();
  world->shading.luminance = float3(float(lw.r), float(lw.g), float(lw.b));
  for (size_t i = 0; i < results.size(); i++) {
    const coredcc::ObjectEval &e = results[i];
    if (!e.member) {
      continue;
    }
    const bool hidden = (e.flags & uint32_t(coredcc::ObjectFlags::Hidden)) != 0;
    GeometrySource *source = nullptr;
    if (e.data && lib.get(e.data) != nullptr) {
      for (GeometrySource *s : sources_) {
        source = source == nullptr && s->handles(lib, e.data) ? s : source;
      }
    }
    if (renderkit::lightOf(lib, e.data) != nullptr) {
      counts->lights++;
      continue;
    }
    if (renderkit::cameraOf(lib, e.data) != nullptr) {
      counts->cameras++;
      continue;
    }
    if (hidden || e.status != coredcc::EvalStatus::Ok || source == nullptr) {
      counts->objectsSkipped++;
      continue;
    }

    /* Each material is converted, and reported, once a frame. */
    const BlockHandle material = renderkit::assignedMaterial(lib, handles[int(i)], e.data);
    const RenderMaterial *seen = materials.lookup_ptr(material.computeHash());
    if (seen == nullptr) {
      materials.insert(material.computeHash(), materialFor(lib, material, counts, networks, world));
      seen = materials.lookup_ptr(material.computeHash());
    }
    drawn.append({i, source, *seen});
    const uint64_t meshId = e.data.computeHash();
    if (asked.lookup_ptr(meshId) == nullptr) {
      asked.insert(meshId, Asked());
    }
    Asked &of = *asked.lookup_ptr(meshId);
    if (seen->shader >= 0 && world->shaders[seen->shader].uvSets.size() > 0) {
      if (of.names.size() == 0) {
        of.object = lib.get(handles[int(i)])->name();
      }
      for (const string &name : world->shaders[seen->shader].uvSets) {
        if (!has(of.names, name)) {
          of.names.append(name);
        }
      }
    }
  }

  for (const Drawn &d : drawn) {
    const coredcc::ObjectEval &e = results[d.index];
    const BlockHandle object = handles[int(d.index)];
    const uint64_t meshId = e.data.computeHash();
    if (!used.contains(meshId)) {
      CDCC_TRY(buildMesh(lib, e.data, d.source, *asked.lookup_ptr(meshId), world, counts));
    }
    used.insert(meshId, 0);

    const uint64_t objectKey = object.computeHash();
    const uint32_t *have = ids_.lookup_ptr(objectKey);
    uint32_t id;
    if (have != nullptr) {
      id = *have;
    }
    else {
      id = nextId_++;
      ids_.insert(objectKey, id);
      objects_.insert(id, objectKey);
    }
    data_.add_overwrite(id, meshId);
    RenderObject o;
    o.id = id;
    o.mesh = meshId;
    o.world = Mat4d::fromColumns(static_cast<const double *>(e.dataWorld()));
    o.source = objectKey;
    o.castsShadows = renderkit::castsShadows(lib, object);
    o.material = d.material;
    world->objects.append(o);
    counts->objects++;
  }

  /* Meshes no object uses any more go, with what the extractor knew of them. */
  for (int i = int(world->meshes.size()) - 1; i >= 0; i--) {
    if (!used.contains(world->meshes[i].id)) {
      meshes_.remove(world->meshes[i].id);
      world->meshes.remove_at(i);
    }
  }
  /* So do networks this extract didn't draw. Drawn again later, one is compiled to text again, which costs
   * little; the renderer keeps its program for 8 renders. */
  Vector<uint64_t> stale;
  for (const uint64_t key : networks_.keys()) {
    if (networks_.lookup_ptr(key)->lastUsed != extracts_) {
      stale.append(key);
    }
  }
  for (const uint64_t key : stale) {
    networks_.remove(key);
  }
  return Status();
}

Status Extractor::buildMesh(const Library &lib, BlockHandle data, GeometrySource *source, const Asked &asked,
                            RenderWorld *world, ExtractCounts *counts)
{
  const uint64_t meshId = data.computeHash();
  if (meshes_.lookup_ptr(meshId) == nullptr) {
    meshes_.insert(meshId, MeshEntry());
  }
  MeshEntry &entry = *meshes_.lookup_ptr(meshId);
  const uint64_t version = source->version(lib, data);
  RenderMesh *mesh = const_cast<RenderMesh *>(world->findMesh(meshId));
  const bool current = mesh != nullptr && entry.source == source && entry.sourceVersion == version;
  bool lacks = false;
  for (const string &name : asked.names) {
    lacks = lacks || mesh == nullptr || mesh->findUvSet(name) == nullptr;
  }
  if (!current || lacks) {
    Vector<string> sets = asked.names;
    for (int i = 0; current && i < int(entry.uvSets.size()) && sets.size() < kKeptUvSets; i++) {
      if (!has(sets, entry.uvSets[i].name)) {
        sets.append(entry.uvSets[i].name);
      }
    }
    if (mesh == nullptr) {
      world->meshes.append(RenderMesh());
      mesh = &world->meshes.last();
      mesh->id = meshId;
    }
    mesh->positions.clear();
    mesh->normals.clear();
    mesh->indices.clear();
    mesh->faces.clear();
    mesh->sides.clear();
    mesh->spaces.clear();
    mesh->uvSets.clear();
    mesh->spacesLost = false;
    mesh->changedVertices.clear();
    mesh->changedIndices.clear();
    GeometrySource::BuildCounts built;
    CDCC_TRY(source->build(lib, data, std::span<const string>(sets.data(), sets.size()), mesh, &built));
    mesh->computeBounds();
    mesh->version = ++entry.version;
    entry.source = source;
    entry.sourceVersion = version;
    entry.uvSets.clear();
    for (int i = 0; i < int(sets.size()); i++) {
      entry.uvSets.append({sets[i], uvWarnings(asked.object, sets[i], built, built.uvs[i])});
    }
    counts->meshesBuilt++;
    counts->facesSkipped += built.skipped;
    counts->facesUnnumbered += built.unnumbered;
    if (built.unnumbered > 0) {
      char text[192];
      snprintf(text, sizeof(text),
               "%u faces of one object's data are past face number %.0f and have none: faceAt says \"\" there.",
               built.unnumbered, double(kMaxFaceNumber));
      counts->warnings.append(string(text));
    }
  }
  for (const MeshEntry::UvSet &set : entry.uvSets) {
    for (int i = 0; has(asked.names, set.name) && i < int(set.warnings.size()); i++) {
      counts->warnings.append(set.warnings[i]);
    }
  }
  return Status();
}

} // namespace forgedcc::render::extract
