#include "forgedcc/render/cache.h"

#include "forgedcc/render/gather/gather.h"
#include "forgedcc/render/view.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace forgedcc::render {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::Vector;

namespace {

/* RenderCache::Piece::row of a piece without one. */
constexpr uint32_t kNoRow = 0xffffffffu;
/* RenderCache::Piece::slot before a piece has one. */
constexpr uint32_t kNoSlot = 0xffffffffu;

void destroyBuffer(WGPUBuffer &b)
{
  if (b != nullptr) {
    wgpuBufferDestroy(b);
    wgpuBufferRelease(b);
    b = nullptr;
  }
}

template <typename T> void releaseBundles(T &l)
{
  for (RenderCache::Bundle &b : l.bundles) {
    if (b.bundle != nullptr) {
      wgpuRenderBundleRelease(b.bundle);
      b = RenderCache::Bundle();
    }
  }
  if constexpr (requires { l.imageGroup; }) {
    if (l.imageGroup != nullptr) {
      wgpuBindGroupRelease(l.imageGroup);
      l.imageGroup = nullptr;
    }
  }
}

template <typename T> bool same(const Vector<T> &a, const Vector<T> &b)
{
  if (a.size() != b.size()) {
    return false;
  }
  for (int i = 0; i < int(a.size()); i++) {
    if (!(a[i] == b[i])) {
      return false;
    }
  }
  return true;
}

struct Hasher {
  uint64_t h = 0xcbf29ce484222325ull;
  void add(uint64_t v)
  {
    for (int i = 0; i < 8; i++) {
      h = (h ^ ((v >> (i * 8)) & 0xff)) * 0x100000001b3ull;
    }
  }
};

uint64_t nextSerial()
{
  static std::atomic<uint64_t> last{0};
  return ++last;
}

} // namespace

RenderCache::RenderCache(gpu::Device &device) : device_(device), serial_(nextSerial()), pages_(device) {}

RenderCache::~RenderCache()
{
  clear();
}

gather::LightGatherer &RenderCache::gatherer()
{
  if (!gatherer_) {
    gatherer_ = std::make_unique<gather::LightGatherer>();
  }
  return *gatherer_;
}

void RenderCache::clear()
{
  serial_ = nextSerial();
  if (gatherer_) {
    gatherer_->clear();
  }
  for (DrawList &l : lists_) {
    releaseBundles(l);
  }
  lists_.clear();
  for (CastGroup &g : castGroups_) {
    releaseBundles(g);
  }
  castGroups_.clear();
  castMembers_.clear();

  pages_.clear();
  meshes_.clear();
  meshIndex_.clear();

  if (objectGroup_ != nullptr) {
    wgpuBindGroupRelease(objectGroup_);
    objectGroup_ = nullptr;
  }
  destroyBuffer(objects_);
  objectCapacity_ = slotCount_ = 0;
  pieces_.clear();
  slots_.clear();
  freeSlots_.clear();
  written_.clear();
  valid_.clear();

  if (valuesGroup_ != nullptr) {
    wgpuBindGroupRelease(valuesGroup_);
    valuesGroup_ = nullptr;
  }
  destroyBuffer(valuesBuffer_);
  valuesCapacity_ = 0;
  values_.clear();
}

void RenderCache::releaseRanges(MeshRanges &m)
{
  pages_.release(&m.vertices);
  pages_.release(&m.indices);
  pages_.release(&m.turned);
}

WGPUBuffer RenderCache::makeBuffer(const char *label, WGPUBufferUsage usage, uint64_t bytes, SyncCounts *counts)
{
  WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
  bd.label = {label, WGPU_STRLEN};
  bd.size = bytes;
  bd.usage = WGPUBufferUsage(usage | WGPUBufferUsage_CopyDst);
  counts->buffersCreated++;
  return wgpuDeviceCreateBuffer(device_.device(), &bd);
}

void RenderCache::write(WGPUBuffer buffer, uint64_t offset, const void *data, uint64_t bytes, SyncCounts *counts)
{
  if (bytes == 0) {
    return;
  }
  wgpuQueueWriteBuffer(device_.queue(), buffer, offset, data, bytes);
  counts->bytesUploaded += bytes;
  bytesUploaded_ += bytes;
}

void RenderCache::writeRange(RangeId range, int stream, uint32_t first, uint32_t count, const void *data,
                             SyncCounts *counts)
{
  const uint64_t bytes = pages_.write(range, stream, first, count, data);
  counts->bytesUploaded += bytes;
  bytesUploaded_ += bytes;
}

Status RenderCache::sync(const RenderWorld &world, const double3 &origin, std::span<const uint32_t> programs,
                         const Layouts &layouts, SyncCounts *counts, bool faces,
                         std::span<const Vector<uint64_t>> images)
{
  *counts = SyncCounts();
  if (programs.size() != world.shaders.size()) {
    return Status::error(StatusCode::InvalidArgument, "the cache needs a program for each of the world's shaders");
  }
  if (images.size() != 0 && images.size() != world.shaders.size()) {
    return Status::error(StatusCode::InvalidArgument, "the cache needs the images of each of the world's shaders");
  }
  const MeshIndex index(world);
  pages_.begin();
  Status s = syncMeshes(world, index, counts);
  if (s.ok() && faces) {
    syncFaces(world, counts);
  }
  if (s.ok()) {
    s = syncTurned(world, index, counts);
  }
  if (s.ok()) {
    syncPieces(world, index);
  }
  if (s.ok() && images.size() > 0) {
    syncUvs(world, index, counts);
  }
  if (s.ok()) {
    pages_.end();
    counts->buffersCreated += pages_.buffersCreated();
  }
  if (s.ok()) {
    s = syncValues(world, layouts.values, counts);
  }
  if (s.ok()) {
    s = syncObjects(world, origin, layouts.objects, counts);
  }
  if (s.ok()) {
    syncBounds(world, index);
    syncLists(world, programs, images);
    syncCasts(world);
  }
  return s;
}

void RenderCache::syncPieces(const RenderWorld &world, const MeshIndex &index)
{
  pieces_.clear();
  for (int i = 0; i < int(world.objects.size()); i++) {
    const RenderObject &o = world.objects[i];
    if (o.partMaterials < 0) {
      const MeshRanges *m = mesh(o.mesh);
      pieces_.append({uint32_t(i), 0, &o.material, 0, m == nullptr ? 0 : m->indexCount, false, kNoRow, 0});
      continue;
    }
    const Vector<MeshPart> &parts = index.find(o.mesh)->parts;
    for (int k = 0; k < int(parts.size()); k++) {
      if (k == 0 || parts[k].indexCount > 0) {
        pieces_.append({uint32_t(i), uint32_t(k), &world.partMaterials[o.partMaterials + k], parts[k].firstIndex,
                        parts[k].indexCount, true, kNoRow, 0});
      }
    }
  }
}

Status RenderCache::syncValues(const RenderWorld &world, WGPUBindGroupLayout layout, SyncCounts *counts)
{
  Vector<float> next;
  valuesStart_.clear();
  for (const RenderShader &sh : world.shaders) {
    valuesStart_.append(uint32_t(next.size() / 4));
    for (float v : sh.values) {
      next.append(v);
    }
  }
  /* After them, so that a row added or removed moves no program's values. */
  for (Piece &p : pieces_) {
    const RenderMaterial &m = *p.material;
    if (m.shader >= 0 || !(m.subsurface > 0.0f)) {
      continue;
    }
    p.row = uint32_t(next.size() / 4);
    for (float v : {m.scatterDistance[0], m.scatterDistance[1], m.scatterDistance[2], m.subsurface}) {
      next.append(v);
    }
  }
  const uint32_t float4s = uint32_t(next.size() / 4);
  bool whole = false;
  if (valuesBuffer_ == nullptr || valuesCapacity_ < float4s) {
    uint32_t capacity = valuesCapacity_ < 1 ? 1 : valuesCapacity_;
    while (capacity < float4s) {
      capacity *= 2;
    }
    if (valuesGroup_ != nullptr) {
      wgpuBindGroupRelease(valuesGroup_);
      valuesGroup_ = nullptr;
    }
    destroyBuffer(valuesBuffer_);
    valuesBuffer_ = makeBuffer("material values", WGPUBufferUsage_Storage, uint64_t(capacity) * 16, counts);
    valuesCapacity_ = capacity;
    valuesGeneration_ = nextGeneration_++;
    whole = true;
    WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
    e.binding = 0;
    e.buffer = valuesBuffer_;
    WGPUBindGroupDescriptor d = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    d.label = {"material values", WGPU_STRLEN};
    d.layout = layout;
    d.entryCount = 1;
    d.entries = &e;
    valuesGroup_ = wgpuDeviceCreateBindGroup(device_.device(), &d);
  }
  /* One write, from the first float that changed to the last, whole float4s. */
  int first = 0, last = int(next.size());
  if (!whole) {
    const int common = int(values_.size() < next.size() ? values_.size() : next.size());
    while (first < common && memcmp(&values_[first], &next[first], 16) == 0) {
      first += 4;
    }
    while (last > first && last <= common && memcmp(&values_[last - 4], &next[last - 4], 16) == 0) {
      last -= 4;
    }
  }
  if (last > first) {
    write(valuesBuffer_, uint64_t(first) * 4, next.data() + first, uint64_t(last - first) * 4, counts);
  }
  values_ = static_cast<Vector<float> &&>(next);
  return Status();
}

Status RenderCache::syncMeshes(const RenderWorld &world, const MeshIndex &index, SyncCounts *counts)
{
  /* Drop what's gone, and index what's left. */
  bool removed = false;
  for (int i = int(meshes_.size()) - 1; i >= 0; i--) {
    if (index.find(meshes_[i].id) == nullptr) {
      releaseRanges(meshes_[i]);
      meshes_.remove_at(i);
      removed = true;
    }
  }
  if (removed || meshIndex_.size() != meshes_.size()) {
    meshIndex_.clear();
    for (int i = 0; i < int(meshes_.size()); i++) {
      meshIndex_.insert(meshes_[i].id, i);
    }
  }

  /* The ranges first, all of them: those outgrown are freed before any is handed out, so that a mesh that grows can
   * have its old room again. */
  Vector<const RenderMesh *> changed;
  for (const RenderMesh &m : world.meshes) {
    const int *at = meshIndex_.lookup_ptr(m.id);
    if (at != nullptr && meshes_[*at].version == m.version) {
      continue;
    }
    if (at == nullptr) {
      meshes_.append(MeshRanges());
      meshes_.last().id = m.id;
      meshIndex_.insert(m.id, int(meshes_.size()) - 1);
      at = meshIndex_.lookup_ptr(m.id);
    }
    MeshRanges &b = meshes_[*at];
    b.version = m.version;
    b.indexCount = uint32_t(m.indices.size());
    /* No shader reads a set its mesh lacks (RenderWorld::validate), so no list of this sync binds one that goes here. */
    for (int k = int(b.uvs.size()) - 1; k >= 0; k--) {
      if (m.findUvSet(b.uvs[k].name) == nullptr) {
        b.uvs.remove_at(k);
      }
    }
    counts->meshesUploaded++;
    if (b.indexCount == 0) {
      if (b.vertices != 0) {
        releaseRanges(b);
        b.generation = nextGeneration_++;
      }
      continue;
    }
    Status s = pages_.want(PageKind::Vertex, m.vertexCount(), &b.vertices);
    if (s.ok()) {
      s = pages_.want(PageKind::Index, b.indexCount, &b.indices);
    }
    if (!s.ok()) {
      return s;
    }
    if (pages_.range(b.indices).page < 0) {
      pages_.release(&b.turned); /* syncTurned asks for another if a mirrored object is still drawn */
    }
    changed.append(&m);
  }
  pages_.place();

  for (const RenderMesh *mesh : changed) {
    const RenderMesh &m = *mesh;
    MeshRanges &b = meshes_[*meshIndex_.lookup_ptr(m.id)];
    const bool verticesMoved = pages_.moved(b.vertices), moved = verticesMoved || pages_.moved(b.indices);
    if (moved) {
      b.generation = nextGeneration_++;
    }
    if (verticesMoved) {
      b.faces = Held();
      for (UvSet &u : b.uvs) {
        u.held = Held();
      }
    }
    /* A range that moved holds nothing of the mesh, so what changed since the last version isn't enough. */
    if (moved || (m.changedVertices.size() == 0 && m.changedIndices.size() == 0)) {
      writeRange(b.vertices, kPositionStream, 0, m.vertexCount(), m.positions.data(), counts);
      writeRange(b.vertices, kNormalStream, 0, m.vertexCount(), m.normals.data(), counts);
      writeRange(b.indices, kIndexStream, 0, b.indexCount, m.indices.data(), counts);
      continue;
    }
    for (const Range &r : m.changedVertices) {
      writeRange(b.vertices, kPositionStream, r.first, r.count, m.positions.data() + size_t(r.first) * 3, counts);
      writeRange(b.vertices, kNormalStream, r.first, r.count, m.normals.data() + size_t(r.first) * 3, counts);
    }
    for (const Range &r : m.changedIndices) {
      writeRange(b.indices, kIndexStream, r.first, r.count, m.indices.data() + r.first, counts);
    }
  }
  return Status();
}

void RenderCache::syncFaces(const RenderWorld &world, SyncCounts *counts)
{
  Vector<float> none;
  for (const RenderMesh &m : world.meshes) {
    const int *at = meshIndex_.lookup_ptr(m.id);
    if (at == nullptr) {
      continue;
    }
    MeshRanges &b = meshes_[*at];
    if (b.vertices == 0 || b.faces.is(m.version)) {
      continue;
    }
    const uint32_t vertices = m.vertexCount();
    const float *data = m.faces.data();
    if (m.faces.size() != vertices) {
      none.resize(vertices);
      for (float &f : none) {
        f = -1.0f;
      }
      data = none.data();
    }
    writeRange(b.vertices, kFaceStream, 0, vertices, data, counts);
    b.faces = {true, m.version};
  }
}

void RenderCache::syncUvs(const RenderWorld &world, const MeshIndex &index, SyncCounts *counts)
{
  for (const Piece &p : pieces_) {
    const RenderObject &o = world.objects[int(p.object)];
    if (!o.visible || p.indexCount == 0 || p.material->shader < 0) {
      continue;
    }
    MeshRanges &b = meshes_[*meshIndex_.lookup_ptr(o.mesh)];
    for (const litestl::util::string &name : world.shaders[p.material->shader].uvSets) {
      UvSet *u = nullptr;
      int stream = kUvStream;
      for (UvSet &have : b.uvs) {
        u = have.name == name ? &have : u;
      }
      if (u == nullptr) {
        /* The first stream that no other set of the mesh has. */
        for (int k = 0; k < int(b.uvs.size()); k++) {
          if (b.uvs[k].stream == stream) {
            stream++;
            k = -1;
          }
        }
        b.uvs.append({name, stream, Held()});
        u = &b.uvs.last();
        b.generation = nextGeneration_++;
      }
      else if (u->held.is(b.version)) {
        continue;
      }
      const RenderUvSet *set = index.find(o.mesh)->findUvSet(name);
      writeRange(b.vertices, u->stream, 0, uint32_t(set->uvs.size() / 2), set->uvs.data(), counts);
      u->held = {true, b.version};
    }
  }
}

Status RenderCache::syncTurned(const RenderWorld &world, const MeshIndex &index, SyncCounts *counts)
{
  Vector<uint64_t> wanted;
  for (const RenderObject &o : world.objects) {
    const int *at = meshIndex_.lookup_ptr(o.mesh);
    if (at == nullptr || !o.visible || !mirrors(o.world)) {
      continue;
    }
    MeshRanges &b = meshes_[*at];
    if (b.indices == 0 || (b.turned != 0 && b.turnedHeld.is(b.version))) {
      continue;
    }
    Status s = pages_.want(PageKind::Index, b.indexCount, &b.turned);
    if (!s.ok()) {
      return s;
    }
    b.turnedHeld = {true, b.version};
    wanted.append(o.mesh);
  }
  pages_.place();

  Vector<uint32_t> turned;
  for (uint64_t id : wanted) {
    MeshRanges &b = meshes_[*meshIndex_.lookup_ptr(id)];
    if (pages_.moved(b.turned)) {
      b.generation = nextGeneration_++;
    }
    /* The first corner stays first: the prepass takes a triangle's face number from it. */
    turned = index.find(id)->indices;
    for (int t = 0; t + 2 < int(turned.size()); t += 3) {
      const uint32_t second = turned[t + 1];
      turned[t + 1] = turned[t + 2];
      turned[t + 2] = second;
    }
    writeRange(b.turned, kIndexStream, 0, uint32_t(turned.size()), turned.data(), counts);
  }
  return Status();
}

Status RenderCache::syncObjects(const RenderWorld &world, const double3 &origin, WGPUBindGroupLayout objectLayout,
                                SyncCounts *counts)
{
  /* Free the slots of pieces that are gone, then give new pieces a slot. */
  auto keyOf = [&world](const Piece &p) { return SlotKey{world.objects[int(p.object)].id, p.part}; };
  int fresh = 0;
  for (Piece &p : pieces_) {
    const uint32_t *have = slots_.lookup_ptr(keyOf(p));
    p.slot = have == nullptr ? kNoSlot : *have;
    fresh += have == nullptr ? 1 : 0;
  }
  /* With a slot for each piece, old or new, none is gone: the usual frame needs no search for them. */
  Vector<SlotKey> gone;
  if (slots_.size() + size_t(fresh) != pieces_.size()) {
    Vector<uint8_t> kept;
    kept.resize(slotCount_);
    for (uint8_t &k : kept) {
      k = 0;
    }
    for (const Piece &p : pieces_) {
      if (p.slot != kNoSlot) {
        kept[int(p.slot)] = 1;
      }
    }
    for (const auto &pair : slots_) {
      if (kept[int(pair.value)] == 0) {
        gone.append(pair.key);
      }
    }
  }
  for (const SlotKey &key : gone) {
    uint32_t slot = 0;
    slots_.remove(key, &slot);
    freeSlots_.append(slot);
    valid_[int(slot)] = 0;
  }
  for (Piece &p : pieces_) {
    if (p.slot != kNoSlot) {
      continue;
    }
    if (const uint32_t *have = slots_.lookup_ptr(keyOf(p))) {
      /* Two objects with the same id share a slot. */
      p.slot = *have;
      continue;
    }
    uint32_t slot;
    if (freeSlots_.size() > 0) {
      slot = freeSlots_.last();
      freeSlots_.pop_back();
    }
    else {
      slot = slotCount_++;
      written_.append(GpuObject());
      valid_.append(0);
    }
    slots_.insert(keyOf(p), slot);
    p.slot = slot;
  }

  /* A larger buffer when the slots outgrow it: everything is written to it again. */
  if (objects_ == nullptr || objectCapacity_ < slotCount_) {
    uint32_t capacity = objectCapacity_ < 64 ? 64 : objectCapacity_;
    while (capacity < slotCount_) {
      capacity *= 2;
    }
    if (objectGroup_ != nullptr) {
      wgpuBindGroupRelease(objectGroup_);
      objectGroup_ = nullptr;
    }
    destroyBuffer(objects_);
    objects_ = makeBuffer("objects", WGPUBufferUsage_Storage, uint64_t(capacity) * sizeof(GpuObject), counts);
    objectCapacity_ = capacity;
    objectGeneration_ = nextGeneration_++;
    for (uint8_t &v : valid_) {
      v = 0;
    }
    WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
    e.binding = 0;
    e.buffer = objects_;
    WGPUBindGroupDescriptor d = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    d.label = {"objects", WGPU_STRLEN};
    d.layout = objectLayout;
    d.entryCount = 1;
    d.entries = &e;
    objectGroup_ = wgpuDeviceCreateBindGroup(device_.device(), &d);
  }

  /* Only the slots whose bytes changed, in runs of neighbours. */
  int runStart = -1, runEnd = -1;
  auto flush = [&]() {
    if (runStart >= 0) {
      write(objects_, uint64_t(runStart) * sizeof(GpuObject), &written_[runStart],
            uint64_t(runEnd - runStart) * sizeof(GpuObject), counts);
      runStart = runEnd = -1;
    }
  };
  Vector<uint32_t> changed;
  GpuObject g;
  for (int k = 0; k < int(pieces_.size()); k++) {
    const Piece &p = pieces_[k];
    /* The matrices once for all of an object's pieces. */
    if (k == 0 || p.object != pieces_[k - 1].object) {
      g = makeGpuObject(world.objects[int(p.object)], origin);
    }
    storeMaterial(&g, *p.material,
                  p.material->shader >= 0 ? valuesStart_[p.material->shader] : p.row == kNoRow ? 0 : p.row);
    g.id[2] = p.row == kNoRow ? 0u : 1u;
    if (valid_[int(p.slot)] && memcmp(&g, &written_[int(p.slot)], sizeof(g)) == 0) {
      continue;
    }
    written_[int(p.slot)] = g;
    valid_[int(p.slot)] = 1;
    changed.append(p.slot);
    counts->objectsWritten++;
  }
  /* Slots in order, so neighbours go in one write. */
  std::sort(changed.begin(), changed.end());
  for (uint32_t slot : changed) {
    if (int(slot) != runEnd) {
      flush();
      runStart = int(slot);
    }
    runEnd = int(slot) + 1;
  }
  flush();
  return Status();
}

void RenderCache::syncLists(const RenderWorld &world, std::span<const uint32_t> programs,
                            std::span<const Vector<uint64_t>> images)
{
  static const Vector<uint64_t> kNone;
  static const Vector<litestl::util::string> kNoSets;
  Vector<DrawList> next;
  for (const Piece &p : pieces_) {
    const RenderObject &o = world.objects[int(p.object)];
    if (p.indexCount == 0 || !o.visible) {
      continue;
    }
    const int32_t shader = p.material->shader;
    const uint32_t program = shader >= 0 ? programs[size_t(shader)] : 0;
    const Vector<uint64_t> &textures = shader >= 0 && images.size() > 0 ? images[size_t(shader)] : kNone;
    const Vector<litestl::util::string> &uvSets = shader >= 0 ? world.shaders[shader].uvSets : kNoSets;
    DrawList *l = nullptr;
    for (DrawList &have : next) {
      if (have.program == program && same(have.images, textures) && same(have.uvSets, uvSets)) {
        l = &have;
      }
    }
    if (l == nullptr) {
      next.append(DrawList());
      l = &next.last();
      l->program = program;
      l->images = textures;
      l->uvSets = uvSets;
    }
    const bool scatters = world.scatters(*p.material);
    l->items.append({p.slot, o.mesh, p.firstIndex, p.indexCount, p.object, mirrors(o.world), scatters});
    l->parts = l->parts || p.parted;
    const Bounds3d &b = objectBounds_[int(p.object)];
    l->bounds.add(b.min);
    l->bounds.add(b.max);
    if (scatters) {
      l->scattering++;
      l->scatterBounds.add(b.min);
      l->scatterBounds.add(b.max);
    }
  }
  for (DrawList &l : next) {
    Hasher h;
    h.add(l.program);
    h.add(objectGeneration_);
    h.add(valuesGeneration_);
    for (uint64_t g : l.images) {
      h.add(g);
    }
    for (const DrawItem &item : l.items) {
      const MeshRanges *m = mesh(item.mesh);
      h.add(uint64_t(item.scatters) << 33 | uint64_t(item.mirrored) << 32 | item.slot);
      h.add(m->generation);
      h.add(uint64_t(item.firstIndex) << 32 | item.indexCount);
    }
    l.signature = h.h;
    /* Keep the old list's bundles, group and version; a new signature is a new version. */
    for (DrawList &old : lists_) {
      if (old.program == l.program && same(old.images, l.images) && same(old.uvSets, l.uvSets)) {
        for (int k = 0; k < kPassKinds; k++) {
          l.bundles[k] = old.bundles[k];
          old.bundles[k] = Bundle();
        }
        l.imageGroup = old.imageGroup;
        old.imageGroup = nullptr;
        l.version = old.version + (old.signature != l.signature ? 1 : 0);
      }
    }
    if (l.version == 0) {
      l.version = 1;
    }
  }
  for (DrawList &old : lists_) {
    releaseBundles(old);
  }
  lists_ = static_cast<Vector<DrawList> &&>(next);
}

void RenderCache::syncBounds(const RenderWorld &world, const MeshIndex &index)
{
  objectBounds_.resize(world.objects.size());
  for (int i = 0; i < int(world.objects.size()); i++) {
    const RenderObject &o = world.objects[i];
    const MeshRanges *m = mesh(o.mesh);
    objectBounds_[i] = Bounds3d();
    if (m != nullptr && m->indexCount > 0 && o.visible) {
      objectBounds_[i] = worldBounds(index.find(o.mesh)->bounds, o.world);
    }
  }
}

void RenderCache::syncCasts(const RenderWorld &world)
{
  /* A caster is an object drawn (visible, with triangles) and not left out of shadows (stage 4b). */
  Vector<Caster> casters;
  Vector<int> objectOf;
  for (int i = 0; i < int(world.objects.size()); i++) {
    const RenderObject &o = world.objects[i];
    const MeshRanges *m = mesh(o.mesh);
    if (m != nullptr && m->indexCount > 0 && o.visible && o.castsShadows) {
      objectOf.append(i);
      casters.append({o.id, objectBounds_[i]});
    }
  }
  const bool changed = updateCastGroups(std::span<const Caster>(casters.data(), casters.size()), &castMembers_);
  auto signature = [&](CastGroup &g, const CastMembers &members) {
    Hasher h;
    h.add(objectGeneration_);
    g.items.resize(members.ids.size());
    for (int k = 0; k < int(members.ids.size()); k++) {
      const int object = objectOf[int(members.at[k])];
      const RenderObject &o = world.objects[object];
      /* The bounds stay out of the hash: a caster that moves doesn't encode its group's bundles again. */
      g.items[k] = {o.id, *slots_.lookup_ptr({o.id, 0}), o.mesh, objectBounds_[object]};
      const MeshRanges *m = mesh(o.mesh);
      h.add(g.items[k].slot);
      h.add(m->generation);
      h.add(m->indexCount);
    }
    g.bounds = members.bounds;
    return h.h;
  };
  /* The same members: each group where it is, with a new version if its draws changed. */
  if (!changed && castGroups_.size() == castMembers_.size()) {
    for (int i = 0; i < int(castGroups_.size()); i++) {
      CastGroup &g = castGroups_[i];
      const uint64_t s = signature(g, castMembers_[i]);
      if (s != g.signature) {
        g.signature = s;
        g.version = nextCastVersion_++;
      }
    }
    return;
  }

  /* The old groups by signature: a group made of the same draws keeps their bundles. */
  litestl::util::Map<uint64_t, int> old;
  for (int i = 0; i < int(castGroups_.size()); i++) {
    old.insert(castGroups_[i].signature, i);
  }
  Vector<CastGroup> next;
  for (const CastMembers &members : castMembers_) {
    CastGroup g;
    g.signature = signature(g, members);
    int *was = old.lookup_ptr(g.signature);
    if (was != nullptr && *was >= 0) {
      CastGroup &from = castGroups_[*was];
      for (int k = 0; k < kCastKinds; k++) {
        g.bundles[k] = from.bundles[k];
        from.bundles[k] = Bundle();
      }
      g.version = from.version;
      *was = -1;
    }
    else {
      g.version = nextCastVersion_++;
    }
    next.append(static_cast<CastGroup &&>(g));
  }
  for (CastGroup &g : castGroups_) {
    releaseBundles(g);
  }
  castGroups_ = static_cast<Vector<CastGroup> &&>(next);
}

const RenderCache::MeshRanges *RenderCache::mesh(uint64_t id) const
{
  const int *at = meshIndex_.lookup_ptr(id);
  return at == nullptr ? nullptr : &meshes_[*at];
}

uint32_t RenderCache::objectsIn(std::span<const DrawList *const> lists, bool scattering) const
{
  uint32_t count = 0;
  Vector<uint8_t> seen;
  for (const DrawList *l : lists) {
    if (!l->parts) {
      count += scattering ? l->scattering : uint32_t(l->items.size());
      continue;
    }
    while (seen.size() < objectBounds_.size()) {
      seen.append(0);
    }
    for (const DrawItem &item : l->items) {
      if ((!scattering || item.scatters) && seen[int(item.object)] == 0) {
        seen[int(item.object)] = 1;
        count++;
      }
    }
  }
  return count;
}

int RenderCache::slotOf(uint32_t id, uint32_t part) const
{
  const uint32_t *slot = slots_.lookup_ptr({id, part});
  return slot == nullptr ? -1 : int(*slot);
}

} // namespace forgedcc::render
