#pragma once

/** \file
 * Results kept on disk between processes: values by key, a file each (docs/plans/2026-12-23-renderer-startup.md).
 *
 * What goes in: compiled programs (gpu/shader_compiler.cc), Dawn's blobs (gpu/device.cc) and an environment's
 * prefiltered cube (render/ibl.cc). The store knows nothing about any of them.
 *
 * - **A key names everything its value depends on,** the code that makes it too: checkouts and builds share one folder.
 * - **It never fails.** A file that is missing, damaged or can't be read is a miss; a value that can't be written isn't
 *   kept. A load compares the whole key and checks the file's hash.
 * - **A file is written under a temporary name and renamed,** so other processes see all of it or none.
 * - **It stays under a size:** the files used longest ago go when it is opened, and again after every so many bytes stored.
 * - Any thread may call it: Dawn stores from its worker threads.
 */

#include "litestl/io/bytes.h"
#include "litestl/util/hash128.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace forgedcc::gpu {

struct EmbeddedFiles;

/** What a key is for; part of the key. */
enum class CacheKind : uint32_t { Program = 1, Dawn = 2, PrefilteredCube = 3 };

struct DiskCacheLimits {
  /** Above this many bytes, files go until keepBytes are left. */
  uint64_t maxBytes = 256ull << 20;
  uint64_t keepBytes = 192ull << 20;
  /** Looked at again after this many bytes stored by this process. */
  uint64_t checkEvery = 32ull << 20;
};

class DiskCache {
public:
  /** Uses @p folder (UTF-8), made if it isn't there, and trims it. */
  explicit DiskCache(const char *folder, const DiskCacheLimits &limits = {});
  DiskCache(const DiskCache &) = delete;
  DiskCache &operator=(const DiskCache &) = delete;

  /**
   * The size of the value stored under the key, 0 if there is none. The value is copied to @p out when it isn't null
   * and @p capacity is enough. (This is how Dawn asks: once for the size, once for the bytes.)
   */
  size_t load(CacheKind kind, const void *key, size_t keySize, void *out, size_t capacity);
  /** The same into @p out; false if there is none. */
  bool load(CacheKind kind, const litestl::io::ByteWriter &key, std::vector<uint8_t> *out);
  /** Keeps a value that isn't empty. */
  void store(CacheKind kind, const void *key, size_t keySize, const void *value, size_t size);

  /** Deletes temporary files older than a day, and the files used longest ago when all are over the limit. */
  void trim();

  /** Values found by this process (Dawn's count twice), and values stored. For tests. */
  uint64_t hits() const
  {
    return hits_;
  }
  uint64_t stores() const
  {
    return stores_;
  }

private:
  std::wstring pathOf(CacheKind kind, const void *key, size_t keySize) const;

  std::wstring folder_;
  DiskCacheLimits limits_;
  std::mutex trimming_;
  std::atomic<uint64_t> hits_ = 0, stores_ = 0, storedBytes_ = 0;
  std::atomic<uint32_t> temporaries_ = 0;
};

/**
 * The process's cache, made at the first call and never destroyed: in the folder that `FORGEDCC_RENDER_CACHE` names, or
 * `%LOCALAPPDATA%\forgedcc\render-cache`. Null when the variable is `off`, or when there is no such folder to name.
 */
DiskCache *processDiskCache();

/** A hash of the names and contents of embedded files. */
litestl::hash::Hash128 hashOf(const EmbeddedFiles &files);

/** A hash of tools/gpu-deps.json as this build saw it: the pinned Dawn, DXC and Slang. */
const litestl::hash::Hash128 &gpuPinsHash();

} // namespace forgedcc::gpu
