/* PNG and Radiance `.hdr` through the vendored stb_image_write (third_party/stb), the only translation unit
 * that includes it. It is compiled with warnings off (CMakeLists.txt), and with STBIW_WINDOWS_UTF8 so UTF-8 paths
 * open. */
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBIW_WINDOWS_UTF8
#include "stb/stb_image_write.h"

#include "forgedcc/render/output/files.h"

namespace forgedcc::render::output {

coredcc::Status writePng(const char *path, uint32_t width, uint32_t height, int channels, const uint8_t *pixels)
{
  if (width == 0 || height == 0 || (channels < 1 || channels > 4)) {
    return coredcc::Status::error(coredcc::StatusCode::InvalidArgument, "a PNG needs a size and 1 to 4 channels");
  }
  if (stbi_write_png(path, int(width), int(height), channels, pixels, int(width) * channels) == 0) {
    return coredcc::Status::error(coredcc::StatusCode::Internal,
                                  (litestl::util::string("can't write the PNG ") + path).c_str());
  }
  return coredcc::Status();
}

coredcc::Status writeHdrPixels(const char *path, uint32_t width, uint32_t height, const float *rgb)
{
  if (width == 0 || height == 0) {
    return coredcc::Status::error(coredcc::StatusCode::InvalidArgument, "an .hdr file needs a size");
  }
  if (stbi_write_hdr(path, int(width), int(height), 3, rgb) == 0) {
    return coredcc::Status::error(coredcc::StatusCode::Internal,
                                  (litestl::util::string("can't write the .hdr file ") + path).c_str());
  }
  return coredcc::Status();
}

} // namespace forgedcc::render::output
