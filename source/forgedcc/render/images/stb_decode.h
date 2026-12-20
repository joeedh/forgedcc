#pragma once

/** \file
 * The vendored stb_image behind a small interface (third_party/stb/README.md): PNG, JPEG and BMP from memory, with a
 * limit on what it may allocate. Only images/decode.cc calls it.
 */

#include <cstddef>
#include <cstdint>

namespace forgedcc::render::images::stb {

struct Info {
  uint32_t width = 0;
  uint32_t height = 0;
  bool sixteenBit = false;
};

/** Reads the header only. False, with @p why, for a file that isn't one of the three formats. */
bool readInfo(const uint8_t *data, size_t size, Info *info, const char **why);

/**
 * Decodes to 4 channels, rows from the top, 8 or 16 bits each as @p sixteenBit says; null, with @p why, on failure.
 * The decoder may hold at most @p maxBytes at once, beyond which it fails. Free the result with release().
 */
void *decode(const uint8_t *data, size_t size, bool sixteenBit, size_t maxBytes, const char **why);
void release(void *pixels);

/** The most that the last decode() on this thread held at once, for tests. */
size_t lastPeak();

} // namespace forgedcc::render::images::stb
