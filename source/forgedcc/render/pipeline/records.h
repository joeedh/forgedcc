#pragma once

/** \file
 * Uniforms with a GPU copy: a buffer and the bytes it holds, written only when they change (the rule that an
 * unchanged frame writes 0 bytes).
 */

#include "forgedcc/gpu/device.h"

#include "coredcc/base/status.h"

#include "litestl/util/vector.h"

#include <cstddef>

namespace forgedcc::render::pipeline {

class UniformRecord {
public:
  UniformRecord() = default;
  ~UniformRecord();
  UniformRecord(const UniformRecord &) = delete;
  UniformRecord &operator=(const UniformRecord &) = delete;

  /** A uniform buffer of @p bytes. */
  coredcc::Status init(gpu::Device &device, const char *label, size_t bytes);

  /** Writes @p data (init's size) unless the buffer holds it already; returns the bytes written. */
  size_t write(gpu::Device &device, const void *data);

  WGPUBuffer buffer() const
  {
    return buffer_;
  }

private:
  WGPUBuffer buffer_ = nullptr;
  litestl::util::Vector<uint8_t> last_;
  bool valid_ = false;
};

} // namespace forgedcc::render::pipeline
