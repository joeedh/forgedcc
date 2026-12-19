#pragma once

/** \file
 * Uniforms with a GPU copy: a buffer and the bytes it holds, written only when they change (the rule that an
 * unchanged frame writes 0 bytes). UniformRecord is one uniform; UniformRecords is many, read in turn through one
 * small buffer (stage 4a of docs/plans/2026-12-17-renderer-pipeline-implementation.md, "Uniform records").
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

/**
 * Records of one size that bundles read one at a time, as a shadow map's faces will: a CPU copy, a GPU buffer of all
 * the records, and the small uniform buffer the bundles bind. Before each pass, copyTo() copies its record into the
 * small buffer on the GPU. The copy is recorded every time, also when nothing changed, because the small buffer holds
 * whichever record the last pass left there.
 */
class UniformRecords {
public:
  UniformRecords() = default;
  ~UniformRecords();
  UniformRecords(const UniformRecords &) = delete;
  UniformRecords &operator=(const UniformRecords &) = delete;

  /** @p count records of @p bytes each, a multiple of 4. */
  coredcc::Status init(gpu::Device &device, const char *label, size_t bytes, uint32_t count);

  /**
   * Makes room for at least @p count records (stage 5: one a sample). Growing makes the buffer of all records again,
   * so the next set() of each writes it; the small buffer stays, and so do the groups that bind it.
   */
  coredcc::Status reserve(gpu::Device &device, uint32_t count);

  uint32_t count() const
  {
    return uint32_t(valid_.size());
  }

  /** Writes record @p i (init's size) unless the GPU holds it already; returns the bytes written. */
  size_t set(gpu::Device &device, uint32_t i, const void *data);

  /** Records the copy of record @p i into buffer(); outside a pass. */
  void copyTo(WGPUCommandEncoder encoder, uint32_t i) const;

  /** The small buffer, one record long, which the bundles bind. */
  WGPUBuffer buffer() const
  {
    return small_;
  }

private:
  WGPUBuffer all_ = nullptr, small_ = nullptr;
  size_t bytes_ = 0;
  const char *label_ = "";
  litestl::util::Vector<uint8_t> last_;
  litestl::util::Vector<uint8_t> valid_;
};

} // namespace forgedcc::render::pipeline
