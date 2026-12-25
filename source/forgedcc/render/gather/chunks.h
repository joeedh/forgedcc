#pragma once

/** \file
 * Work in small chunks on a given number of threads. A chunk depends only on the count and the chunk's size, never on
 * the threads, so what a chunk writes is the same however many there are.
 */

#include "litestl/util/task.h"

#include <algorithm>

namespace forgedcc::render::gather {

/** Calls @p fn(first, last) for each chunk of [0, @p count), on @p threads threads of litestl's pool (the calling one
 * is among them; at most 12). Each takes the next chunk when it is done with one. */
template <class Fn> void inChunks(int count, int chunk, int threads, Fn fn)
{
  litestl::task::parallel_for_dynamic((count + chunk - 1) / chunk, threads < 1 ? 1 : threads, [&](int, int k) {
    fn(k * chunk, (std::min)(count, (k + 1) * chunk));
  });
}

} // namespace forgedcc::render::gather
