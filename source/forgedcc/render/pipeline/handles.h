#pragma once

/** \file
 * Small helpers for webgpu.h handles that the renderer's files share: releasing, and making textures, buffers and
 * bind groups.
 */

#include "forgedcc/gpu/device.h"

#include "litestl/util/vector.h"

#include <webgpu/webgpu.h>

namespace forgedcc::render::pipeline {

template <typename T> void release(T &handle, void (*fn)(T))
{
  if (handle != nullptr) {
    fn(handle);
    handle = nullptr;
  }
}

inline void destroyTexture(WGPUTexture &t)
{
  if (t != nullptr) {
    wgpuTextureDestroy(t);
    wgpuTextureRelease(t);
    t = nullptr;
  }
}

inline void destroyBuffer(WGPUBuffer &b)
{
  if (b != nullptr) {
    wgpuBufferDestroy(b);
    wgpuBufferRelease(b);
    b = nullptr;
  }
}

inline WGPUTexture makeTexture(gpu::Device &device, const char *label, uint32_t width, uint32_t height,
                               WGPUTextureFormat format, WGPUTextureUsage usage, uint32_t samples = 1)
{
  WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
  td.label = {label, WGPU_STRLEN};
  td.size = {width, height, 1};
  td.format = format;
  td.usage = usage;
  td.sampleCount = samples;
  return wgpuDeviceCreateTexture(device.device(), &td);
}

inline WGPUBindGroupEntry bufferEntry(uint32_t binding, WGPUBuffer buffer)
{
  WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
  e.binding = binding;
  e.buffer = buffer;
  return e;
}

inline WGPUBindGroupEntry viewEntry(uint32_t binding, WGPUTextureView view)
{
  WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
  e.binding = binding;
  e.textureView = view;
  return e;
}

inline WGPUBindGroupEntry samplerBinding(uint32_t binding, WGPUSampler sampler)
{
  WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
  e.binding = binding;
  e.sampler = sampler;
  return e;
}

inline WGPUBindGroup makeGroup(gpu::Device &device, const char *label, WGPUBindGroupLayout layout,
                               const litestl::util::Vector<WGPUBindGroupEntry> &entries)
{
  WGPUBindGroupDescriptor d = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
  d.label = {label, WGPU_STRLEN};
  d.layout = layout;
  d.entryCount = entries.size();
  d.entries = entries.size() > 0 ? entries.data() : nullptr;
  return wgpuDeviceCreateBindGroup(device.device(), &d);
}

} // namespace forgedcc::render::pipeline
