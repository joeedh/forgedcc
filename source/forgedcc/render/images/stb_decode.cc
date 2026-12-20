/* stb_image (third_party/stb), the only translation unit that includes it, compiled with warnings off
 * (CMakeLists.txt). Its allocations go through a counter, since a small PNG can unpack to gigabytes whatever its
 * header says. */
#include "forgedcc/render/images/stb_decode.h"

#include <cstdlib>
#include <cstring>

namespace {

/* Before each allocation: its size. 16 bytes keep the alignment malloc gives. */
constexpr size_t kHead = 16;

struct Counter {
  size_t held = 0;
  size_t peak = 0;
  size_t limit = 0;
};
thread_local Counter counter;

size_t sizeOf(void *p)
{
  size_t n;
  memcpy(&n, static_cast<char *>(p) - kHead, sizeof(n));
  return n;
}

void *countedMalloc(size_t n)
{
  if (n > counter.limit || counter.held > counter.limit - n) {
    return nullptr;
  }
  char *p = static_cast<char *>(malloc(n + kHead));
  if (p == nullptr) {
    return nullptr;
  }
  memcpy(p, &n, sizeof(n));
  counter.held += n;
  counter.peak = counter.held > counter.peak ? counter.held : counter.peak;
  return p + kHead;
}

void countedFree(void *p)
{
  if (p != nullptr) {
    counter.held -= sizeOf(p);
    free(static_cast<char *>(p) - kHead);
  }
}

void *countedRealloc(void *p, size_t n)
{
  void *made = countedMalloc(n);
  if (made != nullptr && p != nullptr) {
    const size_t old = sizeOf(p);
    memcpy(made, p, old < n ? old : n);
    countedFree(p);
  }
  return made;
}

} // namespace

#define STBI_MALLOC(n) countedMalloc(n)
#define STBI_REALLOC(p, n) countedRealloc(p, n)
#define STBI_FREE(p) countedFree(p)
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_NO_STDIO
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"

namespace forgedcc::render::images::stb {

namespace {

/* What reading a header may take: JPEG keeps its decoder state on the heap. */
constexpr size_t kHeaderBytes = size_t(1) << 20;

const char *reason()
{
  const char *why = stbi_failure_reason();
  return why == nullptr ? "the file is damaged" : why;
}

} // namespace

bool readInfo(const uint8_t *data, size_t size, Info *info, const char **why)
{
  counter = Counter();
  counter.limit = kHeaderBytes;
  int w = 0, h = 0, channels = 0;
  if (stbi_info_from_memory(data, int(size), &w, &h, &channels) == 0 || w <= 0 || h <= 0) {
    *why = reason();
    return false;
  }
  info->width = uint32_t(w);
  info->height = uint32_t(h);
  info->sixteenBit = stbi_is_16_bit_from_memory(data, int(size)) != 0;
  return true;
}

void *decode(const uint8_t *data, size_t size, bool sixteenBit, size_t maxBytes, const char **why)
{
  counter = Counter();
  counter.limit = maxBytes;
  int w = 0, h = 0, channels = 0;
  void *pixels = sixteenBit ? static_cast<void *>(stbi_load_16_from_memory(data, int(size), &w, &h, &channels, 4))
                            : static_cast<void *>(stbi_load_from_memory(data, int(size), &w, &h, &channels, 4));
  if (pixels == nullptr) {
    *why = reason();
  }
  return pixels;
}

void release(void *pixels)
{
  countedFree(pixels);
}

size_t lastPeak()
{
  return counter.peak;
}

} // namespace forgedcc::render::images::stb
