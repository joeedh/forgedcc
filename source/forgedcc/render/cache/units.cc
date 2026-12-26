/* What the cache's lists draw (cache.h): each object's units and pieces, the pieces' slots in the object buffer, and the
 * copies' transforms. */
#include "forgedcc/render/cache.h"

#include "forgedcc/render/cache/buffers.h"
#include "forgedcc/render/view.h"

#include <algorithm>
#include <cstring>

namespace forgedcc::render {

using coredcc::Status;
using litestl::util::Vector;

namespace {

/* The slots that @p o takes: one for each part of each thing that it places. */
uint64_t slotsOf(const MeshIndex &index, const RenderObject &o)
{
  if (o.partMaterials < 0 && o.placements == 0) {
    return 1;
  }
  uint64_t slots = 0;
  forEachPlaced(index, o, [&](const Placed &p) {
    const bool parted = p.mesh != nullptr && (p.clump == nullptr ? o.partMaterials : o.placementMaterials) >= 0;
    slots += parted && p.mesh->parts.size() > 0 ? p.mesh->parts.size() : 1;
  });
  return slots;
}

} // namespace

void RenderCache::syncUnits(const RenderWorld &world, const MeshIndex &index)
{
  units_.clear();
  pieces_.clear();
  leftOut_.clear();
  wantedLists_.clear();
  objectCount_ = uint32_t(world.objects.size());
  litestl::util::Map<uint64_t, uint32_t> firstOf; /* by a list's id, where its transforms start */
  uint32_t copies = 0;
  for (int i = 0; i < int(world.objects.size()); i++) {
    const RenderObject &o = world.objects[i];
    const RenderPlacements *list = o.placements == 0 ? nullptr : index.placements(o.placements);
    const uint64_t slots = pieces_.size() + slotsOf(index, o);
    if (slots > kMaxSlots) {
      leftOut_.append({uint32_t(i), false, slots});
      continue;
    }
    uint32_t firstTransform = 0;
    if (list != nullptr) {
      const uint32_t count = list->copyCount();
      if (const uint32_t *have = firstOf.lookup_ptr(list->id)) {
        firstTransform = *have;
      }
      else if (uint64_t(copies) + count > kMaxCopies) {
        leftOut_.append({uint32_t(i), true, uint64_t(copies) + count});
        continue;
      }
      else {
        firstTransform = copies;
        firstOf.insert(list->id, copies);
        wantedLists_.append({list->id, list->version, copies, count});
        copies += count;
      }
    }

    const bool turned = mirrors(o.world);
    forEachPlaced(index, o, [&](const Placed &p) {
      Unit unit;
      unit.object = uint32_t(i);
      unit.firstPiece = uint32_t(pieces_.size());
      unit.mesh = p.mesh->id;
      unit.indexCount = uint32_t(p.mesh->indices.size());
      unit.copies = p.copies();
      unit.clump = p.clump;
      unit.group = p.group;
      unit.firstTransform = p.clump == nullptr ? 0 : firstTransform + p.clump->first;
      unit.mirrored = turned != (p.group != nullptr && p.group->mirrored);
      unit.drawn = o.visible && unit.indexCount > 0;
      if (unit.drawn) {
        unit.bounds = p.bounds();
      }
      const uint32_t at = uint32_t(units_.size());
      const int32_t first = p.clump == nullptr ? o.partMaterials : o.placementMaterials;
      const int32_t materials = first + (p.group == nullptr ? 0 : int32_t(p.group->firstMaterial));
      const Vector<MeshPart> &parts = p.mesh->parts;
      const bool several = list != nullptr || first >= 0;
      if (first < 0 || parts.size() == 0) {
        const RenderMaterial *m = first < 0 ? &o.material : &world.partMaterials[materials];
        pieces_.append({at, 0, m, 0, unit.indexCount, several, kNoRow, 0});
      }
      else {
        for (int k = 0; k < int(parts.size()); k++) {
          if (k == 0 || parts[k].indexCount > 0) {
            pieces_.append({at, uint32_t(k), &world.partMaterials[materials + k], parts[k].firstIndex,
                            parts[k].indexCount, several, kNoRow, 0});
          }
        }
      }
      units_.append(unit);
    });
  }
}

void RenderCache::syncTransforms(const MeshIndex &index, SyncCounts *counts)
{
  bool same = heldLists_.size() == wantedLists_.size();
  for (int i = 0; i < int(heldLists_.size()) && same; i++) {
    same = heldLists_[i] == wantedLists_[i];
  }
  if (same) {
    return;
  }
  const Vector<HeldList> had = heldLists_;
  heldLists_ = wantedLists_;
  const uint32_t copies = heldLists_.size() == 0 ? 0 : heldLists_.last().first + heldLists_.last().count;
  const bool larger = transformCapacity_ < copies;
  if (larger) {
    uint32_t capacity = transformCapacity_ < 64 ? 64 : transformCapacity_;
    while (capacity < copies) {
      capacity *= 2;
    }
    if (objectGroup_ != nullptr) {
      wgpuBindGroupRelease(objectGroup_);
      objectGroup_ = nullptr; /* syncObjects makes it again */
    }
    destroyBuffer(transforms_);
    transforms_ = makeBuffer("copies' transforms", WGPUBufferUsage_Storage, uint64_t(capacity) * kCopyBytes, counts);
    transformCapacity_ = capacity;
    transformGeneration_ = nextGeneration_++;
  }
  for (int i = 0; i < int(heldLists_.size()); i++) {
    const HeldList &l = heldLists_[i];
    if (!larger && i < int(had.size()) && had[i] == l) {
      continue; /* at the same place, where nothing else was written since */
    }
    write(transforms_, l.first * kCopyBytes, index.placements(l.id)->rows.data(), l.count * kCopyBytes, counts);
    counts->copiesWritten += l.count;
  }
}

void RenderCache::syncSlots(const RenderWorld &world)
{
  /* Free the slots of pieces that are gone, then give new pieces a slot. */
  auto keyOf = [&](const Piece &p) {
    const Unit &unit = units_[int(p.unit)];
    const uint32_t id = world.objects[int(unit.object)].id;
    return unit.clump == nullptr ? SlotKey{id, p.part} : SlotKey{id, p.part, unit.group->key, unit.clump->number};
  };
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
      casterIds_.append(0);
    }
    casterIds_[int(slot)] = nextCaster_++;
    slots_.insert(keyOf(p), slot);
    p.slot = slot;
  }
}

Status RenderCache::syncObjects(const RenderWorld &world, const double3 &origin, WGPUBindGroupLayout objectLayout,
                                SyncCounts *counts)
{
  syncSlots(world);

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
  }
  if (objectGroup_ == nullptr) {
    /* Without copies nothing reads the transforms, but the layout wants a buffer: the objects' serves. */
    WGPUBindGroupEntry e[2] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT};
    e[0].binding = 0;
    e[0].buffer = objects_;
    e[1].binding = 1;
    e[1].buffer = transforms_ != nullptr ? transforms_ : objects_;
    WGPUBindGroupDescriptor d = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    d.label = {"objects", WGPU_STRLEN};
    d.layout = objectLayout;
    d.entryCount = 2;
    d.entries = e;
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
    /* The matrices once for all of a unit's pieces. */
    if (k == 0 || p.unit != pieces_[k - 1].unit) {
      const Unit &unit = units_[int(p.unit)];
      const RenderObject &o = world.objects[int(unit.object)];
      g = unit.clump == nullptr ? makeGpuObject(o, origin) :
                                  makeGpuClump(o, *unit.clump, unit.group->mirrored, origin, unit.firstTransform);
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

} // namespace forgedcc::render
