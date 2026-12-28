#include "forgedcc/render/extract/instances.h"

#include "forgedcc/render/extract/complex_facts.h"
#include "forgedcc/render/extract/extract.h"
#include "forgedcc/render/extract/materials.h"
#include "forgedcc/render/extract/names.h"

#include "coredcc/scene/active_attributes.h"
#include "coredcc/scene/render_instances.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <string>
#include <utility>

namespace forgedcc::render::extract {

using coredcc::BlockHandle;
using coredcc::InstanceList;
using coredcc::Library;
using coredcc::Result;
using coredcc::Status;
using litestl::util::string;
using litestl::util::Vector;

namespace {

/* One count for the process, so that no two extractors give one id to two meshes. */
uint64_t newMeshId()
{
  static std::atomic<uint64_t> last{0};
  return kPrototypeMeshBit | ++last;
}

bool isPrototypeMesh(uint64_t id)
{
  return (id >> 62) == 1;
}

string number(uint64_t n)
{
  return string(std::to_string(n).c_str());
}

/* The name of part @p part of a group's copies, or -1: that of their own material, else the prototype's for the part's number
 * (coredcc::instanceMaterial). */
int nameOf(const BlockInstances &list, const GroupSource &group, uint32_t part)
{
  if (group.material >= 0) {
    return list.names.names.nameOf(uint32_t(group.material));
  }
  const PrototypeMesh &mesh = *list.meshes[group.kind];
  const Vector<int32_t> &materials = list.buffers.list().prototypes[group.kind].materials;
  if (part >= mesh.facts.numbers.size()) { /* too many parts, drawn as one */
    return -1;
  }
  const uint32_t number = mesh.facts.numbers[int(part)];
  return number < materials.size() && materials[int(number)] >= 0 ? list.names.names.nameOf(uint32_t(materials[int(number)])) : -1;
}

RenderPlacements *findPlacements(RenderWorld *world, uint64_t id)
{
  for (RenderPlacements &p : world->placements) {
    if (p.id == id) {
      return &p;
    }
  }
  return nullptr;
}

/* Keeps the items that @p keep says, in their order. */
template <typename T, typename Fn> void keepOnly(Vector<T> *items, Fn &&keep)
{
  int kept = 0;
  for (int i = 0; i < int(items->size()); i++) {
    if (keep((*items)[i])) {
      if (kept != i) {
        (*items)[kept] = std::move((*items)[i]);
      }
      kept++;
    }
  }
  while (int(items->size()) > kept) {
    items->pop_back();
  }
}

} // namespace

uint64_t Instances::MeshKey::computeHash() const
{
  constexpr uint64_t kOdd = 0x9e3779b97f4a7c15ull;
  uint64_t h = uint64_t(reinterpret_cast<uintptr_t>(table)) * kOdd ^ uint64_t(choice);
  h = (h ^ key.lo) * kOdd;
  h = (h ^ (h >> 32) ^ key.hi) * kOdd;
  return h ^ (h >> 32);
}

void Instances::begin(uint64_t extract, RenderWorld *world)
{
  extract_ = extract;
  copies_ = 0;
  released_ = false;
  Tally meshes, placements;
  for (const RenderMesh &m : world->meshes) {
    if (isPrototypeMesh(m.id)) {
      meshes.add(m.id);
    }
  }
  for (const RenderPlacements &p : world->placements) {
    placements.add(p.id);
  }
  if (meshes == worldMeshes_ && placements == worldPlacements_) {
    return;
  }
  /* Another world, or another extractor's work in it. */
  keepOnly(&world->meshes, [](const RenderMesh &m) { return !isPrototypeMesh(m.id); });
  world->placements.clear();
  for (const std::shared_ptr<BlockInstances> &list : lists_.values()) {
    forget(list.get());
  }
  meshes_.clear();
  worldMeshes_ = worldPlacements_ = Tally();
}

void Instances::forget(BlockInstances *list)
{
  released_ = released_ || list->meshes.size() > 0;
  list->built = list->inWorld = false;
  list->meshes.clear();
  list->groups.clear();
}

BlockHandle Instances::ownerOf(const Library &lib, BlockHandle object, BlockHandle data)
{
  if (data && lib.query<coredcc::RenderInstances>(data)) {
    return data;
  }
  return lib.query<coredcc::RenderInstances>(object) ? object : BlockHandle();
}

Result<BlockInstances *> Instances::ask(coredcc::Context &ctx, BlockHandle block, BlockHandle object, float smooth)
{
  /* An error that something else left would be taken for the block's. */
  if (ctx.runtime().hasStickyError()) {
    return ctx.runtime().takeStickyError();
  }
  const uint64_t key = block.computeHash();
  if (lists_.lookup_ptr(key) == nullptr) {
    lists_.insert(key, std::make_shared<BlockInstances>());
  }
  BlockInstances &list = **lists_.lookup_ptr(key);
  if (list.asked != extract_) {
    list.asked = extract_;
    list.tooMany = 0;
    list.askedSets.clear();
    list.objects.clear();
    list.limit = SharedLimit();
    list.uvsTold.clear();
    (void)list.buffers.update(ctx, block); /* it keeps the error, for warn() */
    if (list.buffers.valid()) {
      if (list.read != list.buffers.version() || list.buffers.changed()) {
        readNames(&list);
        list.read = list.buffers.version();
        list.buffers.clearChanged();
        list.built = false;
      }
      const uint64_t count = list.buffers.list().count();
      if (copies_ + count > kMaxCopies) {
        list.tooMany = copies_ + count;
      }
      else {
        copies_ += count;
      }
    }
  }
  list.objects.append(object);
  list.limit.add(smooth);
  return &list;
}

/* Fills in `used` and `names`. */
void Instances::readNames(BlockInstances *list)
{
  const InstanceList &l = list->buffers.list();
  list->used.clear();
  list->names = NamedMesh();
  list->names.names.set(l.materials);
  /* Of each prototype: whether it has copies, and whether one of them has no material of its own. */
  Vector<uint8_t> had, bare, own;
  had.resize(l.prototypes.size());
  bare.resize(l.prototypes.size());
  own.resize(l.materials.size());
  std::fill(had.begin(), had.end(), uint8_t(0));
  std::fill(bare.begin(), bare.end(), uint8_t(0));
  std::fill(own.begin(), own.end(), uint8_t(0));
  for (int i = 0; i < int(l.count()); i++) {
    const int p = int(l.prototype[i]);
    if (!had[p]) {
      had[p] = 1;
      list->used.append(p);
    }
    const int32_t material = l.material.size() == 0 ? -1 : l.material[i];
    (material < 0 ? bare[p] : own[material]) = 1;
  }
  Vector<uint8_t> named;
  named.resize(list->names.names.names.size());
  std::fill(named.begin(), named.end(), uint8_t(0));
  const auto add = [&](int32_t material) {
    const int name = list->names.names.nameOf(uint32_t(material));
    if (name >= 0 && !named[name]) {
      named[name] = 1;
      list->names.parts.append({name, 0.0});
    }
  };
  for (int i = 0; i < int(own.size()); i++) {
    if (own[i]) {
      add(i);
    }
  }
  for (const int p : list->used) {
    for (int k = 0; bare[p] && k < int(l.prototypes[p].materials.size()); k++) {
      if (l.prototypes[p].materials[k] >= 0) {
        add(l.prototypes[p].materials[k]);
      }
    }
  }
  list->names.parts.append({-1, 0.0});
}

int Instances::choiceOf(const Vector<string> &sets, const string &active, float smooth)
{
  Vector<string> sorted = sets;
  std::sort(sorted.begin(), sorted.end(), [](const string &a, const string &b) { return std::string_view(a.c_str()) < b.c_str(); });
  string text = number(std::bit_cast<uint32_t>(smooth)) + "\x1e";
  for (const string &set : sorted) {
    text += set.size() == 0 ? string("\x1f") + active + "\x1e" : set + "\x1e";
  }
  if (const int *had = choices_.lookup_ptr(text)) {
    return *had;
  }
  const int choice = int(choices_.size());
  choices_.insert(text, choice);
  return choice;
}

Result<std::shared_ptr<const PrototypeMesh>> Instances::meshOf(coredcc::Context &ctx, const BlockInstances &list, int prototype,
                                                               RenderWorld *world, uint64_t *version, ExtractCounts *counts)
{
  using Out = Result<std::shared_ptr<const PrototypeMesh>>;
  const MeshKey key{list.buffers.table(), list.buffers.list().prototypes[prototype].key, list.choice};
  const std::shared_ptr<PrototypeMesh> *had = meshes_.lookup_ptr(key);
  if (had != nullptr && !(*had)->failed) {
    return Out(std::shared_ptr<const PrototypeMesh>(*had));
  }
  /* One that failed is tried again only here, when a list with it changed or is new. */
  auto made = std::make_shared<PrototypeMesh>();
  made->sets = list.sets;
  RenderMesh mesh;
  const Status read = readPrototype(ctx, list.buffers, prototype, std::span<const string>(list.sets.data(), list.sets.size()),
                                    list.active, list.smooth, &mesh, &made->facts);
  if (!read.ok()) {
    made->failed = true;
    made->failure = read.message();
  }
  else {
    counts->meshesBuilt++;
    counts->facesSkipped += made->facts.skipped;
    for (const bool found : made->facts.uvFound) {
      made->lacksUvs = made->lacksUvs || !found;
    }
    if (mesh.indices.size() > 0) {
      made->id = newMeshId();
      made->bounds = mesh.bounds;
      mesh.id = made->id;
      mesh.version = ++*version;
      worldMeshes_.add(mesh.id);
      world->meshes.append(std::move(mesh));
    }
  }
  meshes_.add_overwrite(key, made);
  return Out(std::shared_ptr<const PrototypeMesh>(made));
}

Result<bool> Instances::build(coredcc::Context &ctx, BlockInstances *list, RenderWorld *world, uint64_t *version,
                              ExtractCounts *counts)
{
  if (!list->buffers.valid()) {
    return false;
  }
  if (list->placed == extract_) {
    return list->drawable();
  }
  list->placed = extract_;
  const string active(
      std::string(coredcc::activeAttribute(*ctx.library(), list->buffers.block(), coredcc::GeometryRole::Uv)).c_str());
  /* UV sets nobody asks for any more stay until something else changes. */
  bool enough = list->built && list->smooth == list->limit.angle;
  for (const string &set : list->askedSets) {
    enough = enough && has(list->sets, set);
  }
  if (enough && (list->active == active || !has(list->sets, string()))) {
    return list->drawable();
  }

  const bool sameList = list->built;
  const Vector<std::shared_ptr<const PrototypeMesh>> before = std::move(list->meshes);
  list->sets = list->askedSets;
  list->active = active;
  list->smooth = list->limit.angle;
  list->choice = choiceOf(list->sets, active, list->smooth);
  list->meshes = Vector<std::shared_ptr<const PrototypeMesh>>();
  const InstanceList &l = list->buffers.list();
  list->meshes.resize(l.prototypes.size());
  list->meshesFailed = 0;
  list->copiesFailed = 0;
  list->lacksUvs = false;
  bool sameShape = sameList;
  for (const int p : list->used) {
    if (ctx.runtime().hasStickyError()) {
      return ctx.runtime().takeStickyError();
    }
    Result<std::shared_ptr<const PrototypeMesh>> mesh = meshOf(ctx, *list, p, world, version, counts);
    CDCC_TRY(mesh.status());
    list->meshes[p] = *mesh;
    const PrototypeMesh &m = **mesh;
    list->lacksUvs = list->lacksUvs || m.lacksUvs;
    if (m.failed && list->meshesFailed++ == 0) {
      list->failure = m.failure;
    }
    sameShape = sameShape && (m.id == 0) == (before[p]->id == 0) && m.parts() == before[p]->parts();
  }
  released_ = released_ || before.size() > 0;
  if (list->meshesFailed > 0) {
    for (const uint32_t p : l.prototype) {
      list->copiesFailed += list->meshes[int(p)]->failed ? 1 : 0;
    }
  }
  list->built = true;

  const uint64_t id = list->buffers.block().computeHash();
  RenderPlacements *placements = list->inWorld ? findPlacements(world, id) : nullptr;
  if (sameShape && placements != nullptr) {
    for (int g = 0; g < int(placements->groups.size()); g++) {
      placements->groups[g].mesh = list->meshes[list->groups[g].kind]->id;
    }
    placements->meshVersion = ++*version;
    return list->drawable();
  }

  Vector<CopiedMesh> kinds;
  kinds.resize(l.prototypes.size());
  for (const int p : list->used) {
    const PrototypeMesh &m = *list->meshes[p];
    const coredcc::Hash128 &key = l.prototypes[p].key;
    kinds[p] = {key.hi * 0x9e3779b97f4a7c15ull ^ key.lo, m.id, m.bounds, m.parts()};
  }
  /* InstanceBuffers checked that each prototype's number is a row of the prototypes, of which there are far fewer than 2^31. */
  const std::span<const int32_t> meshes(reinterpret_cast<const int32_t *>(l.prototype.data()), l.prototype.size());
  RenderPlacements made;
  list->unplaceable = makePlacements({std::span<const float>(l.transforms.data(), l.transforms.size()), meshes,
                                      std::span<const int32_t>(l.material.data(), l.material.size()),
                                      std::span<const CopiedMesh>(kinds.data(), kinds.size()), l.origin},
                                     &made, &list->groups);
  counts->listsBuilt++;
  list->drawn = NamedMesh();
  list->drawn.names = list->names.names;
  if (!list->unplaceable.ok()) {
    list->groups.clear();
    return false;
  }
  Vector<uint8_t> told;
  told.resize(list->drawn.names.names.size() + 1);
  std::fill(told.begin(), told.end(), uint8_t(0));
  for (const GroupSource &group : list->groups) {
    const PrototypeMesh &m = *list->meshes[group.kind];
    list->drawn.tooMany = std::max(list->drawn.tooMany, m.facts.tooMany);
    for (uint32_t k = 0; k < m.parts(); k++) {
      const int name = nameOf(*list, group, k);
      if (!told[name + 1]) {
        told[name + 1] = 1;
        list->drawn.parts.append({name, 0.0});
      }
    }
  }
  if (placements == nullptr) {
    world->placements.append(RenderPlacements());
    placements = &world->placements.last();
    worldPlacements_.add(id);
    list->inWorld = true;
  }
  *placements = std::move(made);
  placements->id = id;
  placements->attached = copiesAreAttached(*ctx.library(), list->buffers.block());
  /* A group has the copies of one prototype, so its first copy tells what they are. The clumps go by group. */
  uint32_t known = 0;
  for (const RenderPlacements::Clump &c : placements->clumps) {
    if (c.group >= known) {
      placements->groups[c.group].objectSpace =
          copyIsBody(*ctx.library(), list->buffers.block(), placements->places[c.first]);
      known = c.group + 1;
    }
  }
  placements->version = placements->meshVersion = ++*version;
  return list->drawable();
}

void Instances::place(const Library &lib, FrameMaterials &materials, NamedMaterials *m, BlockInstances *list, bool ownMesh,
                      BlockHandle object, RenderWorld *world, ExtractCounts *counts)
{
  if (m->placed) {
    return;
  }
  m->placed = true;
  const Vector<NamedMesh::Part> &parts = list->drawn.parts;
  const BlockHandle first = m->of(parts.size() == 0 ? -1 : parts[0].name).material;
  bool one = !ownMesh;
  for (const NamedMesh::Part &part : parts) {
    one = one && m->of(part.name).material == first;
  }
  m->material = materials.of(first);
  if (!one && list->groups.size() > 0) {
    m->partMaterials = int32_t(world->partMaterials.size());
    for (const GroupSource &group : list->groups) {
      for (uint32_t k = 0; k < list->meshes[group.kind]->parts(); k++) {
        world->partMaterials.append(materials.of(m->of(nameOf(*list, group, k)).material));
      }
    }
  }
  if (list->lacksUvs) {
    warnUvs(lib, materials, *m, list, object, counts);
  }
}

void Instances::warnUvs(const Library &lib, FrameMaterials &materials, const NamedMaterials &m, BlockInstances *list,
                        BlockHandle object, ExtractCounts *counts) const
{
  for (const GroupSource &group : list->groups) {
    const PrototypeMesh &mesh = *list->meshes[group.kind];
    for (uint32_t k = 0; mesh.lacksUvs && k < mesh.parts(); k++) {
      Vector<string> read;
      materials.addUvSets(m.of(nameOf(*list, group, k)).material, &read);
      for (int i = 0; i < int(mesh.sets.size()); i++) {
        const string &set = mesh.sets[i];
        if (mesh.facts.uvFound[i] || !has(read, set) || has(list->uvsTold, set)) {
          continue;
        }
        list->uvsTold.append(set);
        const string who = string("'") + lib.get(object)->name() + "'";
        if (set.size() == 0 && list->active.size() == 0) {
          counts->warnings.append(who + " has no active UV set, so images placed by it on its copies show one color. Set its data's "
                                        "activeAttributes.uvSet, or name a set in the UV Map node.");
          continue;
        }
        counts->warnings.append(who + " has copies of a mesh without the UV set '" + (set.size() == 0 ? list->active : set) +
                                (set.size() == 0 ? "', which is its active set" : "'") + ", so images placed by it show one color.");
      }
    }
  }
}

void Instances::warn(const Library &lib, ExtractCounts *counts) const
{
  /* In the order of the objects, not of the map. */
  Vector<const BlockInstances *> wrong;
  for (const std::shared_ptr<BlockInstances> &list : lists_.values()) {
    if (list->asked == extract_ && list->objects.size() > 0 &&
        (list->tooMany > 0 || !list->buffers.valid() || !list->unplaceable.ok() || (list->placed == extract_ && list->meshesFailed > 0)))
    {
      wrong.append(list.get());
    }
  }
  std::sort(wrong.begin(), wrong.end(), [](const BlockInstances *a, const BlockInstances *b) {
    return a->objects[0].computeHash() < b->objects[0].computeHash();
  });
  for (const BlockInstances *list : wrong) {
    const string who = listed(lib, std::span<const BlockHandle>(list->objects.data(), list->objects.size()));
    const bool one = list->objects.size() == 1;
    if (list->tooMany > 0) {
      counts->warnings.append(who + (one ? " isn't" : " aren't") + " drawn: with " + (one ? "it" : "them") +
                              " the scene would have " + number(list->tooMany) + " copies, and the most is " + number(kMaxCopies) +
                              ". Use fewer copies, or let objects share a list of them.");
      continue;
    }
    if (!list->buffers.valid() || !list->unplaceable.ok()) {
      const Status &why = list->buffers.valid() ? list->unplaceable : list->buffers.error();
      counts->warnings.append(string("The copies of ") + who + " weren't drawn, because their list can't be used: " +
                              why.message() + ".");
      continue;
    }
    const uint32_t copies = list->copiesFailed;
    counts->warnings.append(number(copies) + (copies == 1 ? " copy" : " copies") + " of " + who +
                            (copies == 1 ? " wasn't" : " weren't") + " drawn, because " +
                            (list->meshesFailed == 1 ? string("a mesh") : number(uint64_t(list->meshesFailed)) + " meshes") +
                            " can't be read: " + list->failure + ".");
  }
}

coredcc::Hash128 Instances::keyOf(uint64_t list, uint32_t place) const
{
  const std::shared_ptr<BlockInstances> *found = lists_.lookup_ptr(list);
  if (found == nullptr || !(*found)->buffers.valid() || place >= (*found)->buffers.list().keys.size()) {
    return coredcc::Hash128();
  }
  return (*found)->buffers.list().keys[int(place)];
}

BlockHandle Instances::blockOf(uint64_t list) const
{
  const std::shared_ptr<BlockInstances> *found = lists_.lookup_ptr(list);
  return found == nullptr ? BlockHandle() : (*found)->buffers.block();
}

void Instances::end(RenderWorld *world)
{
  Vector<uint64_t> gone;
  bool unplaced = false;
  for (const uint64_t key : lists_.keys()) {
    BlockInstances &list = **lists_.lookup_ptr(key);
    if (list.asked != extract_) {
      gone.append(key);
    }
    if (list.asked != extract_ || list.placed != extract_) {
      unplaced = unplaced || list.inWorld;
      forget(&list);
    }
    if (!list.unplaceable.ok()) {
      unplaced = unplaced || list.inWorld;
      list.inWorld = false;
    }
  }
  for (const uint64_t key : gone) {
    lists_.remove(key);
  }
  if (unplaced) {
    keepOnly(&world->placements, [this](const RenderPlacements &p) {
      const std::shared_ptr<BlockInstances> *list = lists_.lookup_ptr(p.id);
      return list != nullptr && (*list)->inWorld;
    });
    worldPlacements_ = Tally();
    for (const RenderPlacements &p : world->placements) {
      worldPlacements_.add(p.id);
    }
  }
  if (!released_) {
    return;
  }
  Vector<MeshKey> unused;
  for (const MeshKey &key : meshes_.keys()) {
    if (meshes_.lookup_ptr(key)->use_count() == 1) {
      unused.append(key);
    }
  }
  if (unused.size() == 0) {
    return;
  }
  litestl::util::Map<uint64_t, int> dropped;
  for (const MeshKey &key : unused) {
    dropped.insert((*meshes_.lookup_ptr(key))->id, 0);
    meshes_.remove(key);
  }
  keepOnly(&world->meshes, [&dropped](const RenderMesh &m) { return !isPrototypeMesh(m.id) || !dropped.contains(m.id); });
  worldMeshes_ = Tally();
  for (const RenderMesh &m : world->meshes) {
    if (isPrototypeMesh(m.id)) {
      worldMeshes_.add(m.id);
    }
  }
}

} // namespace forgedcc::render::extract
