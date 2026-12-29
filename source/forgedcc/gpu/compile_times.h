#pragma once

/** \file
 * How long shaders take across many processes, for S3's report (tools/s3.mjs; docs/building.md, "Test programs and their
 * time"). Off unless `FORGEDCC_COMPILE_TIMES` names a folder that exists. Then each process that compiles or loads a
 * shader has a file there: its working folder, then a line `<part> <milliseconds>` for each call
 * of at least half a millisecond.
 *
 * A time is how long the calling thread was kept, and it has what came from the disk cache too. What the adapter's driver
 * compiles at the first draw (WARP does) isn't in it.
 */

#include <chrono>

namespace forgedcc::gpu {

/** Adds the time from its making to its end to @p part, a word: `slang`, `module`, `pipeline` or `environment`. */
class CompileTimer {
public:
  explicit CompileTimer(const char *part) : part_(part), start_(std::chrono::steady_clock::now()) {}
  ~CompileTimer();
  CompileTimer(const CompileTimer &) = delete;
  CompileTimer &operator=(const CompileTimer &) = delete;

private:
  const char *part_;
  std::chrono::steady_clock::time_point start_;
};

} // namespace forgedcc::gpu
