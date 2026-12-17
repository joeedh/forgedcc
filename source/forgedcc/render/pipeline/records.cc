#include "forgedcc/render/pipeline/records.h"

#include "forgedcc/render/pipeline/handles.h"

#include <cstring>

namespace forgedcc::render::pipeline {

UniformRecord::~UniformRecord()
{
  destroyBuffer(buffer_);
}

coredcc::Status UniformRecord::init(gpu::Device &device, const char *label, size_t bytes)
{
  device.pushErrorScopes();
  WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
  bd.label = {label, WGPU_STRLEN};
  bd.size = bytes;
  bd.usage = WGPUBufferUsage(WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst);
  buffer_ = wgpuDeviceCreateBuffer(device.device(), &bd);
  last_.resize(bytes);
  valid_ = false;
  return device.popErrorScopes(label);
}

size_t UniformRecord::write(gpu::Device &device, const void *data)
{
  const size_t bytes = last_.size();
  if (valid_ && memcmp(last_.data(), data, bytes) == 0) {
    return 0;
  }
  wgpuQueueWriteBuffer(device.queue(), buffer_, 0, data, bytes);
  memcpy(last_.data(), data, bytes);
  valid_ = true;
  return bytes;
}

} // namespace forgedcc::render::pipeline
