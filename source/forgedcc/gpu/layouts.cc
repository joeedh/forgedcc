#include "forgedcc/gpu/layouts.h"

#include <cstdio>

namespace forgedcc::gpu {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;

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
    case BindingKind::DepthTexture:
      e.texture.sampleType = b.sampleType;
      e.texture.viewDimension = b.dimension;
      break;
    case BindingKind::StorageTexture:
      e.storageTexture.access = b.access;
      e.storageTexture.format = b.format;
      e.storageTexture.viewDimension = b.dimension;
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

/** The stages of the entry points in @p mask that use @p b. */
WGPUShaderStage stagesUsing(const CompiledProgram &program, const ShaderBinding &b, uint32_t mask)
{
  WGPUShaderStage v = WGPUShaderStage_None;
  for (int e = 0; e < int(program.entryPoints.size()) && e < 32; e++) {
    if ((mask >> e & 1) && (b.usedBy >> e & 1)) {
      v = WGPUShaderStage(v | program.entryPoints[e].stage);
    }
  }
  return v;
}

Status storageTextureFormats(const CompiledProgram &program, uint32_t mask)
{
  string missing;
  for (const ShaderBinding &b : program.bindings) {
    if (b.kind == BindingKind::StorageTexture && b.format == WGPUTextureFormat_Undefined &&
        stagesUsing(program, b, mask) != WGPUShaderStage_None) {
      missing += string(" ") + b.name.c_str();
    }
  }
  if (missing.size() == 0) {
    return Status();
  }
  return Status::error(StatusCode::InvalidArgument,
                       string("storage textures without a [format(...)] WebGPU has:") + missing.c_str());
}

/** Why the entry @p e can't hold @p b, or "" if it can. */
string mismatch(const ShaderBinding &b, const WGPUBindGroupLayoutEntry &e)
{
  const bool buffer = e.buffer.type != WGPUBufferBindingType_BindingNotUsed;
  const bool texture = e.texture.sampleType != WGPUTextureSampleType_BindingNotUsed;
  const bool storageTexture = e.storageTexture.access != WGPUStorageTextureAccess_BindingNotUsed;
  const bool sampler = e.sampler.type != WGPUSamplerBindingType_BindingNotUsed;
  switch (b.kind) {
    case BindingKind::UniformBuffer:
      if (!buffer || e.buffer.type != WGPUBufferBindingType_Uniform) {
        return "the layout's entry isn't a uniform buffer";
      }
      if (e.buffer.minBindingSize != 0 && e.buffer.minBindingSize < b.size) {
        return "the layout's minimum size is smaller than the shader's uniforms";
      }
      return "";
    case BindingKind::StorageBuffer:
      return buffer && e.buffer.type == WGPUBufferBindingType_Storage ? "" : "the layout's entry isn't a storage buffer";
    case BindingKind::ReadOnlyStorageBuffer:
      return buffer && e.buffer.type == WGPUBufferBindingType_ReadOnlyStorage
                 ? ""
                 : "the layout's entry isn't a read-only storage buffer";
    case BindingKind::Texture:
    case BindingKind::DepthTexture: {
      if (!texture) {
        return "the layout's entry isn't a texture";
      }
      if (e.texture.viewDimension != b.dimension) {
        return "the view dimensions differ";
      }
      const WGPUTextureSampleType t = e.texture.sampleType;
      const bool fits = b.sampleType == WGPUTextureSampleType_Float
                            ? t == WGPUTextureSampleType_Float || t == WGPUTextureSampleType_UnfilterableFloat
                            : t == b.sampleType;
      return fits ? "" : "the sample types differ";
    }
    case BindingKind::StorageTexture:
      if (!storageTexture) {
        return "the layout's entry isn't a storage texture";
      }
      if (e.storageTexture.format != b.format || e.storageTexture.access != b.access) {
        return "the format or the access differs";
      }
      return e.storageTexture.viewDimension == b.dimension ? "" : "the view dimensions differ";
    case BindingKind::Sampler:
      return sampler && e.sampler.type != WGPUSamplerBindingType_Comparison ? ""
                                                                           : "the layout's entry isn't a sampler";
    case BindingKind::ComparisonSampler:
      return sampler && e.sampler.type == WGPUSamplerBindingType_Comparison
                 ? ""
                 : "the layout's entry isn't a comparison sampler";
  }
  return "unknown kind";
}

} // namespace

ProgramLayout::~ProgramLayout()
{
  if (pipeline_) {
    wgpuPipelineLayoutRelease(pipeline_);
  }
  for (WGPUBindGroupLayout g : groups_) {
    wgpuBindGroupLayoutRelease(g);
  }
}

Status ProgramLayout::init(Device &device, const CompiledProgram &program, uint32_t entryPointMask)
{
  Status s = storageTextureFormats(program, entryPointMask);
  if (!s.ok()) {
    return s;
  }
  uint32_t groupCount = 0;
  for (const ShaderBinding &b : program.bindings) {
    if (stagesUsing(program, b, entryPointMask) != WGPUShaderStage_None) {
      groupCount = b.group + 1 > groupCount ? b.group + 1 : groupCount;
    }
  }
  device.pushErrorScopes();
  for (uint32_t g = 0; g < groupCount; g++) {
    Vector<WGPUBindGroupLayoutEntry> entries;
    for (const ShaderBinding &b : program.bindings) {
      const WGPUShaderStage v = stagesUsing(program, b, entryPointMask);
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

FixedEntry uniformEntry(uint32_t group, uint32_t binding, WGPUShaderStage visibility, uint64_t minSize)
{
  FixedEntry f{group};
  f.entry.binding = binding;
  f.entry.visibility = visibility;
  f.entry.buffer.type = WGPUBufferBindingType_Uniform;
  f.entry.buffer.minBindingSize = minSize;
  return f;
}

FixedEntry storageBufferEntry(uint32_t group, uint32_t binding, bool readOnly, WGPUShaderStage visibility)
{
  FixedEntry f{group};
  f.entry.binding = binding;
  f.entry.visibility = visibility;
  f.entry.buffer.type = readOnly ? WGPUBufferBindingType_ReadOnlyStorage : WGPUBufferBindingType_Storage;
  return f;
}

FixedEntry textureEntry(uint32_t group, uint32_t binding, WGPUTextureViewDimension dimension,
                        WGPUTextureSampleType sampleType, WGPUShaderStage visibility)
{
  FixedEntry f{group};
  f.entry.binding = binding;
  f.entry.visibility = visibility;
  f.entry.texture.sampleType = sampleType;
  f.entry.texture.viewDimension = dimension;
  return f;
}

FixedEntry storageTextureEntry(uint32_t group, uint32_t binding, WGPUTextureFormat format,
                               WGPUStorageTextureAccess access, WGPUTextureViewDimension dimension,
                               WGPUShaderStage visibility)
{
  FixedEntry f{group};
  f.entry.binding = binding;
  f.entry.visibility = visibility;
  f.entry.storageTexture.access = access;
  f.entry.storageTexture.format = format;
  f.entry.storageTexture.viewDimension = dimension;
  return f;
}

FixedEntry samplerEntry(uint32_t group, uint32_t binding, WGPUSamplerBindingType type, WGPUShaderStage visibility)
{
  FixedEntry f{group};
  f.entry.binding = binding;
  f.entry.visibility = visibility;
  f.entry.sampler.type = type;
  return f;
}

FixedLayout::~FixedLayout()
{
  if (pipeline_) {
    wgpuPipelineLayoutRelease(pipeline_);
  }
  for (WGPUBindGroupLayout g : groups_) {
    wgpuBindGroupLayoutRelease(g);
  }
}

Status FixedLayout::init(Device &device, const Vector<FixedEntry> &entries, const char *label)
{
  entries_ = entries;
  uint32_t groupCount = 0;
  for (const FixedEntry &f : entries) {
    groupCount = f.group + 1 > groupCount ? f.group + 1 : groupCount;
  }
  device.pushErrorScopes();
  for (uint32_t g = 0; g < groupCount; g++) {
    Vector<WGPUBindGroupLayoutEntry> list;
    for (const FixedEntry &f : entries) {
      if (f.group == g) {
        list.append(f.entry);
      }
    }
    char name[96];
    snprintf(name, sizeof(name), "%s group %u", label, g);
    WGPUBindGroupLayoutDescriptor desc = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    desc.label = {name, WGPU_STRLEN};
    desc.entryCount = list.size();
    desc.entries = list.size() > 0 ? list.data() : nullptr;
    groups_.append(wgpuDeviceCreateBindGroupLayout(device.device(), &desc));
  }
  WGPUPipelineLayoutDescriptor desc = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
  desc.label = {label, WGPU_STRLEN};
  desc.bindGroupLayoutCount = groups_.size();
  desc.bindGroupLayouts = groups_.size() > 0 ? groups_.data() : nullptr;
  pipeline_ = wgpuDeviceCreatePipelineLayout(device.device(), &desc);
  return device.popErrorScopes(label);
}

Status FixedLayout::check(const CompiledProgram &program, uint32_t entryPointMask) const
{
  string problems;
  char buf[256];
  for (const ShaderBinding &b : program.bindings) {
    const WGPUShaderStage used = stagesUsing(program, b, entryPointMask);
    if (used == WGPUShaderStage_None) {
      continue;
    }
    const WGPUBindGroupLayoutEntry *e = nullptr;
    for (const FixedEntry &f : entries_) {
      if (f.group == b.group && f.entry.binding == b.binding) {
        e = &f.entry;
      }
    }
    string why;
    if (e == nullptr) {
      why = "the layout has no entry there";
    } else if ((e->visibility & used) != used) {
      why = "the layout's entry isn't visible to every stage that uses it";
    } else {
      why = mismatch(b, *e);
    }
    if (why.size() > 0) {
      snprintf(buf, sizeof(buf), "  (%u,%u) %s, a %s: %s\n", b.group, b.binding, b.name.c_str(),
               bindingKindName(b.kind), why.c_str());
      problems += buf;
    }
  }
  if (problems.size() == 0) {
    return Status();
  }
  return Status::error(StatusCode::InvalidArgument, string("the program doesn't fit the layout:\n") + problems.c_str());
}

} // namespace forgedcc::gpu
