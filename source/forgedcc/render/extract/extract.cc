#include "forgedcc/render/extract/extract.h"

#include "coredcc/graph/socket_type.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/active_attributes.h"
#include "coredcc/scene/capabilities.h"
#include "coredcc/scene/evaluated.h"
#include "coredcc/scene/scene.h"

#include "forgedcc/render/extract/material_warnings.h"
#include "forgedcc/render/extract/materials.h"
#include "forgedcc/render/extract/names.h"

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

/* A mesh keeps UV sets nobody asks for any more, up to this many in all, so that going back to one builds nothing. */
constexpr size_t kKeptUvSets = 8;
/* The names a warning lists. */
constexpr int kListedUvSets = 8;

/* Both without names, or with the same ones. */
bool sameNames(const NamedMesh *a, const NamedMesh *b)
{
  if (a == nullptr || b == nullptr) {
    return a == b;
  }
  const Vector<string> &x = a->names.byNumber, &y = b->names.byNumber;
  bool same = x.size() == y.size();
  for (int i = 0; same && i < int(x.size()); i++) {
    same = x[i] == y[i];
  }
  return same;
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
  /* By mesh, where it is in `asked`, which has room for as many as last time; or -1 - its place in `namesFailed`. */
  litestl::util::Map<uint64_t, int> askedPlaces;
  Vector<Asked> asked;
  askedPlaces.reserve(meshes_.size());
  asked.ensure_capacity(meshes_.size());
  Vector<Drawn> drawn;
  instances_.begin(extracts_ + 1, world);
  /* What the names of a list mean on the objects without a slot, by the list's block, in `meanings`. */
  litestl::util::Map<uint64_t, int> listMeanings;
  FrameMaterials materials(lib, &networks_, ++extracts_, counts, world);
  /* For the meshes with names, and the lists of copies: what the names mean, on each object with a slot, and once for the
   * others of a mesh or a list. */
  Vector<NamedMaterials> meanings;
  Vector<Naming> namings;
  Vector<NamesFailed> namesFailed;
  MaterialWarnings nameWarnings(lib);
  world->objects.clear();
  world->shaders.clear();
  world->partMaterials.clear();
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
    BlockHandle source, listOwner;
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
      listOwner = Instances::ownerOf(lib, handles[int(i)], e.data);
    }
    if (!version && !listOwner) {
      counts->objectsSkipped++;
      continue;
    }

    const BlockHandle object = handles[int(i)];
    const float smooth = renderkit::smoothNormalsAngle(lib, object);
    Drawn d;
    d.index = i;
    if (listOwner) {
      coredcc::Result<BlockInstances *> list = instances_.ask(ctx, listOwner, object, smooth);
      CDCC_TRY(list.status());
      d.list = *list;
    }
    if (d.list != nullptr && (d.list->tooMany > 0 || (!version && !d.list->buffers.valid()))) {
      unreadable_.append(object);
      counts->objectsSkipped++;
      continue;
    }
    if (d.list != nullptr && d.list->buffers.valid()) {
      const bool shares = renderkit::materialSlotOf(lib, object) == nullptr;
      const int *shared = shares ? listMeanings.lookup_ptr(listOwner.computeHash()) : nullptr;
      d.copies = shared != nullptr ? *shared : int(meanings.size());
      if (shared == nullptr) {
        meanings.append(materials.meaningOf(object, e.data, d.list->names.names));
        materials.addUvSets(meanings.last(), d.list->names, true, &d.list->askedSets);
        if (shares) {
          listMeanings.insert(listOwner.computeHash(), d.copies);
        }
      }
    }
    if (!version) {
      drawn.append(d);
      continue;
    }

    d.source = source;
    const uint64_t meshId = source.computeHash();
    const int *had = askedPlaces.lookup_ptr(meshId);
    int place = had != nullptr ? *had : int(asked.size());
    if (had == nullptr) {
      asked.append(Asked());
      Asked &first = asked.last();
      first.first = object;
      Status named;
      CDCC_TRY(askNames(ctx, source, object, *version, &first, &named));
      if (!named.ok()) {
        asked.remove_at(place);
        place = -1 - int(namesFailed.size());
        namesFailed.append(NamesFailed());
        namesFailed.last().message = named.message();
      } else if (first.named != nullptr) {
        const MeshEntry *before = meshes_.lookup_ptr(meshId);
        first.naming = int(namings.size());
        namings.append(Naming());
        namings.last().partsKnown = before != nullptr && before->named == first.named && !before->failed;
      }
      askedPlaces.insert(meshId, place);
    }
    if (place < 0) {
      namesFailed[-1 - place].objects.append(object);
      unreadable_.append(object);
      counts->objectsSkipped++;
      continue;
    }
    Asked &of = asked[place];
    of.version = *version;
    of.limit.add(smooth);
    if (of.named == nullptr) {
      const RenderMaterial material = materials.of(renderkit::assignedMaterial(lib, object, e.data));
      const renderkit::MaterialSlot *slot = renderkit::materialSlotOf(lib, object);
      const renderkit::MaterialSlot *dataSlot = renderkit::materialSlotOf(lib, e.data);
      const bool pairs = (slot != nullptr && slot->named.size() > 0) ||
                         (dataSlot != nullptr && dataSlot->named.size() > 0);
      d.material = material;
      d.asked = place;
      d.pairs = pairs;
      drawn.append(d);
      if (material.shader >= 0 && world->shaders[material.shader].uvSets.size() > 0) {
        if (of.names.size() == 0) {
          of.object = object;
        }
        for (const string &name : world->shaders[material.shader].uvSets) {
          if (!has(of.names, name)) {
            of.names.append(name);
          }
        }
      }
      continue;
    }
    /* Its materials go into the world only once the mesh is read, as only then the names with triangles are known. */
    const bool shares = renderkit::materialSlotOf(lib, object) == nullptr;
    Naming &naming = namings[of.naming];
    int meaning = shares ? naming.shared : -1;
    if (meaning < 0) {
      meaning = int(meanings.size());
      meanings.append(materials.meaningOf(object, e.data, of.named->names));
      naming.meanings.append(meaning);
      naming.shared = shares ? meaning : naming.shared;
      const bool none = of.names.size() == 0;
      materials.addUvSets(meanings[meaning], *of.named, naming.partsKnown, &of.names);
      if (none && of.names.size() > 0) {
        of.object = object;
      }
    }
    d.asked = place;
    d.meaning = meaning;
    drawn.append(d);
  }

  for (const NamesFailed &failed : namesFailed) {
    warnNamesFailed(lib, failed, counts);
  }
  warnLimits(lib, std::span<const Asked>(asked.data(), asked.size()), std::span<const Drawn>(drawn.data(), drawn.size()),
             std::span<const BlockHandle>(handles.data(), handles.size()), counts);

  MeshPlaces places;
  for (int i = 0; i < int(world->meshes.size()); i++) {
    places.add(world->meshes[i].id, i);
  }
  for (const Drawn &d : drawn) {
    const coredcc::ObjectEval &e = results[d.index];
    const BlockHandle object = handles[int(d.index)];
    const uint64_t meshId = d.source ? d.source.computeHash() : 0;
    if (meshId != 0 && !used.contains(meshId)) {
      Asked &of = asked[d.asked];
      coredcc::Result<bool> read = buildMesh(ctx, d.source, of, world, &places, counts);
      CDCC_TRY(read.status());
      used.insert(meshId, 0);
      if (*read) {
        const MeshEntry &entry = *meshes_.lookup_ptr(meshId);
        if (of.named != nullptr && !namings[of.naming].partsKnown) {
          of.names.clear(); /* only what the names with triangles ask for is missed */
          for (const int m : namings[of.naming].meanings) {
            materials.addUvSets(meanings[m], *entry.named, true, &of.names);
          }
        }
        warnUvSets(entry, of, counts);
      }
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
    const MeshEntry *entry = meshId != 0 ? meshes_.lookup_ptr(meshId) : nullptr;
    bool failed = entry != nullptr && entry->failed;
    bool copies = false;
    if (!failed && d.list != nullptr) {
      coredcc::Result<bool> built = instances_.build(ctx, d.list, world, &lastVersion_, counts);
      CDCC_TRY(built.status());
      copies = *built;
      failed = entry == nullptr && !copies;
    }
    if (failed) {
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
    NamedMaterials *meaning = d.meaning < 0 ? nullptr : &meanings[d.meaning];
    if (meaning != nullptr) {
      materials.place(meaning, *entry->named);
      o.material = meaning->material;
      o.partMaterials = meaning->partMaterials;
    }
    const NamedMesh *listNames = nullptr;
    NamedMaterials *listMeaning = nullptr;
    if (copies) {
      listNames = &d.list->drawn;
      listMeaning = &meanings[d.copies];
      instances_.place(lib, materials, listMeaning, d.list, entry != nullptr, object, world, counts);
      /* Without copies it is an ordinary object. One that has no mesh either must name its list (RenderWorld::validate). */
      const bool some = d.list->groups.size() > 0;
      o.placements = some || entry == nullptr ? d.list->buffers.block().computeHash() : 0;
      o.placementMaterials = listMeaning->partMaterials;
      o.material = entry == nullptr ? listMeaning->material : o.material;
    }
    if (meaning != nullptr || d.pairs || copies) {
      nameWarnings.add(object, e.data, {entry == nullptr ? nullptr : entry->named.get(), meaning, entry != nullptr},
                       {listNames, listMeaning, copies});
    }
    world->objects.append(o);
    counts->objects++;
  }

  nameWarnings.report(materials, counts);
  instances_.warn(lib, counts);
  instances_.end(world);

  /* Blocks' meshes that no object uses any more go, with what the extractor knew of them, and old ones of data now unreadable. */
  for (int i = int(world->meshes.size()) - 1; i >= 0; i--) {
    const uint64_t id = world->meshes[i].id;
    if ((id & kPrototypeMeshBit) != 0) {
      continue; /* the lists' own */
    }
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

Status Extractor::askNames(coredcc::Context &ctx, BlockHandle source, BlockHandle object, double version, Asked *asked,
                           Status *failure) const
{
  const MeshEntry *had = meshes_.lookup_ptr(source.computeHash());
  if (had != nullptr && had->read == version) {
    asked->named = had->named;
    return Status();
  }
  const Library &lib = *ctx.library();
  auto named = std::make_shared<NamedMesh>();
  const uint64_t epoch = lib.epoch();
  *failure = geometryNames(ctx, source, &named->names);
  CDCC_TRY(unchangedOrTaken(ctx, unchangedBy(lib, epoch, object)));
  if (named->names.names.size() > 0) {
    asked->named = std::move(named);
  }
  return Status();
}

void Extractor::warnUvSets(const MeshEntry &entry, const Asked &asked, ExtractCounts *counts) const
{
  for (const MeshEntry::UvSet &set : entry.uvSets) {
    /* The active set asked for by name too warns once, under its name. */
    const bool twice = set.name.size() == 0 && entry.active.size() > 0 && has(asked.names, entry.active);
    for (int i = 0; !twice && has(asked.names, set.name) && i < int(set.warnings.size()); i++) {
      counts->warnings.append(set.warnings[i]);
    }
  }
}

void Extractor::warnNamesFailed(const Library &lib, const NamesFailed &failed, ExtractCounts *counts) const
{
  const bool one = failed.objects.size() == 1;
  const string who = listed(lib, std::span<const BlockHandle>(failed.objects.data(), failed.objects.size()));
  counts->warnings.append(string(one ? "Object " : "Objects ") + who +
                          (one ? " wasn't drawn: its" : " weren't drawn: their") + " renderGeometry.materialNames failed: " +
                          failed.message + ".");
}

void Extractor::warnLimits(const Library &lib, std::span<const Asked> asked, std::span<const Drawn> drawn,
                           std::span<const BlockHandle> handles, ExtractCounts *counts)
{
  const auto warn = [&](std::span<const BlockHandle> objects, float angle) {
    char as[64] = "flat";
    if (angle > 0.0f) {
      snprintf(as, sizeof(as), "with the smallest, %.4g degrees", double(angle) * 180.0 / 3.14159265358979323846);
    }
    counts->warnings.append(listed(lib, objects) + " share their data but not one limit for averaged normals, so all are drawn " + as +
                            ". Give each the same limit with render.object.setSmoothNormals, or data of its own.");
  };
  Vector<BlockHandle> objects;
  for (int i = 0; i < int(asked.size()); i++) {
    if (!asked[i].limit.differs) {
      continue;
    }
    objects.clear();
    for (const Drawn &d : drawn) {
      if (d.asked == i) {
        objects.append(handles[d.index]);
      }
    }
    warn(std::span<const BlockHandle>(objects.data(), objects.size()), asked[i].limit.angle);
  }
  /* Lists of copies, unless their block's own mesh told it above. */
  Vector<const BlockInstances *> told;
  for (const Drawn &d : drawn) {
    if (d.list == nullptr || !d.list->limit.differs || (d.source && d.source == d.list->buffers.block())) {
      continue;
    }
    bool had = false;
    for (const BlockInstances *list : told) {
      had = had || list == d.list;
    }
    if (!had) {
      told.append(d.list);
      warn(std::span<const BlockHandle>(d.list->objects.data(), d.list->objects.size()), d.list->limit.angle);
    }
  }
}

void Extractor::warnUnreadable(const Library &lib, std::span<const BlockHandle> objects, const MeshEntry &entry,
                               ExtractCounts *counts) const
{
  counts->warnings.append(listed(lib, objects) +
                          (objects.size() == 1 ? " wasn't drawn, because its geometry can't be read: "
                                               : " weren't drawn, because their geometry can't be read: ") +
                          entry.failure + ".");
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
  const float smooth = asked.limit.angle;
  const bool current = sameVersion && mesh != nullptr && had->smooth == smooth;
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
    entry.smooth = smooth;
    /* Now, as a script could delete the object. */
    const string first = ctx.library()->get(asked.first)->name();
    const uint64_t epoch = ctx.library()->epoch();
    Status status = readMesh(ctx, data, std::span<const string>(sets.data(), sets.size()), active, smooth, &read, &facts);
    CDCC_TRY(unchangedOrTaken(ctx, unchangedBy(*ctx.library(), epoch, data, first)));
    /* With other names, a material could be drawn whose UV sets weren't asked for. */
    if (status.ok() && !sameNames(facts.named.get(), asked.named.get())) {
      status = Status::error(StatusCode::FailedPrecondition, "its material names changed while its version stayed the same");
    }
    entry.named = status.ok() ? facts.named : asked.named;
    if (!status.ok()) {
      entry.failed = true;
      entry.failure = status.message();
      meshes_.add_overwrite(meshId, std::move(entry));
      return false;
    }
    read.id = meshId;
    read.version = ++lastVersion_;
    const string object = asked.object ? ctx.library()->get(asked.object)->name() : string();
    for (int i = 0; i < int(sets.size()); i++) {
      entry.uvSets.append({sets[i], uvWarnings(object, sets[i], active, facts, i)});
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
  return true;
}

} // namespace forgedcc::render::extract
