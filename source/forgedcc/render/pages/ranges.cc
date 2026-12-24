#include "forgedcc/render/pages/ranges.h"

namespace forgedcc::render {

RangeAllocator::RangeAllocator(uint32_t size) : size_(size), freeCount_(size)
{
  if (size > 0) {
    free_.append({0, size});
  }
}

uint32_t RangeAllocator::allocate(uint32_t count)
{
  if (count == 0 || count > freeCount_) {
    return kNone;
  }
  for (int i = 0; i < int(free_.size()); i++) {
    Range &f = free_[i];
    if (f.count < count) {
      continue;
    }
    const uint32_t first = f.first;
    f.first += count;
    f.count -= count;
    if (f.count == 0) {
      free_.remove_at(i);
    }
    freeCount_ -= count;
    return first;
  }
  return kNone;
}

bool RangeAllocator::free(uint32_t first, uint32_t count)
{
  if (first > size_ || count > size_ - first) {
    return false;
  }
  if (count == 0) {
    return true;
  }
  /* The first free range that starts after this one's start. */
  int low = 0, high = int(free_.size());
  while (low < high) {
    const int middle = (low + high) / 2;
    if (free_[middle].first > first) {
      high = middle;
    }
    else {
      low = middle + 1;
    }
  }
  const int next = low, before = low - 1;
  const uint32_t end = first + count;
  const bool hasNext = next < int(free_.size());
  if ((before >= 0 && free_[before].first + free_[before].count > first) || (hasNext && free_[next].first < end)) {
    return false;
  }
  freeCount_ += count;
  const bool joinsBefore = before >= 0 && free_[before].first + free_[before].count == first;
  const bool joinsNext = hasNext && free_[next].first == end;
  if (joinsBefore) {
    free_[before].count += count;
    if (joinsNext) {
      free_[before].count += free_[next].count;
      free_.remove_at(next);
    }
  }
  else if (joinsNext) {
    free_[next].first = first;
    free_[next].count += count;
  }
  else {
    free_.append(Range());
    for (int i = int(free_.size()) - 1; i > next; i--) {
      free_[i] = free_[i - 1];
    }
    free_[next] = {first, count};
  }
  return true;
}

} // namespace forgedcc::render
