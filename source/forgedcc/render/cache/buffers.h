#pragma once

/** \file
 * What cache.cc and cache/units.cc share. Nothing else includes it.
 */

#include "forgedcc/gpu/device.h"

#include <cstdint>

namespace forgedcc::render {

/** RenderCache::Piece::row of a piece without one. */
inline constexpr uint32_t kNoRow = 0xffffffffu;
/** RenderCache::Piece::slot before a piece has one. */
inline constexpr uint32_t kNoSlot = 0xffffffffu;

inline void destroyBuffer(WGPUBuffer &b)
{
  if (b != nullptr) {
    wgpuBufferDestroy(b);
    wgpuBufferRelease(b);
    b = nullptr;
  }
}

} // namespace forgedcc::render
