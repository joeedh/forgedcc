#pragma once

/** \file
 * The GPU copies of one host's render world (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The
 * shape", 3, "Ownership"): the meshes' buffers and the object buffer. A Host owns one and drops it
 * before the renderer goes.
 *
 * Step 3's form: a mesh is uploaded whole when its version changes, and every object is written
 * each frame. Step 8 makes both incremental and counts them.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/render/world.h"

namespace forgedcc::render {

class RenderCache {
public:
  struct MeshBuffers {
    uint64_t id = 0;
    uint64_t version = 0;
    WGPUBuffer positions = nullptr;
    WGPUBuffer normals = nullptr;
    WGPUBuffer indices = nullptr;
    uint32_t indexCount = 0;
  };

  explicit RenderCache(gpu::Device &device) : device_(device) {}
  /** Destroys every buffer. */
  ~RenderCache();
  RenderCache(const RenderCache &) = delete;
  RenderCache &operator=(const RenderCache &) = delete;

  /**
   * Uploads the meshes of @p world that are new or at another version, destroys those no longer
   * in it, and makes the object buffer hold at least its objects.
   */
  coredcc::Status sync(const RenderWorld &world);

  /** A mesh's buffers after sync(); null for an unknown id. */
  const MeshBuffers *mesh(uint64_t id) const;
  /** One GpuObject a slot, at least sync()'s object count. */
  WGPUBuffer objects() const
  {
    return objects_;
  }
  /** Bytes written to buffers since the cache was made. */
  uint64_t bytesUploaded() const
  {
    return bytesUploaded_;
  }
  void addUploaded(uint64_t bytes)
  {
    bytesUploaded_ += bytes;
  }

private:
  void destroy(MeshBuffers &m);
  WGPUBuffer upload(const char *label, WGPUBufferUsage usage, const void *data, uint64_t bytes);

  gpu::Device &device_;
  litestl::util::Vector<MeshBuffers> meshes_;
  WGPUBuffer objects_ = nullptr;
  uint32_t objectCapacity_ = 0;
  uint64_t bytesUploaded_ = 0;
};

} // namespace forgedcc::render
