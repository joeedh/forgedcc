#pragma once

/** \file
 * Work in small chunks on a given number of threads (stage 0 of the bounced light plan). A chunk depends only on the
 * count and the chunk's size, never on the threads, so what a chunk writes is the same however many there are.
 */

#include "litestl/util/index_range.h"
#include "litestl/util/task.h"

#include <algorithm>
#include <atomic>

namespace forgedcc::render::gather {

/** Calls @p fn(first, last) for each chunk of [0, @p count), on @p threads threads of litestl's pool (the calling one
 * is among them; at most 12). Each takes the next chunk when it is done with one. */
template <class Fn> void inChunks(int count, int chunk, int threads, Fn fn)
{
  const int chunks = (count + chunk - 1) / chunk;
  std::atomic<int> next{0};
  const auto work = [&] {
    for (int k = next.fetch_add(1); k < chunks; k = next.fetch_add(1)) {
      fn(k * chunk, (std::min)(count, (k + 1) * chunk));
    }
  };
  if (threads <= 1 || chunks <= 1) {
    work();
    return;
  }
  litestl::task::ScopedBandCount bands(threads);
  litestl::task::parallel_for(litestl::util::IndexRange(0, threads), [&](litestl::util::IndexRange) { work(); }, 1);
}

} // namespace forgedcc::render::gather
