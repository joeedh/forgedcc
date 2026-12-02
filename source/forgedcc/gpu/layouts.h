#pragma once

/** \file
 * Bind group and pipeline layouts.
 *
 * - ProgramLayout makes them from one program's reflected bindings (gpu/shader_compiler.h), for
 *   tools and probes that run one program alone (S2).
 * - FixedLayout is given by hand, one layout per bind group holding every entry the group can
 *   hold, and checks each program against it. The renderer uses it: WebGPU treats layouts that
 *   differ in visibility as incompatible, so per-program layouts would need a bind group per
 *   pipeline, where a fixed one serves them all (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md).
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/shader_compiler.h"

namespace forgedcc::gpu {

/** A pipeline layout and the bind group layouts it was made of, released together. */
class ProgramLayout {
public:
  ProgramLayout() = default;
  ~ProgramLayout();
  ProgramLayout(const ProgramLayout &) = delete;
  ProgramLayout &operator=(const ProgramLayout &) = delete;

  /**
   * The layouts for a pipeline made of the entry points in @p entryPointMask (bit i for
   * CompiledProgram::entryPoints[i]): one bind group layout per group from 0 to the highest
   * those entry points use, holding only the bindings they use, each visible to the stages that
   * use it; a group they don't use is an empty layout. So a pipeline never binds what it doesn't
   * read: a shadow pass doesn't bind the shadow map it renders into.
   */
  coredcc::Status init(Device &device, const CompiledProgram &program, uint32_t entryPointMask = ~0u);

  WGPUPipelineLayout pipelineLayout() const
  {
    return pipeline_;
  }
  int groupCount() const
  {
    return int(groups_.size());
  }
  WGPUBindGroupLayout group(int i) const
  {
    return groups_[i];
  }

private:
  litestl::util::Vector<WGPUBindGroupLayout> groups_;
  WGPUPipelineLayout pipeline_ = nullptr;
};

/** Vertex and fragment: the visibility of the renderer's fixed entries. */
constexpr WGPUShaderStage kVertexFragment = WGPUShaderStage(WGPUShaderStage_Vertex | WGPUShaderStage_Fragment);

/** One entry of a FixedLayout: its group and its bind group layout entry. */
struct FixedEntry {
  uint32_t group = 0;
  WGPUBindGroupLayoutEntry entry = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
};

/* Entries for FixedLayout. */
FixedEntry uniformEntry(uint32_t group, uint32_t binding, WGPUShaderStage visibility = kVertexFragment,
                        uint64_t minSize = 0);
FixedEntry storageBufferEntry(uint32_t group, uint32_t binding, bool readOnly,
                              WGPUShaderStage visibility = kVertexFragment);
FixedEntry textureEntry(uint32_t group, uint32_t binding, WGPUTextureViewDimension dimension,
                        WGPUTextureSampleType sampleType = WGPUTextureSampleType_Float,
                        WGPUShaderStage visibility = kVertexFragment);
FixedEntry storageTextureEntry(uint32_t group, uint32_t binding, WGPUTextureFormat format,
                               WGPUStorageTextureAccess access, WGPUTextureViewDimension dimension,
                               WGPUShaderStage visibility = WGPUShaderStage_Compute);
FixedEntry samplerEntry(uint32_t group, uint32_t binding, WGPUSamplerBindingType type = WGPUSamplerBindingType_Filtering,
                        WGPUShaderStage visibility = kVertexFragment);

/** Bind group layouts given by hand, and the pipeline layout of all of them. */
class FixedLayout {
public:
  FixedLayout() = default;
  ~FixedLayout();
  FixedLayout(const FixedLayout &) = delete;
  FixedLayout &operator=(const FixedLayout &) = delete;

  /**
   * One bind group layout per group from 0 to the highest in @p entries (a group with no entries
   * is empty), labelled "<label> group <i>".
   */
  coredcc::Status init(Device &device, const litestl::util::Vector<FixedEntry> &entries, const char *label);

  /**
   * Whether a pipeline of @p program's entry points in @p entryPointMask can use this layout:
   * every binding they use is an entry here, of a kind that matches, visible to the stages that
   * use it. The error names each binding that doesn't fit.
   */
  coredcc::Status check(const CompiledProgram &program, uint32_t entryPointMask = ~0u) const;

  WGPUPipelineLayout pipelineLayout() const
  {
    return pipeline_;
  }
  int groupCount() const
  {
    return int(groups_.size());
  }
  WGPUBindGroupLayout group(int i) const
  {
    return groups_[i];
  }

private:
  litestl::util::Vector<FixedEntry> entries_;
  litestl::util::Vector<WGPUBindGroupLayout> groups_;
  WGPUPipelineLayout pipeline_ = nullptr;
};

} // namespace forgedcc::gpu
