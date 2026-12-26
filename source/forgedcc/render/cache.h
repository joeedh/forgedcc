#pragma once

/** \file
 * The GPU copies of one host's render world (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The
 * shape", 3): meshes, the object buffer, and the draw lists with their render bundles. A Host owns one
 * and drops it before the renderer goes.
 *
 * What a frame's sync() does, and what makes a list's bundles stale:
 * - **Meshes** are ranges in pages, buffers that they share (pages/mesh_pages.h). A mesh keeps its ranges across versions, and
 *   a new version uploads its changed parts (all of it when none are given). A mesh that outgrows a range gets
 *   another and is written whole.
 * - **A mesh's generation** changes whenever something changes that a bundle uses for it: a page, a range, or the
 *   stream of a UV set. A generation is never used twice. A stale bundle would draw another mesh's
 *   triangles without an error, so this rule is what keeps pictures right (tests/render/test_pages.cc).
 * - **Mirrored objects:** a matrix that mirrors turns the triangles round, and the passes cull by which way they go.
 *   So such an object is drawn with a second range of indices, each triangle the other way round. The shadow maps draw
 *   both sides and don't need it.
 * - **Units** (cache/units.cc): what an object draws in one place, its mesh or a clump of copies (RenderPlacements). Each
 *   has bounds of its own, and each is a caster. An object that would need more slots or transforms than there may be
 *   is left out, with all it has.
 * - **Pieces:** what is drawn at once with one material: a unit, or one part of a unit with several
 *   (RenderObject::partMaterials). They are listed anew by every sync.
 * - **Each piece** keeps a slot from frame to frame, by its object's id and its part, and for a clump by its group's key
 *   and its number there; the slot of a piece that is gone is reused. An object's pieces have its matrices and its id,
 *   and differ in the material. A part without triangles has no piece, except the first: the shadow maps draw the whole
 *   object with its slot. Each slot's GpuObject is kept on the CPU, and only slots whose bytes changed are written. The GPU's matrices are
 *   relative to the camera's origin, so moving the origin rewrites every slot, and turning the camera
 *   rewrites none. The buffer grows by doubling, as a new buffer with a new generation.
 * - **Transforms:** the rows of every list of copies that an object uses, one list after another in the transform buffer.
 *   They are relative to their clump's centre, so moving the camera or the object writes none. When a list changes,
 *   all are written again. The buffer grows as the objects' does.
 * - **Material values** (C4 §6): the world's shaders' values, one after another in a buffer of `float4`
 *   (group 1); an object's `ObjectData.id.y` is where its material's start. Only the `float4`s that changed
 *   are written. The buffer grows by doubling, from one `float4`, as a new buffer with a new generation.
 * - **Lists:** one per material program, its pieces in the world's order, with the union of their objects' world
 *   bounds, for the prepass and the main pass. Its signature covers each item's slot and number of copies, its mesh's
 *   generation, its first index and index count (parts can change while the mesh's index count and place stay), and the
 *   object, transform and values buffers' generations. When the signature changes, so does the version, and
 *   the list's bundles are re-encoded. A bundle therefore never draws from a range that its mesh has left, nor from a
 *   buffer that was destroyed or replaced.
 * - **Groups of casters** (stage 4a), for the shadow maps only, ignore materials: their members follow
 *   lights/cast_groups.h, by id, and their bounds are worked out on every sync. A group's signature covers each
 *   item's slot and number of copies, its mesh's generation and index count, and the object and transform buffers'
 *   generations, not the values'. A group whose signature was some group's last frame takes that group's bundles and version; any other gets a new
 *   version. So moves, reordered objects, new material values, programs and the renderer's view groups encode no
 *   shadow bundle.
 *
 * **When a frame fails** after its sync began, nobody knows which buffers and writes were lost. Renderer::render then
 * calls clear(), and the next frame uploads everything again.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/lights/cast_groups.h"
#include "forgedcc/render/lights/triangle_groups.h"
#include "forgedcc/render/pages/mesh_pages.h"
#include "forgedcc/render/world.h"

#include "litestl/util/map.h"

#include <memory>
#include <span>

namespace forgedcc::render {

namespace gather {
class LightGatherer;
}

/** The passes a list is drawn in, each with a render bundle of its own. */
enum class PassKind : int32_t { Prepass, Main, MainMsaa, BackFaces, PrepassFaces, MainSeparate, Scatter, ScatterMsaa };
constexpr int kPassKinds = 8;

/** The maps a group of casters is drawn into, each with a pipeline, so a bundle, of its own. Cube is stage 4b's. */
enum class CastKind : int32_t { Sun, Cube };
constexpr int kCastKinds = 2;

/** The most slots: the object buffer doubles, and 2^19 slots are the last size below WebGPU's 128 MiB for a storage
 * buffer. */
constexpr uint32_t kMaxSlots = 524288;

/** What one sync() wrote. */
struct SyncCounts {
  /** Slots: one for an object, and for one with several materials one for each part that changed. */
  uint32_t objectsWritten = 0;
  /** Copies' transforms. */
  uint32_t copiesWritten = 0;
  uint32_t meshesUploaded = 0;
  /** Into mesh, object, transform and values buffers: the bytes asked for, however they were sent. */
  uint64_t bytesUploaded = 0;
  /** Buffers made: the meshes' pages, the objects, the copies' transforms and the material values. */
  uint32_t buffersCreated = 0;
};

class RenderCache {
public:
  /** Which version of its mesh a range or a stream holds, if any. */
  struct Held {
    bool any = false;
    uint64_t version = 0;
    bool is(uint64_t v) const
    {
      return any && version == v;
    }
  };

  /** A UV set of a mesh, a float2 a vertex. */
  struct UvSet {
    litestl::util::string name;
    /** Its stream in the pages of the mesh's vertex range. It keeps it while the mesh has the set. */
    int stream = 0;
    Held held;
  };

  /** Where a mesh is in the pages. */
  struct MeshRanges {
    uint64_t id = 0;
    uint64_t version = 0;
    /** Changes whenever a page, a range or a UV set's stream does. */
    uint64_t generation = 0;
    /** 0 for a mesh without triangles, which has no ranges at all. */
    uint32_t indexCount = 0;
    RangeId vertices = 0;
    RangeId indices = 0;
    /** The indices with each triangle the other way round, for objects whose matrix mirrors: made in the first frame
     * that draws one, and kept until the mesh outgrows its indices. */
    RangeId turned = 0;
    Held turnedHeld;
    /** The face numbers, a float a vertex, -1 for a mesh without them: written in the first frame that needs them
     * (stage 3b), and from then on in the frames that do. */
    Held faces;
    /** The sets drawn so far, each kept while the mesh has it. */
    litestl::util::Vector<UvSet> uvs;
    /** The stream of a set; -1 for one not drawn yet. */
    int uvStream(const litestl::util::string &name) const
    {
      for (const UvSet &u : uvs) {
        if (u.name == name) {
          return u.stream;
        }
      }
      return -1;
    }
  };

  /** A piece that is drawn. */
  struct DrawItem {
    uint32_t slot = 0;
    uint64_t mesh = 0;
    /** Its triangles in the mesh's indices, turned or not. */
    uint32_t firstIndex = 0;
    uint32_t indexCount = 0;
    /** Its object, by place in the world. */
    uint32_t object = 0;
    /** The number of copies of the mesh that it draws: 1 but for a clump. */
    uint32_t copies = 1;
    /** Its triangles are turned round, by the object's matrix or its copies' but not by both: drawn with
     * MeshRanges::turned. */
    bool mirrored = false;
    /** Its material scatters, so the pass scatter_light draws it too. */
    bool scatters = false;
  };

  struct Bundle {
    WGPURenderBundle bundle = nullptr;
    /** The list's version and the renderer's key it was encoded for. */
    uint64_t version = 0;
    uint64_t key = 0;
  };

  struct DrawList {
    uint32_t program = 0;
    /** The generations of its images' textures (image_textures.h), 0 for magenta: a list per program and images. */
    litestl::util::Vector<uint64_t> images;
    /** The UV sets its program reads, at vertex buffers 2 on: a list per program and sets too. */
    litestl::util::Vector<litestl::util::string> uvSets;
    /** Bind group 3 with them, made by the renderer after a sync; null for none (the stand-in). Owned. */
    WGPUBindGroup imageGroup = nullptr;
    uint64_t version = 0;
    uint64_t signature = 0;
    litestl::util::Vector<DrawItem> items;
    /** Some items are parts or clumps, so it may have several items of one object. */
    bool parts = false;
    /** Its items that scatter, and their bounds: the pass scatter_light's part of the list. */
    uint32_t scattering = 0;
    Bounds3d scatterBounds;
    Bounds3d bounds;
    Bundle bundles[kPassKinds];
  };

  /** A caster in a group: its RenderObject::id, its slot, its mesh, how many copies of it, and its world bounds (not in
   * the signature). */
  struct CastItem {
    uint32_t id = 0;
    uint32_t slot = 0;
    uint64_t mesh = 0;
    uint32_t copies = 1;
    Bounds3d bounds;
  };

  /** A list of copies in the transform buffer: its rows are `count` from `first` on. */
  struct HeldList {
    uint64_t id = 0, version = 0;
    uint32_t first = 0, count = 0;
    bool operator==(const HeldList &) const = default;
  };

  /** An object that isn't drawn because there would be too many slots or copies. */
  struct LeftOut {
    /** By place in the world. */
    uint32_t object = 0;
    /** Too many copies, else too many slots; and how many there would be with it. */
    bool copies = false;
    uint64_t wanted = 0;
  };

  /** Up to kCastGroupSize casters, drawn by one bundle a map kind. */
  struct CastGroup {
    litestl::util::Vector<CastItem> items;
    /** World bounds, worked out on every sync. */
    Bounds3d bounds;
    uint64_t version = 0;
    uint64_t signature = 0;
    /** By CastKind; each made when it is first drawn. */
    Bundle bundles[kCastKinds];
  };

  explicit RenderCache(gpu::Device &device);
  /** Destroys every buffer and releases every bundle. */
  ~RenderCache();
  RenderCache(const RenderCache &) = delete;
  RenderCache &operator=(const RenderCache &) = delete;

  /** The bind group layouts of the groups a cache owns: the renderer's fixed layout's groups 1 and 2. */
  struct Layouts {
    WGPUBindGroupLayout values = nullptr;
    WGPUBindGroupLayout objects = nullptr;
  };

  /**
   * Brings the copies up to @p world: meshes, the material values, the objects relative to @p origin, and the
   * lists. @p programs has the program of each of the world's shaders (0 for the fixed material's), which
   * keys the lists. @p images has the images of each, for a picture; without them no UVs go to the GPU either. After an
   * error, clear() the cache before it is used again.
   */
  coredcc::Status sync(const RenderWorld &world, const double3 &origin, std::span<const uint32_t> programs,
                       const Layouts &layouts, SyncCounts *counts, bool faces = false,
                       std::span<const litestl::util::Vector<uint64_t>> images = {});

  /** Forgets everything: the next sync() uploads the whole world again. */
  void clear();

  /** Where a mesh is after sync(); null for an unknown id. */
  const MeshRanges *mesh(uint64_t id) const;
  /** The pages that the meshes' ranges are in. */
  const MeshPages &pages() const
  {
    return pages_;
  }
  MeshPages &pages()
  {
    return pages_;
  }
  /** The lists after sync(), by program, images and UV sets, in the order their programs first appear in the world. */
  litestl::util::Vector<DrawList> &lists()
  {
    return lists_;
  }
  /**
   * How many different objects the items of @p lists are, or with @p scattering those of them that scatter. An object
   * with several materials can have items in several lists.
   */
  uint32_t objectsIn(std::span<const DrawList *const> lists, bool scattering) const;
  /** The groups of casters after sync(), for the shadow passes. */
  litestl::util::Vector<CastGroup> &castGroups()
  {
    return castGroups_;
  }
  /** Calls @p fn(uint32_t) with the place in the world of each object that the last sync() found something to draw of, in
   * the world's order. */
  template <typename Fn> void forEachDrawn(Fn &&fn) const
  {
    int64_t last = -1;
    for (const Unit &unit : units_) {
      if (unit.drawn && int64_t(unit.object) != last) {
        last = unit.object;
        fn(unit.object);
      }
    }
  }
  /** The objects that the last sync() left out, in the world's order. */
  const litestl::util::Vector<LeftOut> &leftOut() const
  {
    return leftOut_;
  }
  /** The lists of copies after sync(), by `first`. */
  const litestl::util::Vector<HeldList> &copyLists() const
  {
    return heldLists_;
  }
  /** Group 1: the material values. Replaced when the buffer grows. */
  WGPUBindGroup valuesGroup() const
  {
    return valuesGroup_;
  }
  /** Group 2: the object buffer and the copies' transforms. Replaced when a buffer grows. */
  WGPUBindGroup objectGroup() const
  {
    return objectGroup_;
  }
  /** The slot of the object with @p id after sync(), or of one of its parts; -1 for one it doesn't have. */
  int slotOf(uint32_t id, uint32_t part = 0) const;
  /** Bytes written to buffers since the cache was made. */
  uint64_t bytesUploaded() const
  {
    return bytesUploaded_;
  }

  /** What gathers this document's bounced light: it keeps trees of its triangles. Made when first asked for. */
  gather::LightGatherer &gatherer();
  /** Boxes around the triangles of this document's meshes, kept for the sun's fit (lights/sun_maps.h). */
  TriangleGroups &triangleGroups()
  {
    return triangleGroups_;
  }
  /** A number that no other cache of this process has or had, so it stands for the document. Not 0. clear() takes a new
   * one, since what is kept elsewhere for this document is then forgotten too. */
  uint64_t serial() const
  {
    return serial_;
  }

private:
  /* What a slot is for: an object's part, 0 also for an object in one material; or a part of one of its clumps, by
   * the group's key and the clump's number there. A group's key isn't 0. */
  struct SlotKey {
    uint32_t id = 0;
    uint32_t part = 0;
    uint64_t group = 0;
    uint32_t number = 0;
    bool operator==(const SlotKey &) const = default;
    uint64_t computeHash() const
    {
      return (uint64_t(part) << 32 | id) ^ (group + number) * 0x9e3779b97f4a7c15ull;
    }
  };
  struct Unit {
    /* By place in the world. */
    uint32_t object = 0;
    uint32_t firstPiece = 0;
    uint64_t mesh = 0;
    uint32_t indexCount = 0;
    uint32_t copies = 1;
    /* Null for the object's own mesh; the world's, for this sync only. And where the clump's transforms start. */
    const RenderPlacements::Clump *clump = nullptr;
    const RenderPlacements::Group *group = nullptr;
    uint32_t firstTransform = 0;
    /* As DrawItem::mirrored. */
    bool mirrored = false;
    /* Its object is visible, and it has triangles. */
    bool drawn = false;
    /* In the world; empty when it isn't drawn. */
    Bounds3d bounds;
  };
  struct Piece {
    /* By place in units_. */
    uint32_t unit = 0;
    uint32_t part = 0;
    /* The world's, for this sync only. */
    const RenderMaterial *material = nullptr;
    uint32_t firstIndex = 0, indexCount = 0;
    /* Its object may be drawn in several pieces. */
    bool parted = false;
    /* The row of a fixed material that scatters, after every program's values; kNoRow for none. */
    uint32_t row = 0;
    uint32_t slot = 0;
  };

  void releaseRanges(MeshRanges &m);
  WGPUBuffer makeBuffer(const char *label, WGPUBufferUsage usage, uint64_t bytes, SyncCounts *counts);
  void write(WGPUBuffer buffer, uint64_t offset, const void *data, uint64_t bytes, SyncCounts *counts);
  void writeRange(RangeId range, int stream, uint32_t first, uint32_t count, const void *data, SyncCounts *counts);
  coredcc::Status syncMeshes(const RenderWorld &world, const MeshIndex &index, SyncCounts *counts);
  /* The face numbers of meshes whose numbers aren't on the GPU yet for their version. */
  void syncFaces(const RenderWorld &world, SyncCounts *counts);
  /* units_ and pieces_, with their ranges of indices, leftOut_ and wantedLists_. */
  void syncUnits(const RenderWorld &world, const MeshIndex &index);
  /* The UV sets that drawn pieces' shaders read, likewise. */
  void syncUvs(const RenderWorld &world, const MeshIndex &index, SyncCounts *counts);
  /* The turned indices of the meshes that mirrored units draw, likewise. */
  coredcc::Status syncTurned(const MeshIndex &index, SyncCounts *counts);
  /* The transform buffer, with the lists in wantedLists_. */
  void syncTransforms(const MeshIndex &index, SyncCounts *counts);
  /* Gives each piece its slot, and frees those of the pieces that are gone. */
  void syncSlots(const RenderWorld &world);
  coredcc::Status syncObjects(const RenderWorld &world, const double3 &origin, WGPUBindGroupLayout objectLayout,
                              SyncCounts *counts);
  coredcc::Status syncValues(const RenderWorld &world, WGPUBindGroupLayout layout, SyncCounts *counts);
  void syncLists(const RenderWorld &world, std::span<const uint32_t> programs,
                 std::span<const litestl::util::Vector<uint64_t>> images);
  void syncCasts(const RenderWorld &world);

  gpu::Device &device_;
  uint64_t serial_ = 0;
  std::unique_ptr<gather::LightGatherer> gatherer_;
  TriangleGroups triangleGroups_;
  MeshPages pages_;
  litestl::util::Vector<MeshRanges> meshes_;
  litestl::util::Map<uint64_t, int> meshIndex_;
  uint64_t nextGeneration_ = 1;

  litestl::util::Vector<Unit> units_;
  litestl::util::Vector<Piece> pieces_;
  litestl::util::Vector<LeftOut> leftOut_;
  /* The world's objects at the last sync. */
  uint32_t objectCount_ = 0;
  litestl::util::Map<SlotKey, uint32_t> slots_;
  litestl::util::Vector<uint32_t> freeSlots_;
  /* Per slot: a clump's name among the casters (Caster::id), never given twice. */
  litestl::util::Vector<uint64_t> casterIds_;
  uint64_t nextCaster_ = uint64_t(1) << 32;
  uint32_t slotCount_ = 0;
  /* Per slot: what the GPU holds, and whether it holds anything yet. */
  litestl::util::Vector<GpuObject> written_;
  litestl::util::Vector<uint8_t> valid_;
  WGPUBuffer objects_ = nullptr;
  WGPUBindGroup objectGroup_ = nullptr;
  uint32_t objectCapacity_ = 0;
  uint64_t objectGeneration_ = 0;

  /* The copies' transforms, in copies: what this frame needs, and what the buffer holds. No buffer until a frame has
   * copies; its generation is then 0. */
  litestl::util::Vector<HeldList> wantedLists_;
  litestl::util::Vector<HeldList> heldLists_;
  WGPUBuffer transforms_ = nullptr;
  uint32_t transformCapacity_ = 0;
  uint64_t transformGeneration_ = 0;

  /* What the values buffer holds, and where each of the world's shaders starts in it, in float4s. */
  litestl::util::Vector<float> values_;
  litestl::util::Vector<uint32_t> valuesStart_;
  WGPUBuffer valuesBuffer_ = nullptr;
  WGPUBindGroup valuesGroup_ = nullptr;
  uint32_t valuesCapacity_ = 0;
  uint64_t valuesGeneration_ = 0;

  litestl::util::Vector<DrawList> lists_;
  /* The casters' groups by id (lights/cast_groups.h), and the same with slots, meshes and bundles. */
  litestl::util::Vector<CastMembers> castMembers_;
  litestl::util::Vector<CastGroup> castGroups_;
  uint64_t nextCastVersion_ = 1;
  uint64_t bytesUploaded_ = 0;
};

} // namespace forgedcc::render
