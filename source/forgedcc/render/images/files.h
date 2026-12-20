#pragma once

/** \file
 * Image files read from disk and kept for the process (C4b, docs/plans/2026-12-20-c4b-image-textures.md §3).
 */

#include "forgedcc/render/images/decode.h"

#include "litestl/util/string.h"

#include <memory>

namespace forgedcc::render::images {

/** The largest image file that is read. */
inline constexpr uint64_t kMaxFileBytes = uint64_t(256) << 20;

/**
 * @p path as one full path, so that two spellings of a file are one: a relative path starts at @p folder, and is
 * refused when that is empty. Paths on a server (`\\server\...`) and devices are refused, whether they come from @p path
 * or @p folder: a document shouldn't make the machine contact a server it names. UTF-8.
 */
coredcc::Result<litestl::util::string> fullPath(const char *path, const char *folder);

/** An image as the process has it. */
struct LoadedImage {
  /** Never used again: a file read anew has another. */
  uint64_t generation = 0;
  DecodedImage image;
};

/**
 * The process's images, by full path and color space.
 *
 * A call to render looks at each file once, at its first load() after beginCall(), so the pictures of one call agree.
 * Later calls read a file again when its size or time changed. A file that can't be read gives its error, and is tried
 * again in the next call.
 */
class ImageFiles {
public:
  void beginCall()
  {
    call_++;
  }
  /** The image of a file. The pointer is good until the next beginCall(). */
  coredcc::Result<const LoadedImage *> load(const char *path, const char *folder, ColorSpace space,
                                            const DecodeLimits &limits = DecodeLimits());
  /** Files read and decoded since the start, for tests and counts. */
  uint64_t filesRead() const
  {
    return filesRead_;
  }

private:
  struct Stamp {
    uint64_t size = 0;
    uint64_t time = 0;
  };
  struct Entry {
    litestl::util::string key;
    ColorSpace space = ColorSpace::Srgb;
    Stamp stamp;
    uint64_t lookedAt = 0;
    coredcc::Status error;
    std::unique_ptr<LoadedImage> loaded;
  };

  void read(Entry &e, const litestl::util::string &path, const DecodeLimits &limits);

  litestl::util::Vector<std::unique_ptr<Entry>> entries_;
  uint64_t call_ = 1;
  uint64_t filesRead_ = 0;
  uint64_t nextGeneration_ = 1;
};

} // namespace forgedcc::render::images
