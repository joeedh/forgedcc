#pragma once

/** \file
 * Hands out ranges of a page of N elements (docs/plans/2026-12-24-mesh-gpu-packing.md). It knows numbers only, so
 * it is tested without a GPU (tests/render/test_mesh_pages.cc).
 */

#include "forgedcc/render/world.h"

#include "litestl/util/vector.h"

#include <cstdint>

namespace forgedcc::render {

/** First fit: a range comes from the free range nearest the start that holds it. Freed neighbours are joined. */
class RangeAllocator {
public:
  /** What allocate() returns when nothing fits. */
  static constexpr uint32_t kNone = 0xffffffffu;

  explicit RangeAllocator(uint32_t size = 0);

  /** The first element of a new range of @p count; kNone when no free range holds it, or for a count of 0. */
  uint32_t allocate(uint32_t count);
  /** Frees [first, first + count), which may be a part of an allocated range or several neighbours. Returns false, and
   * changes nothing, if the range reaches outside the page or if any of it is free already. */
  bool free(uint32_t first, uint32_t count);

  uint32_t size() const
  {
    return size_;
  }
  uint32_t freeCount() const
  {
    return freeCount_;
  }
  bool empty() const
  {
    return freeCount_ == size_;
  }
  /** The free ranges in order. No two of them touch. */
  const litestl::util::Vector<Range> &freeRanges() const
  {
    return free_;
  }

private:
  uint32_t size_ = 0;
  uint32_t freeCount_ = 0;
  litestl::util::Vector<Range> free_;
};

} // namespace forgedcc::render
