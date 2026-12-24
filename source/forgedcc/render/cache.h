#pragma once

/** \file
 * The GPU copies of one host's render world (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The
 * shape", 3): meshes, the object buffer, and the draw lists with their render bundles. A Host owns one
 * and drops it before the renderer goes.
 *
 * What a frame's sync() does, and what makes a list's bundles stale:
 * - **Meshes** keep their buffers across versions. A new version uploads its changed ranges (all of it when
 *   none are given). A mesh that outgrows its buffers gets new ones, with a new generation.
 * - **Mirrored objects:** a matrix that mirrors turns the triangles round, and the passes cull by which way they go.
 *   So such an object is drawn with a second index buffer, each triangle the other way round. The shadow maps draw
 *   both sides and don't need it.
 * - **Objects** keep a slot from frame to frame, by id; a removed object's slot is reused. Each slot's
 *   GpuObject is kept on the CPU, and only slots whose bytes changed are written. The GPU's matrices are
 *   relative to the camera's origin, so moving the origin rewrites every slot, and turning the camera
 *   rewrites none. The buffer grows by doubling, as a new buffer with a new generation.
 * - **Material values** (C4 §6): the world's shaders' values, one after another in a buffer of `float4`
 *   (group 1); an object's `ObjectData.id.y` is where its material's start. Only the `float4`s that changed
 *   are written. The buffer grows by doubling, from one `float4`, as a new buffer with a new generation.
 * - **Lists:** one per material program, its objects in the world's order, with the union of their world
 *   bounds, for the prepass and the main pass. Its signature covers each item's slot, its mesh's buffers'
 *   generation and index count, and the object and values buffers' generations. When the signature changes, so does
 *   the version, and the list's bundles are re-encoded. A bundle therefore never draws from a buffer that was
 *   destroyed or replaced.
 * - **Groups of casters** (stage 4a), for the shadow maps only, ignore materials: their members follow
 *   lights/cast_groups.h, by id, and their bounds are worked out on every sync. A group's signature covers each
 *   item's slot, its mesh's generation and index count, and the object buffer's generation, not the values'. A group
 *   whose signature was some group's last frame takes that group's bundles and version; any other gets a new
 *   version. So moves, reordered objects, new material values, programs and the renderer's view groups encode no
 *   shadow bundle.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/lights/cast_groups.h"
#include "forgedcc/render/world.h"

#include "litestl/util/map.h"

#include <span>

namespace forgedcc::render {

/** The passes a list is drawn in, each with a render bundle of its own. */
enum class PassKind : int32_t { Prepass, Main, MainMsaa, BackFaces, PrepassFaces, MainSeparate, Scatter, ScatterMsaa };
constexpr int kPassKinds = 8;

/** The maps a group of casters is drawn into, each with a pipeline, so a bundle, of its own. Cube is stage 4b's. */
enum class CastKind : int32_t { Sun, Cube };
constexpr int kCastKinds = 2;

/** What one sync() wrote. */
struct SyncCounts {
  uint32_t objectsWritten = 0;
  uint32_t meshesUploaded = 0;
  /** Into mesh and object buffers. */
  uint64_t bytesUploaded = 0;
};

class RenderCache {
public:
  /** A UV set of a mesh, a float2 a vertex. */
  struct UvBuffer {
    litestl::util::string name;
    WGPUBuffer buffer = nullptr;
    /** The mesh's version it was written for. */
    uint64_t version = 0;
  };

  struct MeshBuffers {
    uint64_t id = 0;
    uint64_t version = 0;
    /** Changes whenever the buffers are made again. */
    uint64_t generation = 0;
    WGPUBuffer positions = nullptr;
    WGPUBuffer normals = nullptr;
    WGPUBuffer indices = nullptr;
    /** The face numbers, a float a vertex, -1 for a mesh without them: made in the first frame that needs them
     * (stage 3b), written again when the mesh's version moved, and kept. */
    WGPUBuffer faces = nullptr;
    uint64_t facesVersion = 0;
    /** The sets drawn so far: each made in the first picture that draws it, written again when the mesh's version moved,
     * and kept while the mesh has the set. */
    litestl::util::Vector<UvBuffer> uvs;
    /** The buffer of a set; null for one not drawn yet. */
    WGPUBuffer uvSet(const litestl::util::string &name) const
    {
      for (const UvBuffer &u : uvs) {
        if (u.name == name) {
          return u.buffer;
        }
      }
      return nullptr;
    }
    /** The indices with each triangle the other way round, for objects whose matrix mirrors: made in the first frame
     * that draws one, written again when the mesh's version moved, and kept. */
    WGPUBuffer turned = nullptr;
    uint64_t turnedVersion = 0;
    uint32_t indexCount = 0;
    uint32_t vertexCapacity = 0;
    uint32_t indexCapacity = 0;
  };

  struct DrawItem {
    uint32_t slot = 0;
    uint64_t mesh = 0;
    /** The object's matrix mirrors: drawn with MeshBuffers::turned. */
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
    /** Its items that scatter, and their bounds: the pass scatter_light's part of the list. */
    uint32_t scattering = 0;
    Bounds3d scatterBounds;
    Bounds3d bounds;
    Bundle bundles[kPassKinds];
  };

  /** A caster in a group: its RenderObject::id, its slot, its mesh and its world bounds (not in the signature). */
  struct CastItem {
    uint32_t id = 0;
    uint32_t slot = 0;
    uint64_t mesh = 0;
    Bounds3d bounds;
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

  explicit RenderCache(gpu::Device &device) : device_(device) {}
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
   * keys the lists. @p images has the images of each, for a picture; without them no UVs go to the GPU either.
   */
  coredcc::Status sync(const RenderWorld &world, const double3 &origin, std::span<const uint32_t> programs,
                       const Layouts &layouts, SyncCounts *counts, bool faces = false,
                       std::span<const litestl::util::Vector<uint64_t>> images = {});

  /** A mesh's buffers after sync(); null for an unknown id. */
  const MeshBuffers *mesh(uint64_t id) const;
  /** The lists after sync(), by program, images and UV sets, in the order their programs first appear in the world. */
  litestl::util::Vector<DrawList> &lists()
  {
    return lists_;
  }
  /** The groups of casters after sync(), for the shadow passes. */
  litestl::util::Vector<CastGroup> &castGroups()
  {
    return castGroups_;
  }
  /** Group 1: the material values. Replaced when the buffer grows. */
  WGPUBindGroup valuesGroup() const
  {
    return valuesGroup_;
  }
  /** Group 2: the object buffer. Replaced when the buffer grows. */
  WGPUBindGroup objectGroup() const
  {
    return objectGroup_;
  }
  /** The slot of the object with @p id after sync(); -1 for one it doesn't have. */
  int slotOf(uint32_t id) const;
  /** Bytes written to buffers since the cache was made. */
  uint64_t bytesUploaded() const
  {
    return bytesUploaded_;
  }

private:
  void destroy(MeshBuffers &m);
  WGPUBuffer makeBuffer(const char *label, WGPUBufferUsage usage, uint64_t bytes);
  void write(WGPUBuffer buffer, uint64_t offset, const void *data, uint64_t bytes, SyncCounts *counts);
  coredcc::Status syncMeshes(const RenderWorld &world, const MeshIndex &index, SyncCounts *counts);
  /* The face buffers of meshes whose numbers aren't on the GPU yet for their version. */
  void syncFaces(const RenderWorld &world, SyncCounts *counts);
  /* The UV sets that drawn objects' shaders read, likewise. */
  void syncUvs(const RenderWorld &world, const MeshIndex &index, SyncCounts *counts);
  /* The turned indices of the meshes that mirrored objects draw, likewise. */
  void syncTurned(const RenderWorld &world, const MeshIndex &index, SyncCounts *counts);
  coredcc::Status syncObjects(const RenderWorld &world, const double3 &origin, WGPUBindGroupLayout objectLayout,
                              SyncCounts *counts);
  coredcc::Status syncValues(const RenderWorld &world, WGPUBindGroupLayout layout, SyncCounts *counts);
  /* The drawn objects' world bounds, by the world's object index; empty for one that isn't drawn. */
  void syncBounds(const RenderWorld &world, const MeshIndex &index);
  void syncLists(const RenderWorld &world, std::span<const uint32_t> programs,
                 std::span<const litestl::util::Vector<uint64_t>> images);
  void syncCasts(const RenderWorld &world);

  gpu::Device &device_;
  litestl::util::Vector<MeshBuffers> meshes_;
  litestl::util::Map<uint64_t, int> meshIndex_;
  uint64_t nextGeneration_ = 1;

  litestl::util::Map<uint32_t, uint32_t> slots_;
  litestl::util::Vector<uint32_t> freeSlots_;
  uint32_t slotCount_ = 0;
  /* Per slot: what the GPU holds, and whether it holds anything yet. */
  litestl::util::Vector<GpuObject> written_;
  litestl::util::Vector<uint8_t> valid_;
  WGPUBuffer objects_ = nullptr;
  WGPUBindGroup objectGroup_ = nullptr;
  uint32_t objectCapacity_ = 0;
  uint64_t objectGeneration_ = 0;

  /* What the values buffer holds, and where each of the world's shaders starts in it, in float4s. */
  litestl::util::Vector<float> values_;
  litestl::util::Vector<uint32_t> valuesStart_;
  /* By object of the world: the row of a fixed material that scatters, after every program's values; kNoRow for none. */
  litestl::util::Vector<uint32_t> fixedRows_;
  WGPUBuffer valuesBuffer_ = nullptr;
  WGPUBindGroup valuesGroup_ = nullptr;
  uint32_t valuesCapacity_ = 0;
  uint64_t valuesGeneration_ = 0;

  litestl::util::Vector<DrawList> lists_;
  litestl::util::Vector<Bounds3d> objectBounds_;
  /* The casters' groups by id (lights/cast_groups.h), and the same with slots, meshes and bundles. */
  litestl::util::Vector<CastMembers> castMembers_;
  litestl::util::Vector<CastGroup> castGroups_;
  uint64_t nextCastVersion_ = 1;
  uint64_t bytesUploaded_ = 0;
};

} // namespace forgedcc::render
