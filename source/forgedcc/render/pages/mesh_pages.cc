#include "forgedcc/render/pages/mesh_pages.h"

#include <cstring>

namespace forgedcc::render {

using coredcc::Status;
using litestl::util::Vector;

namespace {

struct StreamKind {
  const char *label;
  uint32_t bytes;
};

/* A stream's label and the bytes of one element. */
StreamKind streamKind(PageKind kind, int stream)
{
  if (kind == PageKind::Index) {
    return {"mesh page indices", 4};
  }
  switch (stream) {
    case kPositionStream: return {"mesh page positions", 12};
    case kNormalStream: return {"mesh page normals", 12};
    case kFaceStream: return {"mesh page faces", 4};
    default: return {"mesh page UVs", 8};
  }
}

} // namespace

MeshPages::~MeshPages()
{
  clear();
}

void MeshPages::begin()
{
  buffersCreated_ = 0;
  plan_.begin();
}

Status MeshPages::want(PageKind kind, uint32_t count, RangeId *id)
{
  const PageRange before = *id != 0 ? plan_.range(*id) : PageRange();
  Status s = plan_.want(kind, count, id);
  if (testing.fillFreed && before.page >= 0 && plan_.range(*id).page < 0) {
    fill(kind, before);
  }
  return s;
}

void MeshPages::release(RangeId *id)
{
  if (testing.fillFreed && *id != 0 && plan_.range(*id).page >= 0) {
    const PageRange range = plan_.range(*id);
    fill(plan_.pages()[range.page].kind, range);
  }
  plan_.release(id);
}

void MeshPages::place()
{
  /* made() has all of this sync's pages: those of an earlier place() have their streams already. */
  plan_.place();
  while (pages_.size() < plan_.pages().size()) {
    pages_.append(Page());
  }
  for (int at : plan_.made()) {
    if (pages_[at].streams.size() > 0) {
      continue;
    }
    if (plan_.pages()[at].kind == PageKind::Index) {
      makeStream(at, kIndexStream);
      continue;
    }
    makeStream(at, kPositionStream);
    makeStream(at, kNormalStream);
  }
}

void MeshPages::makeStream(int page, int stream)
{
  const PagePlan::Page &planned = plan_.pages()[page];
  const StreamKind kind = streamKind(planned.kind, stream);
  Page &p = pages_[page];
  while (int(p.streams.size()) <= stream) {
    p.streams.append(Stream());
  }
  WGPUBufferDescriptor d = WGPU_BUFFER_DESCRIPTOR_INIT;
  d.label = {kind.label, WGPU_STRLEN};
  d.size = uint64_t(planned.size) * kind.bytes;
  d.usage = WGPUBufferUsage((planned.kind == PageKind::Index ? WGPUBufferUsage_Index : WGPUBufferUsage_Vertex) |
                            WGPUBufferUsage_CopyDst);
  if (testing.failNextBuffer) {
    /* Mapping for writing goes only with copying from. */
    d.usage = WGPUBufferUsage(d.usage | WGPUBufferUsage_MapWrite);
    testing.failNextBuffer = false;
  }
  p.streams[stream].buffer = wgpuDeviceCreateBuffer(device_.device(), &d);
  buffersCreated_++;
}

void MeshPages::send(Stream &s)
{
  if (s.waiting.size() > 0) {
    wgpuQueueWriteBuffer(device_.queue(), s.buffer, s.at, s.waiting.data(), s.waiting.size());
    s.waiting.clear();
  }
}

void MeshPages::put(Stream &s, uint64_t at, const uint8_t *data, uint64_t bytes)
{
  if (s.waiting.size() > 0 && s.at + s.waiting.size() != at) {
    send(s);
  }
  while (bytes > 0) {
    const uint64_t have = s.waiting.size();
    if (have == 0 && bytes >= kUploadPiece) {
      /* A whole piece needn't wait. */
      wgpuQueueWriteBuffer(device_.queue(), s.buffer, at, data, kUploadPiece);
      at += kUploadPiece;
      data += kUploadPiece;
      bytes -= kUploadPiece;
      continue;
    }
    if (have == 0) {
      s.at = at;
    }
    const uint64_t n = bytes < kUploadPiece - have ? bytes : kUploadPiece - have;
    s.waiting.resize<false>(size_t(have + n));
    memcpy(s.waiting.data() + have, data, size_t(n));
    at += n;
    data += n;
    bytes -= n;
    if (have + n == kUploadPiece) {
      send(s);
    }
  }
}

uint64_t MeshPages::write(RangeId id, int stream, uint32_t first, uint32_t count, const void *data)
{
  if (count == 0) {
    return 0;
  }
  const PageRange &r = plan_.range(id);
  if (buffer(r.page, stream) == nullptr) {
    makeStream(r.page, stream);
  }
  const uint64_t size = streamKind(plan_.pages()[r.page].kind, stream).bytes;
  put(pages_[r.page].streams[stream], uint64_t(r.first + first) * size, static_cast<const uint8_t *>(data),
      uint64_t(count) * size);
  return uint64_t(count) * size;
}

void MeshPages::end()
{
  for (Page &p : pages_) {
    for (Stream &s : p.streams) {
      send(s);
      s.waiting.clear_and_contract();
    }
  }
  plan_.end();
  for (int at : plan_.released()) {
    drop(pages_[at]);
  }
}

void MeshPages::drop(Page &p)
{
  for (Stream &s : p.streams) {
    if (s.buffer != nullptr) {
      wgpuBufferDestroy(s.buffer);
      wgpuBufferRelease(s.buffer);
    }
  }
  p.streams.clear();
}

void MeshPages::clear()
{
  for (Page &p : pages_) {
    drop(p);
  }
  pages_.clear();
  plan_.clear();
}

void MeshPages::fill(PageKind kind, const PageRange &range)
{
  /* Positions about as large as a scene, and indices that a small mesh has. */
  uint32_t random = range.first * 2654435761u + 1;
  Vector<uint8_t> bytes;
  Page &p = pages_[range.page];
  for (int k = 0; k < int(p.streams.size()); k++) {
    if (p.streams[k].buffer == nullptr) {
      continue;
    }
    const uint32_t size = streamKind(kind, k).bytes;
    bytes.resize<false>(size_t(range.capacity) * size);
    for (size_t i = 0; i < bytes.size(); i += 4) {
      random = random * 1664525u + 1013904223u;
      const uint32_t index = (random >> 16) % 24;
      const float number = float(random >> 16) / 65536.0f * 6.0f - 3.0f;
      memcpy(bytes.data() + i, kind == PageKind::Index ? static_cast<const void *>(&index) : &number, 4);
    }
    put(p.streams[k], uint64_t(range.first) * size, bytes.data(), bytes.size());
  }
}

} // namespace forgedcc::render
