#pragma once

/** \file
 * A flat hash table that numbers keys in the order they first come (the cut view's points, edges and triangles).
 * A key is N whole 64-bit numbers. It has no removal and one array of slots, which is why it is faster here than a
 * general map.
 */

#include "litestl/util/vector.h"

#include <bit>
#include <cstdint>

namespace forgedcc::render::cut {

inline constexpr uint32_t kNoIndex = 0xffffffffu;

template <int N> class KeyTable {
public:
  struct Key {
    uint64_t word[N];
    bool operator==(const Key &) const = default;
  };

  /** Room for about @p expected keys, so that it doesn't grow on the way. */
  explicit KeyTable(size_t expected = 8)
  {
    keys_.ensure_capacity(expected);
    makeSlots(std::bit_ceil(expected * 2 + 16));
  }
  /** The number of @p key: an old one, or the count so far when it is new. */
  uint32_t add(const Key &key)
  {
    if ((keys_.size() + 1) * 2 > slots_.size()) {
      makeSlots(slots_.size() * 2);
    }
    uint32_t &slot = slots_.data()[find(key)];
    if (slot == kNoIndex) {
      slot = uint32_t(keys_.size());
      keys_.append(key);
    }
    return slot;
  }
  /** Its number, or kNoIndex. */
  uint32_t lookup(const Key &key) const
  {
    return slots_.data()[find(key)];
  }
  uint32_t size() const
  {
    return uint32_t(keys_.size());
  }
  const Key &key(uint32_t i) const
  {
    return keys_.data()[i];
  }

private:
  litestl::util::Vector<uint32_t> slots_;
  litestl::util::Vector<Key> keys_;

  size_t find(const Key &key) const
  {
    uint64_t h = 0;
    for (uint64_t w : key.word) {
      h = (h ^ w) * 0x9E3779B97F4A7C15ull;
      h ^= h >> 32;
    }
    const size_t mask = slots_.size() - 1;
    size_t at = size_t(h) & mask;
    while (slots_.data()[at] != kNoIndex && !(keys_.data()[slots_.data()[at]] == key)) {
      at = (at + 1) & mask;
    }
    return at;
  }
  void makeSlots(size_t count)
  {
    slots_.resize(count);
    for (uint32_t &s : slots_) {
      s = kNoIndex;
    }
    for (uint32_t i = 0; i < size(); i++) {
      slots_.data()[find(keys_.data()[i])] = i;
    }
  }
};

/** The key of an undirected edge between two numbered points. */
inline KeyTable<1>::Key edgeKey(uint32_t a, uint32_t b)
{
  return {{a < b ? uint64_t(a) << 32 | b : uint64_t(b) << 32 | a}};
}

} // namespace forgedcc::render::cut
