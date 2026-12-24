#include "forgedcc/render/pages/page_plan.h"

namespace forgedcc::render {

using coredcc::Status;
using coredcc::StatusCode;

void PagePlan::begin()
{
  made_.clear();
  released_.clear();
  sync_++;
}

void PagePlan::clear()
{
  pages_.clear();
  slots_.clear();
  freeSlots_.clear();
  waiting_.clear();
  made_.clear();
  released_.clear();
}

void PagePlan::freeRange(Slot &s)
{
  if (s.range.page >= 0) {
    pages_[s.range.page].ranges.free(s.range.first, s.range.capacity);
  }
  s.range = PageRange();
  s.placedIn = 0;
}

Status PagePlan::want(PageKind kind, uint32_t count, RangeId *id)
{
  if (count > kPageRules[int(kind)].limit) {
    return Status::error(StatusCode::InvalidArgument, "a mesh has more vertices or indices than a GPU buffer holds");
  }
  if (*id == 0) {
    if (count == 0) {
      return Status();
    }
    if (freeSlots_.size() > 0) {
      *id = freeSlots_.pop_back();
    }
    else {
      slots_.append(Slot());
      *id = RangeId(slots_.size());
    }
    slots_[int(*id) - 1] = Slot();
    slots_[int(*id) - 1].kind = kind;
  }
  Slot &s = slots_[int(*id) - 1];
  if (!s.waiting && count <= s.range.capacity) {
    return Status();
  }
  s.wanted = count;
  if (!s.waiting) {
    freeRange(s);
    s.waiting = true;
    waiting_.append(*id);
  }
  return Status();
}

void PagePlan::release(RangeId *id)
{
  if (*id == 0) {
    return;
  }
  Slot &s = slots_[int(*id) - 1];
  freeRange(s);
  /* Its entry in waiting_ stays: place() skips it, or serves the range that has the number by then. */
  s.waiting = false;
  freeSlots_.append(*id);
  *id = 0;
}

int PagePlan::makePage(PageKind kind, uint32_t size, bool own)
{
  int at = 0;
  while (at < int(pages_.size()) && pages_[at].size > 0) {
    at++;
  }
  if (at == int(pages_.size())) {
    pages_.append(Page());
  }
  pages_[at] = {kind, size, own, RangeAllocator(size)};
  made_.append(at);
  return at;
}

uint32_t PagePlan::nextSize(PageKind kind, uint32_t count) const
{
  const PageRules &rules = kPageRules[int(kind)];
  uint32_t size = rules.smallest;
  for (const Page &p : pages_) {
    if (p.kind == kind && !p.own && p.size * 2 > size) {
      size = p.size * 2;
    }
  }
  size = size > rules.largest ? rules.largest : size;
  while (size < count) {
    size *= 2;
  }
  return size;
}

void PagePlan::place()
{
  for (RangeId id : waiting_) {
    Slot &s = slots_[int(id) - 1];
    if (!s.waiting) {
      continue;
    }
    s.waiting = false;
    if (s.wanted == 0) {
      continue;
    }
    const PageRules &rules = kPageRules[int(s.kind)];
    PageRange got;
    if (s.wanted > rules.sharedMost()) {
      const uint32_t roomy = s.wanted + s.wanted / 4;
      got.capacity = roomy < rules.limit ? roomy : rules.limit;
      got.page = makePage(s.kind, got.capacity, true);
      got.first = pages_[got.page].ranges.allocate(got.capacity);
    }
    else {
      got.capacity = s.wanted;
      got.first = RangeAllocator::kNone;
      for (int i = 0; i < int(pages_.size()) && got.first == RangeAllocator::kNone; i++) {
        Page &p = pages_[i];
        if (p.size > 0 && p.kind == s.kind && !p.own) {
          got.page = i;
          got.first = p.ranges.allocate(s.wanted);
        }
      }
      if (got.first == RangeAllocator::kNone) {
        got.page = makePage(s.kind, nextSize(s.kind, s.wanted), false);
        got.first = pages_[got.page].ranges.allocate(s.wanted);
      }
    }
    s.range = got;
    s.placedIn = sync_;
  }
  waiting_.clear();
}

void PagePlan::end()
{
  int kept[kPageKinds] = {-1, -1};
  for (int i = 0; i < int(pages_.size()); i++) {
    const Page &p = pages_[i];
    int &k = kept[int(p.kind)];
    if (p.size > 0 && !p.own && p.ranges.empty() && (k < 0 || p.size > pages_[k].size)) {
      k = i;
    }
  }
  for (int i = 0; i < int(pages_.size()); i++) {
    if (pages_[i].size > 0 && pages_[i].ranges.empty() && i != kept[int(pages_[i].kind)]) {
      pages_[i] = Page();
      released_.append(i);
    }
  }
}

} // namespace forgedcc::render
