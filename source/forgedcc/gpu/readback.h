#pragma once

/** \file
 * Reading textures back through a ring of staging buffers (C2 step 1,
 * docs/plans/2026-12-01-c2-offscreen-pbr.md, "The frame", step 5).
 *
 * The use, once a frame:
 * 1. copy() records a copy of a texture region into a free staging buffer, with rows padded to
 *    256 bytes, and returns a ticket;
 * 2. the caller submits the encoder, then calls submitted(), which starts mapping the buffers;
 * 3. take() waits for a ticket's data, unpadded, and frees its slot for reuse.
 *
 * A slot is busy from copy() until its mapping arrives; then its data waits in the ring until
 * take(). When every slot is busy, copy() waits for the oldest mapping. Mappings arrive in the
 * order they were submitted.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/textures.h"

namespace forgedcc::gpu {

/** One texture region's data, read back. */
struct Readback {
  int ticket = -1;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t bytesPerTexel = 0;
  /** Rows of `width * bytesPerTexel` bytes, with no padding. */
  litestl::util::Vector<uint8_t> data;
};

class ReadbackRing {
public:
  /** @p slots staging buffers, each grown as needed. */
  ReadbackRing(Device &device, int slots = 3);
  /** Waits for mappings in flight (their callbacks hold the slots), then destroys the buffers. */
  ~ReadbackRing();
  ReadbackRing(const ReadbackRing &) = delete;
  ReadbackRing &operator=(const ReadbackRing &) = delete;

  /**
   * Records into @p encoder a copy of @p region into a free slot. Waits for the oldest mapping when
   * no slot is free; fails when every slot holds a copy not yet submitted. Returns a ticket.
   */
  coredcc::Result<int> copy(WGPUCommandEncoder encoder, const TextureRegion &region);

  /** Call after submitting the encoders that hold the copies: starts mapping them. */
  void submitted();

  /** Whether @p ticket's data has arrived, after delivering the callbacks that are due. */
  bool ready(int ticket);

  /** Waits at most @p seconds for @p ticket's data, and moves it into @p out. */
  coredcc::Status take(int ticket, Readback *out, double seconds = 30.0);

  /** The tickets in the order their mappings arrived (for tests). */
  const litestl::util::Vector<int> &arrivals() const
  {
    return arrivals_;
  }

private:
  enum class SlotState { Free, Recorded, Mapping };
  struct Slot {
    ReadbackRing *ring = nullptr;
    SlotState state = SlotState::Free;
    WGPUBuffer buffer = nullptr;
    uint64_t capacity = 0;
    int ticket = -1;
    uint32_t width = 0, height = 0, bytesPerTexel = 0, paddedRow = 0;
    WGPUFuture future = {};
  };
  struct Arrived {
    Readback data;
    coredcc::Status status;
  };

  void arrive(Slot &slot, WGPUMapAsyncStatus status, WGPUStringView message);
  coredcc::Status waitForSlot(Slot &slot, double seconds);

  Device &device_;
  litestl::util::Vector<Slot *> slots_;
  litestl::util::Vector<Arrived> arrived_;
  litestl::util::Vector<int> arrivals_;
  int nextTicket_ = 0;
};

} // namespace forgedcc::gpu
