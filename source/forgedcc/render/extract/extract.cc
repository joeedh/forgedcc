#include "forgedcc/render/extract/extract.h"

#include "coredcc/graph/provider.h"
#include "coredcc/graph/socket_type.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/active_attributes.h"
#include "coredcc/scene/capabilities.h"
#include "coredcc/scene/evaluated.h"
#include "coredcc/scene/scene.h"

#include "forgedcc/render/network/compile.h"

#include "renderkit/renderkit.h"

#include <cmath>
#include <cstdio>
#include <optional>
#include <string>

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

/* What a person should know of UV set @p name, asked for by @p object's material; "" is the active set, @p active. */
Vector<string> uvWarnings(const string &object, const string &name, const string &active, const MeshFacts &facts, int set)
{
  Vector<string> out;
  const string who = string("'") + object + "'";
  const string which = name.size() > 0 ? string("the set '") + name + "'" : string("its active UV set ('") + active + "')";
  if (!facts.uvFound[set]) {
    string text = who + " has no UV set '" + name + "', so images placed by it show one color.";
    if (name.size() == 0 && active.size() == 0) {
      text = who + " has no active UV set, so images placed by it show one color. Set its data's "
                   "activeAttributes.uvSet, or name a set in the UV Map node.";
    }
    else if (name.size() == 0) {
      text = who + " has no UV set '" + active + "', which is its active set, so images placed by it show one color.";
    }
    for (int i = 0; i < int(facts.uvNames.size()) && i < kListedUvSets; i++) {
      text += string(i == 0 ? " It has '" : ", '") + facts.uvNames[i] + "'";
    }
    if (facts.uvNames.size() > 0) {
      text += int(facts.uvNames.size()) > kListedUvSets ? " and more." : ".";
    }
    else if (facts.complex) { /* another kind of block doesn't say */
      text += " It has none.";
    }
    out.append(text);
    return out;
  }
  if (!facts.complex) {
    return out;
  }
  const FaceFacts::Uvs &uvs = facts.faces.uvs[set];
  char count[48];
  if (uvs.unset > 0) {
    snprintf(count, sizeof(count), "%u of %u faces of ", uvs.unset, facts.faces.drawn);
    out.append(string(count) + who + " have no UVs in " + which + ", so images placed by it show one color there.");
  }
  if (uvs.inner > 0) {
    snprintf(count, sizeof(count), "%u of %u faces of ", uvs.inner, facts.faces.drawn);
    out.append(string(count) + who + " are curved or have points inside. Their UVs in " + which +
               " can't be drawn yet, so images placed by it show one color there. Use Box for them.");
  }
  return out;
}

/* A script's renderGeometry ran between `epoch` and now; it must not have changed the document, whose blocks this
 * extract is walking. `who` names the object, else `block` does. */
Status unchangedBy(const Library &lib, uint64_t epoch, BlockHandle block, const string &who = string());

/* A change fails the frame. A throw from the same call is part of that failure, so it is taken and not left
 * pending, where the next frame would report it as no object's. */
Status unchangedOrTaken(coredcc::Context &ctx, Status changed)
{
  if (!changed.ok() && ctx.runtime().hasStickyError()) {
    (void)ctx.runtime().takeStickyError();
  }
  return changed;
}

Status unchangedBy(const Library &lib, uint64_t epoch, BlockHandle block, const string &who)
{
  if (lib.epoch() == epoch) {
    return Status();
  }
  const string name = who.size() > 0 ? who : (lib.get(block) ? lib.get(block)->name() : string("?"));
  return Status::error(StatusCode::FailedPrecondition,
                       (string("The script of object '") + name +
                        "' changed the document while giving its geometry. renderGeometry must only read.")
                           .c_str());
}

} // namespace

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
  return entry == nullptr || entry->failed ? coredcc::StableRef() : extract::faceRef(lib, data, entry->read, number);
}

Status Extractor::extract(coredcc::Context &ctx, RenderWorld *world, ExtractCounts *counts,
                          const ExtractOptions &options)
{
  *counts = ExtractCounts();
  unreadable_.clear();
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
  /* An error pending now is no object's. One that a script's `version` leaves below is taken at once, so none is
   * pending at the next object's. */
  if (ctx.runtime().hasStickyError()) {
    return ctx.runtime().takeStickyError();
  }
  for (size_t i = 0; i < results.size(); i++) {
    const coredcc::ObjectEval &e = results[i];
    if (!e.member) {
      continue;
    }
    const bool hidden = (e.flags & uint32_t(coredcc::ObjectFlags::Hidden)) != 0;
    if (renderkit::lightOf(lib, e.data) != nullptr) {
      counts->lights++;
      continue;
    }
    if (renderkit::cameraOf(lib, e.data) != nullptr) {
      counts->cameras++;
      continue;
    }
    BlockHandle source;
    std::optional<double> version;
    if (!hidden && e.status == coredcc::EvalStatus::Ok) {
      /* A script's object type gives its own geometry, and has no data block. */
      const bool own = !e.data && lib.query<coredcc::RenderGeometry>(handles[int(i)]);
      source = own ? handles[int(i)] : e.data;
      /* A script's throw comes back as 0.0 and the sticky error, which is that object's alone. */
      const uint64_t epoch = lib.epoch();
      version = geometryVersion(lib, source);
      CDCC_TRY(unchangedOrTaken(ctx, unchangedBy(lib, epoch, handles[int(i)])));
      if (ctx.runtime().hasStickyError()) {
        const Status thrown = ctx.runtime().takeStickyError();
        counts->warnings.append(string("Object '") + lib.get(handles[int(i)])->name() +
                                "' wasn't drawn: its renderGeometry.version failed: " + thrown.message() + ".");
        unreadable_.append(handles[int(i)]);
        counts->objectsSkipped++;
        continue;
      }
    }
    if (!version) {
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
    drawn.append({i, *seen, source});
    const uint64_t meshId = source.computeHash();
    if (asked.lookup_ptr(meshId) == nullptr) {
      asked.insert(meshId, Asked());
      asked.lookup_ptr(meshId)->first = lib.get(handles[int(i)])->name();
    }
    Asked &of = *asked.lookup_ptr(meshId);
    of.version = *version;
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

  MeshPlaces places;
  for (int i = 0; i < int(world->meshes.size()); i++) {
    places.add(world->meshes[i].id, i);
  }
  for (const Drawn &d : drawn) {
    const coredcc::ObjectEval &e = results[d.index];
    const BlockHandle object = handles[int(d.index)];
    const uint64_t meshId = d.source.computeHash();
    if (!used.contains(meshId)) {
      coredcc::Result<bool> read = buildMesh(ctx, d.source, *asked.lookup_ptr(meshId), world, &places, counts);
      CDCC_TRY(read.status());
      used.insert(meshId, 0);
      if (!*read) {
        Vector<BlockHandle> without;
        for (const Drawn &other : drawn) {
          if (other.source == d.source) {
            without.append(handles[int(other.index)]);
          }
        }
        warnUnreadable(lib, std::span<const BlockHandle>(without.data(), without.size()), *meshes_.lookup_ptr(meshId), counts);
      }
    }
    if (meshes_.lookup_ptr(meshId)->failed) {
      unreadable_.append(object);
      counts->objectsSkipped++;
      continue;
    }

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

  /* Meshes no object uses any more go, with what the extractor knew of them, and old ones of data now unreadable. */
  for (int i = int(world->meshes.size()) - 1; i >= 0; i--) {
    const uint64_t id = world->meshes[i].id;
    if (!used.contains(id) || meshes_.lookup_ptr(id)->failed) {
      world->meshes.remove_at(i);
    }
  }
  Vector<uint64_t> gone;
  for (const uint64_t key : meshes_.keys()) {
    if (!used.contains(key)) {
      gone.append(key);
    }
  }
  for (const uint64_t key : gone) {
    meshes_.remove(key);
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

void Extractor::warnUnreadable(const Library &lib, std::span<const BlockHandle> objects, const MeshEntry &entry,
                               ExtractCounts *counts) const
{
  constexpr size_t kNamed = 8;
  string text;
  for (size_t i = 0; i < objects.size() && i < kNamed; i++) {
    text += string(i == 0 ? "'" : ", '") + lib.get(objects[i])->name() + "'";
  }
  if (objects.size() > kNamed) {
    char more[32];
    snprintf(more, sizeof(more), " and %zu more", objects.size() - kNamed);
    text += more;
  }
  text += objects.size() == 1 ? " wasn't drawn, because its geometry can't be read: "
                              : " weren't drawn, because their geometry can't be read: ";
  counts->warnings.append(text + entry.failure + ".");
}

coredcc::Result<bool> Extractor::buildMesh(coredcc::Context &ctx, BlockHandle data, const Asked &asked, RenderWorld *world,
                                           MeshPlaces *places, ExtractCounts *counts)
{
  /* An error that something else left would be taken for the block's. */
  if (ctx.runtime().hasStickyError()) {
    return ctx.runtime().takeStickyError();
  }
  const uint64_t meshId = data.computeHash();
  const double version = asked.version;
  const MeshEntry *had = meshes_.lookup_ptr(meshId);
  const int *place = places->lookup_ptr(meshId);
  RenderMesh *mesh = place == nullptr ? nullptr : &world->meshes[*place];
  const bool sameVersion = had != nullptr && had->read == version;
  if (sameVersion && had->failed) {
    return false;
  }
  const bool current = sameVersion && mesh != nullptr;
  bool lacks = false;
  for (const string &name : asked.names) {
    lacks = lacks || mesh == nullptr || mesh->findUvSet(name) == nullptr;
  }
  /* The set "" follows the active name, which moves no version: kept or asked for, it is read again when that moves. */
  const string active(std::string(coredcc::activeAttribute(*ctx.library(), data, coredcc::GeometryRole::Uv)).c_str());
  const bool moved = current && had->active != active && mesh->findUvSet(string()) != nullptr;
  if (!current || lacks || moved) {
    Vector<string> sets = asked.names;
    for (int i = 0; current && i < int(had->uvSets.size()) && sets.size() < kKeptUvSets; i++) {
      if (!has(sets, had->uvSets[i].name)) {
        sets.append(had->uvSets[i].name);
      }
    }
    /* Read whole before anything kept is touched. */
    RenderMesh read;
    MeshFacts facts;
    MeshEntry entry;
    entry.read = version;
    entry.active = active;
    const uint64_t epoch = ctx.library()->epoch();
    const Status status = readMesh(ctx, data, std::span<const string>(sets.data(), sets.size()), active, &read, &facts);
    CDCC_TRY(unchangedOrTaken(ctx, unchangedBy(*ctx.library(), epoch, data, asked.first)));
    if (!status.ok()) {
      entry.failed = true;
      entry.failure = status.message();
      meshes_.add_overwrite(meshId, std::move(entry));
      return false;
    }
    read.id = meshId;
    read.version = ++lastVersion_;
    for (int i = 0; i < int(sets.size()); i++) {
      entry.uvSets.append({sets[i], uvWarnings(asked.object, sets[i], active, facts, i)});
    }
    meshes_.add_overwrite(meshId, std::move(entry));
    if (mesh == nullptr) {
      places->add(meshId, int(world->meshes.size()));
      world->meshes.append(RenderMesh());
      mesh = &world->meshes.last();
    }
    *mesh = std::move(read);
    counts->meshesBuilt++;
    counts->facesSkipped += facts.skipped;
    counts->facesUnnumbered += facts.faces.unnumbered;
    if (facts.faces.unnumbered > 0) {
      char text[192];
      snprintf(text, sizeof(text),
               "%u faces of one object's data are past face number %.0f and have none: faceAt says \"\" there.",
               facts.faces.unnumbered, double(kMaxFaceNumber));
      counts->warnings.append(string(text));
    }
  }
  const MeshEntry &kept = *meshes_.lookup_ptr(meshId);
  for (const MeshEntry::UvSet &set : kept.uvSets) {
    /* The active set asked for by name too warns once, under its name. */
    const bool twice = set.name.size() == 0 && kept.active.size() > 0 && has(asked.names, kept.active);
    for (int i = 0; !twice && has(asked.names, set.name) && i < int(set.warnings.size()); i++) {
      counts->warnings.append(set.warnings[i]);
    }
  }
  return true;
}

} // namespace forgedcc::render::extract
