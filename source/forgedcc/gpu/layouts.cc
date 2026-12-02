#include "forgedcc/gpu/layouts.h"

namespace forgedcc::gpu {

using coredcc::Status;
using litestl::util::string;
using litestl::util::Vector;

ProgramLayout::~ProgramLayout()
{
  if (pipeline_) {
    wgpuPipelineLayoutRelease(pipeline_);
  }
  for (WGPUBindGroupLayout g : groups_) {
    wgpuBindGroupLayoutRelease(g);
  }
}

namespace {

WGPUBindGroupLayoutEntry entryFor(const ShaderBinding &b, WGPUShaderStage visibility)
{
  WGPUBindGroupLayoutEntry e = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
  e.binding = b.binding;
  e.visibility = visibility;
  switch (b.kind) {
    case BindingKind::UniformBuffer:
      e.buffer.type = WGPUBufferBindingType_Uniform;
      e.buffer.minBindingSize = b.size;
      break;
    case BindingKind::StorageBuffer:
      e.buffer.type = WGPUBufferBindingType_Storage;
      break;
    case BindingKind::ReadOnlyStorageBuffer:
      e.buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
      break;
    case BindingKind::Texture:
      e.texture.sampleType = WGPUTextureSampleType_Float;
      e.texture.viewDimension = b.dimension;
      break;
    case BindingKind::DepthTexture:
      e.texture.sampleType = WGPUTextureSampleType_Depth;
      e.texture.viewDimension = b.dimension;
      break;
    case BindingKind::Sampler:
      e.sampler.type = WGPUSamplerBindingType_Filtering;
      break;
    case BindingKind::ComparisonSampler:
      e.sampler.type = WGPUSamplerBindingType_Comparison;
      break;
  }
  return e;
}

} // namespace

Status ProgramLayout::init(Device &device, const CompiledProgram &program, uint32_t entryPointMask)
{
  /* The stages of the chosen entry points that use a binding; none if they don't use it. */
  const auto visibility = [&](const ShaderBinding &b) {
    WGPUShaderStage v = WGPUShaderStage_None;
    for (int e = 0; e < int(program.entryPoints.size()) && e < 32; e++) {
      if ((entryPointMask >> e & 1) && (b.usedBy >> e & 1)) {
        v = WGPUShaderStage(v | program.entryPoints[e].stage);
      }
    }
    return v;
  };
  uint32_t groupCount = 0;
  for (const ShaderBinding &b : program.bindings) {
    if (visibility(b) != WGPUShaderStage_None) {
      groupCount = b.group + 1 > groupCount ? b.group + 1 : groupCount;
    }
  }
  device.pushErrorScopes();
  for (uint32_t g = 0; g < groupCount; g++) {
    Vector<WGPUBindGroupLayoutEntry> entries;
    for (const ShaderBinding &b : program.bindings) {
      const WGPUShaderStage v = visibility(b);
      if (b.group == g && v != WGPUShaderStage_None) {
        entries.append(entryFor(b, v));
      }
    }
    WGPUBindGroupLayoutDescriptor desc = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    desc.entryCount = entries.size();
    desc.entries = entries.size() > 0 ? entries.data() : nullptr;
    groups_.append(wgpuDeviceCreateBindGroupLayout(device.device(), &desc));
  }
  WGPUPipelineLayoutDescriptor desc = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
  desc.bindGroupLayoutCount = groups_.size();
  desc.bindGroupLayouts = groups_.size() > 0 ? groups_.data() : nullptr;
  pipeline_ = wgpuDeviceCreatePipelineLayout(device.device(), &desc);
  return device.popErrorScopes("the program's layouts");
}

} // namespace forgedcc::gpu
