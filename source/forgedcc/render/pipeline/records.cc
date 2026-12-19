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

UniformRecords::~UniformRecords()
{
  destroyBuffer(all_);
  destroyBuffer(small_);
}

coredcc::Status UniformRecords::init(gpu::Device &device, const char *label, size_t bytes, uint32_t count)
{
  if (bytes == 0 || bytes % 4 != 0 || count == 0) {
    return coredcc::Status::error(coredcc::StatusCode::InvalidArgument, "uniform records of a size that isn't 4n");
  }
  device.pushErrorScopes();
  WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
  bd.label = {label, WGPU_STRLEN};
  bd.size = bytes * count;
  bd.usage = WGPUBufferUsage(WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst);
  all_ = wgpuDeviceCreateBuffer(device.device(), &bd);
  bd.size = bytes;
  bd.usage = WGPUBufferUsage(WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst);
  small_ = wgpuDeviceCreateBuffer(device.device(), &bd);
  bytes_ = bytes;
  label_ = label;
  last_.resize(bytes * count);
  valid_.resize(count);
  for (uint32_t i = 0; i < count; i++) {
    valid_[int(i)] = 0;
  }
  return device.popErrorScopes(label);
}

coredcc::Status UniformRecords::reserve(gpu::Device &device, uint32_t count)
{
  if (count <= this->count()) {
    return coredcc::Status();
  }
  destroyBuffer(all_);
  device.pushErrorScopes();
  WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
  bd.label = {label_, WGPU_STRLEN};
  bd.size = bytes_ * count;
  bd.usage = WGPUBufferUsage(WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst);
  all_ = wgpuDeviceCreateBuffer(device.device(), &bd);
  last_.resize(bytes_ * count);
  valid_.resize(count);
  for (uint32_t i = 0; i < count; i++) {
    valid_[int(i)] = 0;
  }
  return device.popErrorScopes(label_);
}

size_t UniformRecords::set(gpu::Device &device, uint32_t i, const void *data)
{
  uint8_t *held = last_.data() + size_t(i) * bytes_;
  if (valid_[int(i)] != 0 && memcmp(held, data, bytes_) == 0) {
    return 0;
  }
  wgpuQueueWriteBuffer(device.queue(), all_, uint64_t(i) * bytes_, data, bytes_);
  memcpy(held, data, bytes_);
  valid_[int(i)] = 1;
  return bytes_;
}

void UniformRecords::copyTo(WGPUCommandEncoder encoder, uint32_t i) const
{
  wgpuCommandEncoderCopyBufferToBuffer(encoder, all_, uint64_t(i) * bytes_, small_, 0, bytes_);
}

} // namespace forgedcc::render::pipeline
