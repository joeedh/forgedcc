#include "forgedcc/render/lights/area_table.h"

#include "forgedcc/gpu/embedded_files.h"
#include "forgedcc/gpu/textures.h"
#include "forgedcc/render/pipeline/handles.h"

FORGEDCC_EMBEDDED_FILES(render_data)

namespace forgedcc::render {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;

Result<WGPUTexture> makeAreaTable(gpu::Device &device)
{
  const gpu::EmbeddedFile *file = embedded::render_data.find("ggx_area_64.bin");
  if (file == nullptr) {
    return Status::error(StatusCode::Internal, "the area lights' table isn't in the binary");
  }
  device.pushErrorScopes();
  gpu::TextureRegion region;
  region.texture = pipeline::makeTexture(device, "area table", kAreaTableSize, kAreaTableSize,
                                         WGPUTextureFormat_RGBA16Float,
                                         WGPUTextureUsage(WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst));
  Status s = uploadTexture(device, region, file->data, file->size);
  const Status made = device.popErrorScopes("the area lights' table");
  if (s.ok() && !made.ok()) {
    s = made;
  }
  if (!s.ok()) {
    pipeline::destroyTexture(region.texture);
    return s;
  }
  return region.texture;
}

} // namespace forgedcc::render
