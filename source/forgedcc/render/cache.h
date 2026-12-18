#pragma once

/** \file
 * The GPU copies of one host's render world (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The
 * shape", 3): meshes, the object buffer, and the draw lists with their render bundles. A Host owns one
 * and drops it before the renderer goes.
 *
 * What a frame's sync() does, and what makes a list's bundles stale:
 * - **Meshes** keep their buffers across versions. A new version uploads its changed ranges (all of it when
 *   none are given). A mesh that outgrows its buffers gets new ones, with a new generation.
 * - **Objects** keep a slot from frame to frame, by id; a removed object's slot is reused. Each slot's
 *   GpuObject is kept on the CPU, and only slots whose bytes changed are written. The GPU's matrices are
 *   relative to the camera's origin, so moving the origin rewrites every slot, and turning the camera
 *   rewrites none. The buffer grows by doubling, as a new buffer with a new generation.
 * - **Material values** (C4 §6): the world's shaders' values, one after another in a buffer of `float4`
 *   (group 1); an object's `ObjectData.id.y` is where its material's start. Only the `float4`s that changed
 *   are written. The buffer grows by doubling, from one `float4`, as a new buffer with a new generation.
 * - **Lists:** one per material program, its objects in the world's order, with the union of their world
 *   bounds. Its signature covers each item's slot, its mesh's buffers' generation and index count, and the
 *   object and values buffers' generations. When the signature changes, so does the version, and the list's bundles
 *   are re-encoded. A bundle therefore never draws from a buffer that was destroyed or replaced.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/world.h"

#include "litestl/util/map.h"

#include <span>

namespace forgedcc::render {

/** The passes a list is drawn in, each with a render bundle of its own. */
enum class PassKind : int32_t { Shadow, Prepass, Main, MainMsaa, BackFaces, PrepassFaces };
constexpr int kPassKinds = 6;

/** What one sync() wrote. */
struct SyncCounts {
  uint32_t objectsWritten = 0;
  uint32_t meshesUploaded = 0;
  /** Into mesh and object buffers. */
  uint64_t bytesUploaded = 0;
};

class RenderCache {
public:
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
    uint32_t indexCount = 0;
    uint32_t vertexCapacity = 0;
    uint32_t indexCapacity = 0;
  };

  struct DrawItem {
    uint32_t slot = 0;
    uint64_t mesh = 0;
  };

  struct Bundle {
    WGPURenderBundle bundle = nullptr;
    /** The list's version and the renderer's key it was encoded for. */
    uint64_t version = 0;
    uint64_t key = 0;
  };

  struct DrawList {
    uint32_t program = 0;
    uint64_t version = 0;
    uint64_t signature = 0;
    litestl::util::Vector<DrawItem> items;
    Bounds3d bounds;
    Bundle bundles[kPassKinds];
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
   * keys the lists.
   */
  coredcc::Status sync(const RenderWorld &world, const double3 &origin, std::span<const uint32_t> programs,
                       const Layouts &layouts, SyncCounts *counts, bool faces = false);

  /** A mesh's buffers after sync(); null for an unknown id. */
  const MeshBuffers *mesh(uint64_t id) const;
  /** The lists after sync(), by program, in the order their programs first appear in the world. */
  litestl::util::Vector<DrawList> &lists()
  {
    return lists_;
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
  coredcc::Status syncMeshes(const RenderWorld &world, SyncCounts *counts);
  /* The face buffers of meshes whose numbers aren't on the GPU yet for their version. */
  void syncFaces(const RenderWorld &world, SyncCounts *counts);
  coredcc::Status syncObjects(const RenderWorld &world, const double3 &origin, WGPUBindGroupLayout objectLayout,
                              SyncCounts *counts);
  coredcc::Status syncValues(const RenderWorld &world, WGPUBindGroupLayout layout, SyncCounts *counts);
  void syncLists(const RenderWorld &world, std::span<const uint32_t> programs);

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
  WGPUBuffer valuesBuffer_ = nullptr;
  WGPUBindGroup valuesGroup_ = nullptr;
  uint32_t valuesCapacity_ = 0;
  uint64_t valuesGeneration_ = 0;

  litestl::util::Vector<DrawList> lists_;
  uint64_t bytesUploaded_ = 0;
};

} // namespace forgedcc::render
