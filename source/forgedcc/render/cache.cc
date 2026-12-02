#include "forgedcc/render/cache.h"

#include "forgedcc/render/gpu_data.h"

namespace forgedcc::render {

using coredcc::Status;
using litestl::util::Vector;

namespace {

void destroyBuffer(WGPUBuffer &b)
{
  if (b != nullptr) {
    wgpuBufferDestroy(b);
    wgpuBufferRelease(b);
    b = nullptr;
  }
}

} // namespace

RenderCache::~RenderCache()
{
  for (MeshBuffers &m : meshes_) {
    destroy(m);
  }
  destroyBuffer(objects_);
}

void RenderCache::destroy(MeshBuffers &m)
{
  destroyBuffer(m.positions);
  destroyBuffer(m.normals);
  destroyBuffer(m.indices);
}

WGPUBuffer RenderCache::upload(const char *label, WGPUBufferUsage usage, const void *data, uint64_t bytes)
{
  WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
  bd.label = {label, WGPU_STRLEN};
  bd.size = bytes;
  bd.usage = WGPUBufferUsage(usage | WGPUBufferUsage_CopyDst);
  WGPUBuffer b = wgpuDeviceCreateBuffer(device_.device(), &bd);
  wgpuQueueWriteBuffer(device_.queue(), b, 0, data, bytes);
  bytesUploaded_ += bytes;
  return b;
}

Status RenderCache::sync(const RenderWorld &world)
{
  /* Drop what's gone. */
  for (int i = int(meshes_.size()) - 1; i >= 0; i--) {
    if (world.findMesh(meshes_[i].id) == nullptr) {
      destroy(meshes_[i]);
      meshes_.remove_at(i);
    }
  }
  for (const RenderMesh &m : world.meshes) {
    MeshBuffers *b = nullptr;
    for (MeshBuffers &have : meshes_) {
      if (have.id == m.id) {
        b = &have;
      }
    }
    if (b != nullptr && b->version == m.version) {
      continue;
    }
    if (b == nullptr) {
      meshes_.append(MeshBuffers());
      b = &meshes_.last();
      b->id = m.id;
    }
    destroy(*b);
    b->version = m.version;
    b->indexCount = uint32_t(m.indices.size());
    if (m.indices.size() == 0) {
      continue;
    }
    b->positions = upload("mesh positions", WGPUBufferUsage_Vertex, m.positions.data(), m.positions.size() * 4);
    b->normals = upload("mesh normals", WGPUBufferUsage_Vertex, m.normals.data(), m.normals.size() * 4);
    b->indices = upload("mesh indices", WGPUBufferUsage_Index, m.indices.data(), m.indices.size() * 4);
  }

  const uint32_t needed = uint32_t(world.objects.size());
  if (objects_ == nullptr || objectCapacity_ < needed) {
    destroyBuffer(objects_);
    uint32_t capacity = objectCapacity_ < 64 ? 64 : objectCapacity_;
    while (capacity < needed) {
      capacity *= 2;
    }
    WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
    bd.label = {"objects", WGPU_STRLEN};
    bd.size = uint64_t(capacity) * sizeof(GpuObject);
    bd.usage = WGPUBufferUsage(WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst);
    objects_ = wgpuDeviceCreateBuffer(device_.device(), &bd);
    objectCapacity_ = capacity;
  }
  return Status();
}

const RenderCache::MeshBuffers *RenderCache::mesh(uint64_t id) const
{
  for (const MeshBuffers &m : meshes_) {
    if (m.id == id) {
      return &m;
    }
  }
  return nullptr;
}

} // namespace forgedcc::render
