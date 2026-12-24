#pragma once

/** \file
 * The buffers of the pages that a PagePlan decides on (docs/plans/2026-12-24-mesh-gpu-packing.md, "Pages"). The render
 * cache (render/cache.h) owns one and keeps each mesh as ranges in it.
 *
 * - **A vertex page** has parallel streams, one element a vertex: positions and normals, made with the page, and face numbers
 *   and UV sets, made when they are first written. A range is the same elements in each of them, since a draw
 *   has one `baseVertex`.
 * - **An index page** is one stream of 32-bit indices, which count from the first vertex of their mesh's range.
 * - **Writes wait** in memory while the next one goes on where the last one stopped, one run for each buffer. A run is sent
 *   when it reaches kUploadPiece, when a write starts elsewhere, and by end(). So a buffer gets its writes in the
 *   order they were made, and a range that was freed can be written again in the same sync.
 * - **A sync** follows the plan's (page_plan.h): begin(), then release() and want(), place(), write(), and end(). Nothing may
 *   be drawn between begin() and end().
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/render/pages/page_plan.h"

#include "litestl/util/vector.h"

namespace forgedcc::render {

/** A page's streams, by number. The UV sets of a vertex page are kUvStream, kUvStream + 1 and on. */
constexpr int kPositionStream = 0;
constexpr int kNormalStream = 1;
constexpr int kFaceStream = 2;
constexpr int kUvStream = 3;
/** An index page has only this one. */
constexpr int kIndexStream = 0;

/** The most that one write to a buffer sends, in bytes. */
constexpr uint64_t kUploadPiece = 4u << 20;

class MeshPages {
public:
  explicit MeshPages(gpu::Device &device) : device_(device) {}
  ~MeshPages();
  MeshPages(const MeshPages &) = delete;
  MeshPages &operator=(const MeshPages &) = delete;

  void begin();
  /** PagePlan::want and PagePlan::release. */
  coredcc::Status want(PageKind kind, uint32_t count, RangeId *id);
  void release(RangeId *id);
  /** PagePlan::place, and makes the buffers of the pages it made. */
  void place();
  /**
   * Writes @p count elements from @p data to stream @p stream, from element @p first of the range on. It makes the
   * stream if its page hasn't got it yet. Returns the bytes.
   */
  uint64_t write(RangeId id, int stream, uint32_t first, uint32_t count, const void *data);
  /** Sends what waits, and drops the buffers of the pages that the plan released. */
  void end();
  /** Drops every page and range, and what waits. Works at any point, also after a sync that failed. */
  void clear();

  /** PagePlan::range and PagePlan::moved. */
  const PageRange &range(RangeId id) const
  {
    return plan_.range(id);
  }
  bool moved(RangeId id) const
  {
    return plan_.moved(id);
  }
  /** A stream's buffer; null for one that nothing was written to yet. */
  WGPUBuffer buffer(int page, int stream) const
  {
    const Page &p = pages_[page];
    return stream >= 0 && stream < int(p.streams.size()) ? p.streams[stream].buffer : nullptr;
  }
  /** Which pages there are, and how full. */
  const PagePlan &plan() const
  {
    return plan_;
  }
  /** The buffers made since begin(). */
  uint32_t buffersCreated() const
  {
    return buffersCreated_;
  }

  /** For tests (tests/render/test_pages.cc). */
  struct Testing {
    /** Fills each range with numbers that draw something wrong when it is freed, so a draw that still uses it shows. */
    bool fillFreed = false;
    /** Makes the next buffer with a usage that WebGPU refuses, once: the frame fails as when memory runs out. */
    bool failNextBuffer = false;
  } testing;

private:
  struct Stream {
    WGPUBuffer buffer = nullptr;
    /* What waits, and the byte of the buffer it starts at. */
    litestl::util::Vector<uint8_t> waiting;
    uint64_t at = 0;
  };
  /* By the plan's numbers; no streams for a number that no page has now. */
  struct Page {
    litestl::util::Vector<Stream> streams;
  };

  void makeStream(int page, int stream);
  void drop(Page &p);
  void send(Stream &s);
  void put(Stream &s, uint64_t at, const uint8_t *data, uint64_t bytes);
  /* What is left in a range that was freed: Testing::fillFreed. */
  void fill(PageKind kind, const PageRange &range);

  gpu::Device &device_;
  PagePlan plan_;
  litestl::util::Vector<Page> pages_;
  uint32_t buffersCreated_ = 0;
};

} // namespace forgedcc::render
