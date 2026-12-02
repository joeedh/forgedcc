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
   * One bind group layout per group from 0 to the highest the program uses (an empty one for
   * a gap), with each binding visible to the stages that use it. A binding no entry point uses
   * is visible to every stage the program has, since WebGPU wants a stage for each entry.
   */
  coredcc::Status init(Device &device, const CompiledProgram &program);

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
