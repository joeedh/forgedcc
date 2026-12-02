#include "forgedcc/gpu/readback.h"

#include <cstdio>
#include <cstring>

namespace forgedcc::gpu {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;

ReadbackRing::ReadbackRing(Device &device, int slots) : device_(device)
{
  for (int i = 0; i < slots; i++) {
    Slot *s = new Slot();
    s->ring = this;
    slots_.append(s);
  }
}

ReadbackRing::~ReadbackRing()
{
  for (Slot *s : slots_) {
    /* A mapping that never arrives keeps its slot: its callback may still come. */
    const bool settled = s->state != SlotState::Mapping || waitForSlot(*s, 30.0).ok();
    if (s->buffer) {
      wgpuBufferDestroy(s->buffer);
      wgpuBufferRelease(s->buffer);
    }
    if (settled) {
      delete s;
    }
  }
}

Status ReadbackRing::waitForSlot(Slot &slot, double seconds)
{
  if (slot.state != SlotState::Mapping) {
    return Status();
  }
  return device_.wait(slot.future, "a readback", seconds);
}

Result<int> ReadbackRing::copy(WGPUCommandEncoder encoder, const TextureRegion &region)
{
  Slot *slot = nullptr;
  Slot *oldest = nullptr;
  for (Slot *s : slots_) {
    if (s->state == SlotState::Free && slot == nullptr) {
      slot = s;
    }
    if (s->state == SlotState::Mapping && (oldest == nullptr || s->ticket < oldest->ticket)) {
      oldest = s;
    }
  }
  if (slot == nullptr && oldest == nullptr) {
    return Status::error(StatusCode::InvalidArgument,
                         "every readback slot holds a copy not yet submitted: submit, and call submitted()");
  }
  if (slot == nullptr) {
    Status w = waitForSlot(*oldest, 30.0);
    if (!w.ok()) {
      return w;
    }
    slot = oldest;
  }

  const TextureRegion r = region.resolved();
  WGPUTextureFormat format = wgpuTextureGetFormat(r.texture);
  if (format == WGPUTextureFormat_Depth32FloatStencil8 && r.aspect == WGPUTextureAspect_DepthOnly) {
    format = WGPUTextureFormat_Depth32Float;
  }
  const uint32_t texel = bytesPerTexel(format);
  if (texel == 0) {
    return Status::error(StatusCode::Unsupported, "reading back: a texture format this code doesn't handle");
  }
  const uint32_t paddedRow = (r.width * texel + 255) & ~255u;
  const uint64_t bytes = uint64_t(paddedRow) * r.height;
  if (slot->capacity < bytes) {
    if (slot->buffer) {
      wgpuBufferDestroy(slot->buffer);
      wgpuBufferRelease(slot->buffer);
    }
    WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
    bd.label = {"readback", WGPU_STRLEN};
    bd.size = bytes;
    bd.usage = WGPUBufferUsage(WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst);
    slot->buffer = wgpuDeviceCreateBuffer(device_.device(), &bd);
    slot->capacity = bytes;
  }
  WGPUTexelCopyTextureInfo src = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
  src.texture = r.texture;
  src.mipLevel = r.mip;
  src.origin = {r.x, r.y, r.layer};
  src.aspect = r.aspect;
  WGPUTexelCopyBufferInfo dst = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
  dst.buffer = slot->buffer;
  dst.layout.bytesPerRow = paddedRow;
  dst.layout.rowsPerImage = r.height;
  const WGPUExtent3D size = {r.width, r.height, 1};
  wgpuCommandEncoderCopyTextureToBuffer(encoder, &src, &dst, &size);

  slot->state = SlotState::Recorded;
  slot->ticket = nextTicket_++;
  slot->width = r.width;
  slot->height = r.height;
  slot->bytesPerTexel = texel;
  slot->paddedRow = paddedRow;
  return slot->ticket;
}

void ReadbackRing::submitted()
{
  /* In ticket order, so the mappings arrive in that order. */
  for (;;) {
    Slot *next = nullptr;
    for (Slot *s : slots_) {
      if (s->state == SlotState::Recorded && (next == nullptr || s->ticket < next->ticket)) {
        next = s;
      }
    }
    if (next == nullptr) {
      return;
    }
    next->state = SlotState::Mapping;
    WGPUBufferMapCallbackInfo cb = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
    cb.mode = WGPUCallbackMode_AllowProcessEvents;
    cb.callback = [](WGPUMapAsyncStatus status, WGPUStringView message, void *u1, void *) {
      Slot &slot = *static_cast<Slot *>(u1);
      slot.ring->arrive(slot, status, message);
    };
    cb.userdata1 = next;
    next->future = wgpuBufferMapAsync(next->buffer, WGPUMapMode_Read, 0, uint64_t(next->paddedRow) * next->height, cb);
  }
}

void ReadbackRing::arrive(Slot &slot, WGPUMapAsyncStatus status, WGPUStringView message)
{
  Arrived a;
  a.data.ticket = slot.ticket;
  a.data.width = slot.width;
  a.data.height = slot.height;
  a.data.bytesPerTexel = slot.bytesPerTexel;
  if (status == WGPUMapAsyncStatus_Success) {
    const size_t row = size_t(slot.width) * slot.bytesPerTexel;
    const uint8_t *mapped = static_cast<const uint8_t *>(
        wgpuBufferGetConstMappedRange(slot.buffer, 0, uint64_t(slot.paddedRow) * slot.height));
    a.data.data.resize(row * slot.height);
    for (uint32_t y = 0; y < slot.height; y++) {
      memcpy(a.data.data.data() + y * row, mapped + size_t(y) * slot.paddedRow, row);
    }
    wgpuBufferUnmap(slot.buffer);
  } else {
    a.status = Status::error(StatusCode::Internal, string("a readback's mapping failed: ") + gpu::toString(message).c_str());
  }
  arrivals_.append(slot.ticket);
  arrived_.append(std::move(a));
  slot.state = SlotState::Free;
  slot.ticket = -1;
}

bool ReadbackRing::ready(int ticket)
{
  wgpuInstanceProcessEvents(device_.instance());
  for (const Arrived &a : arrived_) {
    if (a.data.ticket == ticket) {
      return true;
    }
  }
  return false;
}

Status ReadbackRing::take(int ticket, Readback *out, double seconds)
{
  for (Slot *s : slots_) {
    if (s->ticket == ticket && s->state == SlotState::Recorded) {
      return Status::error(StatusCode::InvalidArgument, "taking a readback that wasn't submitted");
    }
    if (s->ticket == ticket) {
      Status w = waitForSlot(*s, seconds);
      if (!w.ok()) {
        return w;
      }
    }
  }
  for (int i = 0; i < int(arrived_.size()); i++) {
    if (arrived_[i].data.ticket == ticket) {
      Status s = std::move(arrived_[i].status);
      *out = std::move(arrived_[i].data);
      arrived_.remove_at(i);
      return s;
    }
  }
  char buf[64];
  snprintf(buf, sizeof(buf), "no readback has ticket %d", ticket);
  return Status::error(StatusCode::NotFound, buf);
}

} // namespace forgedcc::gpu
