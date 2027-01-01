#pragma once

/** \file
 * Which page each mesh's ranges are in, and when pages are made and released
 * (docs/plans/2026-12-24-mesh-gpu-packing.md, "Pages"). It knows sizes and no buffers, so its rules are tested without a
 * GPU (tests/render/test_mesh_pages.cc). Its owner keeps a buffer, or a set of parallel ones, for each page.
 *
 * - **Two kinds of page:** a vertex page's elements are vertices, an index page's are 32-bit indices. A mesh has a
 *   vertex range, an index range and, once a mirrored object draws it, a second index range for its turned indices.
 * - **Shared pages:** a new one has twice the elements of the largest shared page of its kind, within kPageRules; a range
 *   that wouldn't fit gets the next power of two that holds it. A range has the size that was asked for.
 * - **Large ranges,** over 1/8 of the largest size a shared page can have, get a page of their own with a quarter more
 *   room, up to what a buffer may hold. The range has all of the page, so the mesh can grow into the rest.
 * - **A sync** frees first, then hands out, and releases pages only at its end:
 *   1. begin().
 *   2. release() for the ranges of meshes that are gone, and want() for every range a mesh needs now.
 *   3. place() hands out the ranges that are new or were outgrown. Then the buffers of the pages in made() can be made, and
 *      moved() says which ranges must be written whole.
 *   4. Steps 2 and 3 may be repeated in the same sync, for ranges that are only found to be needed later.
 *   5. end() releases empty pages, except the largest shared one of each kind. Then the buffers of the pages in released()
 *      can go.
 * - **After a failure** between begin() and end(), clear() it and start over.
 */

#include "forgedcc/render/pages/ranges.h"

#include "coredcc/base/status.h"
#include "litestl/util/vector.h"

#include <cstdint>

namespace forgedcc::render {

enum class PageKind : int32_t { Vertex, Index };
constexpr int kPageKinds = 2;

/** The sizes of a kind of page, in elements. */
struct PageRules {
  /** The smallest and the largest shared page, powers of two. */
  uint32_t smallest = 0;
  uint32_t largest = 0;
  /** The most a page of any sort may have: a buffer of 256 MiB, WebGPU's default maxBufferSize. */
  uint32_t limit = 0;

  /** A range over this many elements has a page of its own. */
  constexpr uint32_t sharedMost() const
  {
    return largest / 8;
  }
};

/** By PageKind. A vertex page's longest elements are its positions and normals, 12 bytes each. */
constexpr PageRules kPageRules[kPageKinds] = {
    {16u << 10, 1u << 20, (256u << 20) / 12},
    {64u << 10, 4u << 20, (256u << 20) / 4},
};

/** Names a range of a PagePlan; 0 names none. The number of a released range is used again. */
using RangeId = uint32_t;

/** Where a range is. */
struct PageRange {
  /** Its page's number; -1 before place(). */
  int page = -1;
  uint32_t first = 0;
  /** The elements it has room for: at least as many as were asked for. */
  uint32_t capacity = 0;
};

class PagePlan {
public:
  struct Page {
    PageKind kind = PageKind::Vertex;
    /** In elements; 0 for a number that no page has now. */
    uint32_t size = 0;
    /** Made for one large range. */
    bool own = false;
    RangeAllocator ranges;
  };

  /** Starts a sync: made(), released() and moved() start again from nothing. */
  void begin();
  /**
   * Asks for a range of @p kind with room for @p count elements. @p id is 0 for a new range and is set to its name. If the
   * current range already holds @p count elements, it does not move. Otherwise it is freed now, and place() finds a
   * new one for it. A new range of 0 elements isn't made, and @p id stays 0. A count over the kind's limit returns an
   * error and changes nothing. A range keeps its kind.
   */
  coredcc::Status want(PageKind kind, uint32_t count, RangeId *id);
  /** Frees a range and sets @p id to 0; nothing for 0. */
  void release(RangeId *id);
  /** Hands out every range asked for since the last call, in the order of the calls to want(). */
  void place();
  /** Ends a sync: releases empty pages, except the largest shared one of each kind. */
  void end();
  /** Forgets every range and page, without listing them in released(). */
  void clear();

  /** Where a range is; valid until the next want(). */
  const PageRange &range(RangeId id) const
  {
    return slots_[int(id) - 1].range;
  }
  /** Whether this sync handed the range out: what it held before is lost, even if it starts at the same element. */
  bool moved(RangeId id) const
  {
    return slots_[int(id) - 1].placedIn == sync_;
  }
  /** The pages by number. A released page's number is used again, in a later sync at the earliest. */
  const litestl::util::Vector<Page> &pages() const
  {
    return pages_;
  }
  /** The numbers of the pages this sync made so far, and of those its end() released. */
  const litestl::util::Vector<int> &made() const
  {
    return made_;
  }
  const litestl::util::Vector<int> &released() const
  {
    return released_;
  }

private:
  struct Slot {
    PageKind kind = PageKind::Vertex;
    PageRange range;
    /* What place() has to find room for, while it waits. */
    uint32_t wanted = 0;
    bool waiting = false;
    /* The sync that handed the range out; 0 for none. */
    uint64_t placedIn = 0;
  };

  void freeRange(Slot &s);
  int makePage(PageKind kind, uint32_t size, bool own);
  /* The size of the next shared page, for a range of count elements. */
  uint32_t nextSize(PageKind kind, uint32_t count) const;

  uint64_t sync_ = 1;
  litestl::util::Vector<Page> pages_;
  litestl::util::Vector<Slot> slots_;
  litestl::util::Vector<RangeId> freeSlots_;
  litestl::util::Vector<RangeId> waiting_;
  litestl::util::Vector<int> made_;
  litestl::util::Vector<int> released_;
};

} // namespace forgedcc::render
