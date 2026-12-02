#pragma once

/** \file
 * Bind group and pipeline layouts made from a program's reflected bindings
 * (gpu/shader_compiler.h), so that no layout is written by hand (S2).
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

} // namespace forgedcc::gpu
