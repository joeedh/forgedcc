#include "harness.h"

#include <cstdio>
#include <cstring>

using namespace forgedcc;
using namespace forgedcc::render;
using coredcc::Status;

namespace rtest {

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
}

bool checkOk(const Status &s, const char *what)
{
  if (!s.ok()) {
    printf("FAILED: %s: %s\n", what, s.message());
    failures++;
  }
  return s.ok();
}

bool readTexture(gpu::Device &dev, const gpu::TextureRegion &region, gpu::Readback *out)
{
  gpu::ReadbackRing ring(dev);
  WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(dev.device(), nullptr);
  coredcc::Result<int> ticket = ring.copy(enc, region);
  WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, nullptr);
  wgpuQueueSubmit(dev.queue(), 1, &cmd);
  wgpuCommandBufferRelease(cmd);
  wgpuCommandEncoderRelease(enc);
  ring.submitted();
  return checkOk(ticket.status(), "copying a texture") && checkOk(ring.take(ticket.value(), out), "reading a texture");
}

bool readLut(Renderer &r, reference::Lut *lut)
{
  gpu::TextureRegion region;
  region.texture = r.brdfLut();
  gpu::Readback back;
  if (!readTexture(r.device(), region, &back)) {
    return false;
  }
  lut->size = back.width;
  lut->rgba.resize(back.data.size() / 2);
  memcpy(lut->rgba.data(), back.data.data(), back.data.size());
  return true;
}

double halfAt(const gpu::Readback &b, uint32_t x, uint32_t y, int c)
{
  uint16_t h;
  memcpy(&h, &b.data[int((size_t(y) * b.width + x) * 8 + size_t(c) * 2)], 2);
  return double(reference::halfToFloat(h));
}

void writePpm(const char *path, const gpu::Readback &display)
{
  FILE *f = fopen(path, "wb");
  if (f == nullptr) {
    return;
  }
  fprintf(f, "P6\n%u %u\n255\n", display.width, display.height);
  for (uint32_t i = 0; i < display.width * display.height; i++) {
    fwrite(&display.data[int(i * 4)], 1, 3, f);
  }
  fclose(f);
}

} // namespace rtest
