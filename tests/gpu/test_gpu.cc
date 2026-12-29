/* forgedcc's gpu/ code on WARP or the hardware adapter (C2 step 1,
 * docs/plans/2026-12-01-c2-offscreen-pbr.md):
 *
 *   forgedcc_gpu_tests <case> <warp|hardware>
 *
 * Cases: reflection, upload, mips, pipelines, ring. Exits 0 on success, 1 on a failure, and 77
 * when asked for hardware on a machine that has none. */
#include "../render/cases.h"
#include "forgedcc/gpu/disk_cache.h"
#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/embedded_files.h"
#include "forgedcc/gpu/layouts.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/gpu/pipelines.h"
#include "forgedcc/gpu/readback.h"
#include "forgedcc/gpu/shader_compiler.h"
#include "forgedcc/gpu/textures.h"

#include <cstdio>
#include <cstring>

FORGEDCC_EMBEDDED_FILES(gpu_test_shaders)

using namespace forgedcc::gpu;
using coredcc::Result;
using coredcc::Status;
using litestl::util::string;
using litestl::util::Vector;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

bool checkOk(const Status &s, const char *what)
{
  if (!s.ok()) {
    printf("FAILED: %s: %s\n", what, s.message());
    failures++;
  }
  return s.ok();
}

/** A random finite half's bits. */
uint16_t randomHalf(uint32_t &state)
{
  state = state * 1664525u + 1013904223u;
  uint16_t h = uint16_t(state >> 16);
  if ((h & 0x7c00) == 0x7c00) {
    h = uint16_t(h & 0xbfff); /* not infinity or NaN */
  }
  return h;
}

WGPUTexture makeTexture(Device &dev, WGPUTextureFormat format, uint32_t w, uint32_t h, uint32_t layers = 1,
                        uint32_t mips = 1, WGPUTextureUsage extra = WGPUTextureUsage_None)
{
  WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
  td.size = {w, h, layers};
  td.format = format;
  td.mipLevelCount = mips;
  td.usage = WGPUTextureUsage(WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc | WGPUTextureUsage_TextureBinding |
                              extra);
  return wgpuDeviceCreateTexture(dev.device(), &td);
}

void release(WGPUTexture t)
{
  wgpuTextureDestroy(t);
  wgpuTextureRelease(t);
}

/** Reads @p region back through a ring of one slot. */
Result<Readback> readBack(Device &dev, const TextureRegion &region)
{
  ReadbackRing ring(dev, 1);
  WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(dev.device(), nullptr);
  Result<int> ticket = ring.copy(enc, region);
  WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, nullptr);
  wgpuQueueSubmit(dev.queue(), 1, &cmd);
  wgpuCommandBufferRelease(cmd);
  wgpuCommandEncoderRelease(enc);
  if (!ticket.ok()) {
    return ticket.status();
  }
  ring.submitted();
  Readback out;
  Status s = ring.take(ticket.value(), &out);
  if (!s.ok()) {
    return s;
  }
  return out;
}

void submit(Device &dev, WGPUCommandEncoder enc)
{
  WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, nullptr);
  wgpuQueueSubmit(dev.queue(), 1, &cmd);
  wgpuCommandBufferRelease(cmd);
  wgpuCommandEncoderRelease(enc);
}

/* -------------------------------------------------------------------------------------------- */

void testReflection(Device &dev, ShaderCompiler &slang)
{
  /* The chain reflect -> chain_mid -> chain_base resolves from memory alone. */
  checkOk(slang.newSession(Vector<const EmbeddedFiles *>{&forgedcc::embedded::gpu_test_shaders}), "the session");
  Result<CompiledProgram> r = slang.compileModule("reflect", {"writeStorage", "readAll"});
  if (!checkOk(r.status(), "reflect.slang through two imports")) {
    return;
  }
  const CompiledProgram &p = r.value();
  checkOk(checkBindingsAgainstWgsl(p), "the bindings against the WGSL");
  const auto find = [&](const char *name) -> const ShaderBinding * {
    for (const ShaderBinding &b : p.bindings) {
      if (strcmp(b.name.c_str(), name) == 0) {
        return &b;
      }
    }
    printf("FAILED: no binding %s\n", name);
    failures++;
    return nullptr;
  };
  for (const ShaderBinding &b : p.bindings) {
    printf("  (%u,%u) %s: %s\n", b.group, b.binding, b.name.c_str(), bindingKindName(b.kind));
  }
  const ShaderBinding *written = find("written"), *scratch = find("scratch"), *ids = find("ids"),
                      *environment = find("environment"), *layers = find("layers"), *linear = find("linear");
  if (!written || !scratch || !ids || !environment || !layers || !linear) {
    return;
  }
  CHECK(written->kind == BindingKind::StorageTexture && written->format == WGPUTextureFormat_RGBA16Float &&
        written->access == WGPUStorageTextureAccess_WriteOnly);
  CHECK(scratch->kind == BindingKind::StorageTexture && scratch->format == WGPUTextureFormat_R32Float &&
        scratch->access == WGPUStorageTextureAccess_ReadWrite);
  CHECK(ids->kind == BindingKind::Texture && ids->sampleType == WGPUTextureSampleType_Uint);
  CHECK(environment->dimension == WGPUTextureViewDimension_Cube &&
        environment->sampleType == WGPUTextureSampleType_Float);
  CHECK(layers->dimension == WGPUTextureViewDimension_2DArray);
  CHECK(linear->kind == BindingKind::Sampler);

  /* A fixed layout that fits, and three that don't, each named. */
  const uint32_t compute = 1u << 0;
  const WGPUShaderStage cs = WGPUShaderStage_Compute;
  FixedLayout fits;
  checkOk(fits.init(dev,
                    {storageTextureEntry(0, written->binding, WGPUTextureFormat_RGBA16Float,
                                         WGPUStorageTextureAccess_WriteOnly, WGPUTextureViewDimension_2D, cs),
                     storageTextureEntry(0, scratch->binding, WGPUTextureFormat_R32Float,
                                         WGPUStorageTextureAccess_ReadWrite, WGPUTextureViewDimension_2D, cs)},
                    "reflect"),
          "the fixed layout");
  checkOk(fits.check(p, compute), "the compute entry point fits the layout");
  FixedLayout wrongFormat, missing, hidden;
  checkOk(wrongFormat.init(dev,
                           {storageTextureEntry(0, written->binding, WGPUTextureFormat_RGBA32Float,
                                                WGPUStorageTextureAccess_WriteOnly, WGPUTextureViewDimension_2D, cs),
                            storageTextureEntry(0, scratch->binding, WGPUTextureFormat_R32Float,
                                                WGPUStorageTextureAccess_ReadWrite, WGPUTextureViewDimension_2D, cs)},
                           "wrong format"),
          "a layout with another format");
  checkOk(missing.init(dev,
                       {storageTextureEntry(0, written->binding, WGPUTextureFormat_RGBA16Float,
                                            WGPUStorageTextureAccess_WriteOnly, WGPUTextureViewDimension_2D, cs)},
                       "missing"),
          "a layout without scratch");
  checkOk(hidden.init(dev,
                      {storageTextureEntry(0, written->binding, WGPUTextureFormat_RGBA16Float,
                                           WGPUStorageTextureAccess_WriteOnly, WGPUTextureViewDimension_2D,
                                           WGPUShaderStage_Fragment),
                       storageTextureEntry(0, scratch->binding, WGPUTextureFormat_R32Float,
                                           WGPUStorageTextureAccess_ReadWrite, WGPUTextureViewDimension_2D, cs)},
                      "hidden"),
          "a layout that hides written from compute");
  const Status a = wrongFormat.check(p, compute), b = missing.check(p, compute), c = hidden.check(p, compute);
  CHECK(!a.ok() && strstr(a.message(), "written") && strstr(a.message(), "format"));
  CHECK(!b.ok() && strstr(b.message(), "scratch") && strstr(b.message(), "no entry"));
  CHECK(!c.ok() && strstr(c.message(), "written") && strstr(c.message(), "visible"));
  /* The fragment entry point needs ids as uint: a float entry is refused. */
  FixedLayout floatIds;
  checkOk(floatIds.init(dev, {textureEntry(0, ids->binding, WGPUTextureViewDimension_2D)}, "float ids"), "float ids");
  const Status d = floatIds.check(p, 1u << 1);
  CHECK(!d.ok() && strstr(d.message(), "ids") && strstr(d.message(), "sample types"));

  /* Run it: the imported value arrives, and the read-write texture is read and written. */
  Result<WGPUShaderModule> m = createModule(dev, p.wgsl, nullptr, "reflect");
  if (!checkOk(m.status(), "the module")) {
    return;
  }
  Result<WGPUComputePipeline> pipeline = createComputePipeline(dev, m.value(), fits.pipelineLayout(), "writeStorage");
  WGPUTexture out = makeTexture(dev, WGPUTextureFormat_RGBA16Float, 8, 8, 1, 1, WGPUTextureUsage_StorageBinding);
  WGPUTexture scr = makeTexture(dev, WGPUTextureFormat_R32Float, 8, 8, 1, 1, WGPUTextureUsage_StorageBinding);
  if (checkOk(pipeline.status(), "the compute pipeline")) {
    WGPUTextureView views[2] = {wgpuTextureCreateView(out, nullptr), wgpuTextureCreateView(scr, nullptr)};
    WGPUBindGroupEntry entries[2] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT};
    entries[0].binding = written->binding;
    entries[0].textureView = views[0];
    entries[1].binding = scratch->binding;
    entries[1].textureView = views[1];
    WGPUBindGroupDescriptor bd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    bd.layout = fits.group(0);
    bd.entryCount = 2;
    bd.entries = entries;
    WGPUBindGroup group = wgpuDeviceCreateBindGroup(dev.device(), &bd);
    for (int pass = 0; pass < 2; pass++) {
      WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(dev.device(), nullptr);
      WGPUComputePassEncoder cp = wgpuCommandEncoderBeginComputePass(enc, nullptr);
      wgpuComputePassEncoderSetPipeline(cp, pipeline.value());
      wgpuComputePassEncoderSetBindGroup(cp, 0, group, 0, nullptr);
      wgpuComputePassEncoderDispatchWorkgroups(cp, 1, 1, 1);
      wgpuComputePassEncoderEnd(cp);
      wgpuComputePassEncoderRelease(cp);
      submit(dev, enc);
    }
    Result<Readback> got = readBack(dev, {out});
    Result<Readback> twice = readBack(dev, {scr});
    if (checkOk(got.status(), "reading written") && checkOk(twice.status(), "reading scratch")) {
      const uint16_t *h = reinterpret_cast<const uint16_t *>(got.value().data.data());
      const float *f = reinterpret_cast<const float *>(twice.value().data.data());
      /* (0.75, x, y, 1) as halves at texel (3, 5); scratch was incremented twice everywhere. */
      const int t = (5 * 8 + 3) * 4;
      CHECK(h[t] == 0x3a00 && h[t + 1] == 0x4200 && h[t + 2] == 0x4500 && h[t + 3] == 0x3c00);
      bool all = true;
      for (int i = 0; i < 64; i++) {
        all = all && f[i] == 2.0f;
      }
      CHECK(all);
    }
    wgpuBindGroupRelease(group);
    wgpuTextureViewRelease(views[0]);
    wgpuTextureViewRelease(views[1]);
    wgpuComputePipelineRelease(pipeline.value());
  }
  release(out);
  release(scr);
  wgpuShaderModuleRelease(m.value());
}

void testUpload(Device &dev)
{
  struct Case {
    WGPUTextureFormat format;
    const char *name;
  } cases[] = {{WGPUTextureFormat_RGBA16Float, "rgba16float"},
               {WGPUTextureFormat_RGBA8Unorm, "rgba8unorm"},
               {WGPUTextureFormat_R32Uint, "r32uint"},
               {WGPUTextureFormat_R32Float, "r32float"}};
  uint32_t state = 12345;
  for (const Case &c : cases) {
    /* 300x200: rows of 2400, 1200 and 1200 bytes, none a multiple of 256. */
    const uint32_t w = 300, h = 200, texel = bytesPerTexel(c.format);
    Vector<uint8_t> image;
    image.resize(size_t(w) * h * texel);
    for (size_t i = 0; i + 1 < image.size(); i += 2) {
      const uint16_t v = randomHalf(state);
      memcpy(image.data() + i, &v, 2);
    }
    if (c.format == WGPUTextureFormat_R32Float) {
      for (size_t i = 0; i < image.size(); i += 4) {
        const float v = float(i % 977) * 0.125f - 30.0f;
        memcpy(image.data() + i, &v, 4);
      }
    }
    WGPUTexture t = makeTexture(dev, c.format, w, h);
    checkOk(uploadTexture(dev, {t}, image.data(), image.size()), c.name);
    Result<Readback> got = readBack(dev, {t});
    if (checkOk(got.status(), c.name)) {
      const Readback &r = got.value();
      CHECK(r.width == w && r.height == h && r.bytesPerTexel == texel);
      const bool same = r.data.size() == image.size() && memcmp(r.data.data(), image.data(), image.size()) == 0;
      if (!same) {
        printf("  %s differs\n", c.name);
      }
      CHECK(same);
    }
    /* The wrong size is refused. */
    CHECK(!uploadTexture(dev, {t}, image.data(), image.size() - 1).ok());
    release(t);
  }

  /* A region of mip 1 of layer 2 of an array: the rest stays zero. */
  WGPUTexture arr = makeTexture(dev, WGPUTextureFormat_RGBA8Unorm, 64, 32, 3, 2);
  Vector<uint8_t> block;
  block.resize(5 * 3 * 4);
  for (size_t i = 0; i < block.size(); i++) {
    block[int(i)] = uint8_t(i + 1);
  }
  TextureRegion region{arr, 1, 2, 7, 4, 5, 3};
  checkOk(uploadTexture(dev, region, block.data(), block.size()), "a region of a layer's mip");
  Result<Readback> level = readBack(dev, {arr, 1, 2});
  if (checkOk(level.status(), "the layer's mip")) {
    const Readback &r = level.value();
    CHECK(r.width == 32 && r.height == 16);
    bool ok = true;
    for (uint32_t y = 0; y < r.height; y++) {
      for (uint32_t x = 0; x < r.width; x++) {
        for (uint32_t k = 0; k < 4; k++) {
          const bool inside = x >= 7 && x < 12 && y >= 4 && y < 7;
          const uint8_t want = inside ? block[int(((y - 4) * 5 + (x - 7)) * 4 + k)] : 0;
          ok = ok && r.data[int((y * r.width + x) * 4 + k)] == want;
        }
      }
    }
    CHECK(ok);
  }
  release(arr);
}

void testMips(Device &dev, ShaderCompiler &slang)
{
  MipGenerator mips(dev);
  if (!checkOk(mips.init(slang), "the mip generator")) {
    return;
  }
  const WGPUTextureUsage render = WGPUTextureUsage_RenderAttachment;
  const uint32_t n = 64, levels = mipLevelCount(n, n);
  CHECK(levels == 7 && mipLevelCount(300, 200) == 9 && mipLevelCount(1, 1) == 1);

  /* A constant: every level of every layer of a cube is its layer's constant. */
  WGPUTexture cube = makeTexture(dev, WGPUTextureFormat_RGBA16Float, n, n, 6, levels, render);
  const uint16_t constants[6][4] = {{0x34cd, 0x38cd, 0x3b33, 0x3c00}, {0x3c00, 0, 0, 0x3c00},
                                    {0, 0x3c00, 0, 0x3c00},           {0, 0, 0x3c00, 0x3c00},
                                    {0x4500, 0x4900, 0x4d00, 0x3c00}, {0x2e66, 0x2e66, 0x2e66, 0x2e66}};
  for (uint32_t layer = 0; layer < 6; layer++) {
    Vector<uint16_t> image;
    for (uint32_t i = 0; i < n * n; i++) {
      for (int k = 0; k < 4; k++) {
        image.append(constants[layer][k]);
      }
    }
    TextureRegion r{cube, 0, layer};
    checkOk(uploadTexture(dev, r, image.data(), image.size() * 2), "a cube face");
  }
  WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(dev.device(), nullptr);
  checkOk(mips.generate(enc, cube), "the cube's mips");
  submit(dev, enc);
  bool constant = true;
  for (uint32_t layer = 0; layer < 6; layer++) {
    for (uint32_t level = 1; level < levels; level++) {
      Result<Readback> got = readBack(dev, {cube, level, layer});
      if (!checkOk(got.status(), "a cube level")) {
        continue;
      }
      const uint16_t *h = reinterpret_cast<const uint16_t *>(got.value().data.data());
      for (size_t i = 0; i < got.value().data.size() / 2; i++) {
        if (h[i] != constants[layer][i % 4]) {
          constant = false;
        }
      }
    }
  }
  CHECK(constant);
  release(cube);

  /* A checkerboard of 4-texel cells of 0 and 1: its last level is the mean, 0.5. */
  WGPUTexture board = makeTexture(dev, WGPUTextureFormat_RGBA16Float, n, n, 1, levels, render);
  Vector<uint16_t> image;
  for (uint32_t y = 0; y < n; y++) {
    for (uint32_t x = 0; x < n; x++) {
      const uint16_t v = ((x / 4 + y / 4) & 1) ? 0x3c00 : 0;
      for (int k = 0; k < 4; k++) {
        image.append(v);
      }
    }
  }
  checkOk(uploadTexture(dev, {board}, image.data(), image.size() * 2), "the checkerboard");
  enc = wgpuDeviceCreateCommandEncoder(dev.device(), nullptr);
  checkOk(mips.generate(enc, board), "the checkerboard's mips");
  submit(dev, enc);
  Result<Readback> last = readBack(dev, {board, levels - 1});
  if (checkOk(last.status(), "the last level")) {
    const uint16_t *h = reinterpret_cast<const uint16_t *>(last.value().data.data());
    CHECK(last.value().width == 1 && h[0] == 0x3800 && h[1] == 0x3800 && h[2] == 0x3800 && h[3] == 0x3800);
  }
  release(board);

  /* Sizes that aren't powers of two: half black and half white along each axis, whose mean is 0.5 at the last level. A
   * level that drops an odd row or column gives 0.02 at 1000. Rounding to halves adds up over the levels. */
  const uint32_t odd[][2] = {{1000, 667}, {667, 1000}, {1023, 1}, {1, 1023}, {3, 3}, {64, 5}};
  for (const auto &size : odd) {
    const uint32_t w = size[0], h = size[1], count = mipLevelCount(w, h);
    for (const bool across : {true, false}) {
      const uint32_t along = across ? w : h;
      if (along < 3) {
        continue;
      }
      WGPUTexture split = makeTexture(dev, WGPUTextureFormat_RGBA16Float, w, h, 1, count, render);
      Vector<uint16_t> pixels;
      pixels.resize(size_t(w) * h * 4);
      for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
          const uint32_t at = (across ? x : y) * 2 + 1;
          const uint16_t v = at < along ? 0 : at == along ? 0x3800 : 0x3c00;
          for (int k = 0; k < 4; k++) {
            pixels[int((size_t(y) * w + x) * 4) + k] = v;
          }
        }
      }
      checkOk(uploadTexture(dev, {split}, pixels.data(), pixels.size() * 2), "the split image");
      enc = wgpuDeviceCreateCommandEncoder(dev.device(), nullptr);
      checkOk(mips.generate(enc, split), "the split image's mips");
      submit(dev, enc);
      Result<Readback> mean = readBack(dev, {split, count - 1});
      if (checkOk(mean.status(), "the split image's last level")) {
        const int v = reinterpret_cast<const uint16_t *>(mean.value().data.data())[0];
        if (mean.value().width != 1 || mean.value().height != 1 || v < 0x3800 - 24 || v > 0x3800 + 12) {
          printf("FAILED: %ux%u, split %s: the last level is 0x%04x, not 0x3800\n", w, h, across ? "across" : "down", v);
          failures++;
        }
      }
      release(split);
    }
  }

  /* A texture that can't be rendered to is refused. */
  WGPUTexture plain = makeTexture(dev, WGPUTextureFormat_RGBA16Float, 8, 8, 1, 4);
  enc = wgpuDeviceCreateCommandEncoder(dev.device(), nullptr);
  CHECK(!mips.generate(enc, plain).ok());
  wgpuCommandEncoderRelease(enc);
  release(plain);
}

void testPipelines(Device &dev, ShaderCompiler &slang)
{
  checkOk(slang.newSession(Vector<const EmbeddedFiles *>{&forgedcc::embedded::gpu_test_shaders}), "the session");
  Result<CompiledProgram> r = slang.compileModule("subsets", {"fullscreen", "fromUniform", "fromTexture"});
  if (!checkOk(r.status(), "subsets.slang")) {
    return;
  }
  const CompiledProgram &p = r.value();
  /* Each fragment entry point uses one of the two bindings. */
  FixedLayout layout;
  checkOk(layout.init(dev, {uniformEntry(0, 0), textureEntry(0, 1, WGPUTextureViewDimension_2D)}, "subsets"),
          "the fixed layout");
  checkOk(layout.check(p, 0b011), "fromUniform fits");
  checkOk(layout.check(p, 0b101), "fromTexture fits");
  Result<WGPUShaderModule> m = createModule(dev, p.wgsl, nullptr, "subsets");
  if (!checkOk(m.status(), "the module")) {
    return;
  }

  /* Two pipelines made asynchronously on the same layout, and one that fails: its layout lacks
   * group 0. */
  PipelineSet set(dev);
  FixedLayout empty;
  checkOk(empty.init(dev, {}, "empty"), "an empty layout");
  WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
  target.format = WGPUTextureFormat_RGBA16Float;
  WGPUFragmentState frag = WGPU_FRAGMENT_STATE_INIT;
  frag.module = m.value();
  frag.targetCount = 1;
  frag.targets = &target;
  WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
  desc.vertex.module = m.value();
  desc.vertex.entryPoint = {"fullscreen", WGPU_STRLEN};
  desc.fragment = &frag;
  int index[3];
  const char *fragments[3] = {"fromUniform", "fromTexture", "fromUniform"};
  for (int i = 0; i < 3; i++) {
    frag.entryPoint = {fragments[i], WGPU_STRLEN};
    desc.layout = i < 2 ? layout.pipelineLayout() : empty.pipelineLayout();
    desc.label = {fragments[i], WGPU_STRLEN};
    index[i] = set.addRender(desc);
  }
  checkOk(set.waitAll(), "waiting for the pipelines");
  CHECK(set.pendingCount() == 0);
  CHECK(set.state(index[0]) == PipelineState::Ready && set.render(index[0]) != nullptr);
  CHECK(set.state(index[1]) == PipelineState::Ready && set.render(index[1]) != nullptr);
  CHECK(set.state(index[2]) == PipelineState::Failed && set.render(index[2]) == nullptr);
  CHECK(strstr(set.error(index[2]).c_str(), "validation error") != nullptr);
  printf("  the failed pipeline: %s\n", set.error(index[2]).c_str());

  /* One bind group serves both pipelines. */
  const uint16_t pattern[4] = {0x3400, 0x3800, 0x3a00, 0x3c00}; /* 0.25 0.5 0.75 1 */
  WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
  bd.size = 16;
  bd.usage = WGPUBufferUsage(WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst);
  WGPUBuffer colors = wgpuDeviceCreateBuffer(dev.device(), &bd);
  const float color[4] = {0.25f, 0.5f, 0.75f, 1.0f};
  wgpuQueueWriteBuffer(dev.queue(), colors, 0, color, 16);
  WGPUTexture image = makeTexture(dev, WGPUTextureFormat_RGBA16Float, 4, 4);
  Vector<uint16_t> texels;
  for (int i = 0; i < 16; i++) {
    for (int k = 0; k < 4; k++) {
      texels.append(uint16_t(0x3c00 + i * 16 + k));
    }
  }
  checkOk(uploadTexture(dev, {image}, texels.data(), texels.size() * 2), "the image");
  WGPUTextureView imageView = wgpuTextureCreateView(image, nullptr);
  WGPUBindGroupEntry entries[2] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT};
  entries[0].binding = 0;
  entries[0].buffer = colors;
  entries[0].size = 16;
  entries[1].binding = 1;
  entries[1].textureView = imageView;
  WGPUBindGroupDescriptor gd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
  gd.layout = layout.group(0);
  gd.entryCount = 2;
  gd.entries = entries;
  WGPUBindGroup group = wgpuDeviceCreateBindGroup(dev.device(), &gd);

  for (int i = 0; i < 2; i++) {
    if (set.render(index[i]) == nullptr) {
      continue;
    }
    WGPUTexture out = makeTexture(dev, WGPUTextureFormat_RGBA16Float, 4, 4, 1, 1, WGPUTextureUsage_RenderAttachment);
    WGPUTextureView view = wgpuTextureCreateView(out, nullptr);
    dev.pushErrorScopes();
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(dev.device(), nullptr);
    WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    ca.view = view;
    ca.loadOp = WGPULoadOp_Clear;
    ca.storeOp = WGPUStoreOp_Store;
    WGPURenderPassDescriptor pd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    pd.colorAttachmentCount = 1;
    pd.colorAttachments = &ca;
    WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &pd);
    wgpuRenderPassEncoderSetPipeline(pass, set.render(index[i]));
    wgpuRenderPassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
    wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);
    submit(dev, enc);
    checkOk(dev.popErrorScopes(fragments[i]), "drawing with the shared bind group");
    Result<Readback> got = readBack(dev, {out});
    if (checkOk(got.status(), "the drawing")) {
      const uint16_t *h = reinterpret_cast<const uint16_t *>(got.value().data.data());
      bool ok = true;
      for (int t = 0; t < 16; t++) {
        for (int k = 0; k < 4; k++) {
          ok = ok && h[t * 4 + k] == (i == 0 ? pattern[k] : texels[t * 4 + k]);
        }
      }
      printf("  %s: %s\n", fragments[i], ok ? "as expected" : "wrong values");
      CHECK(ok);
    }
    wgpuTextureViewRelease(view);
    release(out);
  }
  wgpuBindGroupRelease(group);
  wgpuTextureViewRelease(imageView);
  release(image);
  wgpuBufferDestroy(colors);
  wgpuBufferRelease(colors);
  wgpuShaderModuleRelease(m.value());

  /* Bad WGSL is a Status, and leaves no uncaptured error. */
  Result<WGPUShaderModule> bad = createModule(dev, string("fn broken( {"), nullptr, "broken");
  CHECK(!bad.ok() && strstr(bad.status().message(), "WGSL errors"));
  checkOk(dev.takeErrors(), "no uncaptured errors after bad WGSL");
}

void testRing(Device &dev)
{
  /* Four frames through three slots: the fourth copy waits for the first mapping. */
  ReadbackRing ring(dev, 3);
  WGPUTexture t = makeTexture(dev, WGPUTextureFormat_R32Uint, 70, 3);
  Vector<int> tickets;
  for (uint32_t frame = 0; frame < 4; frame++) {
    Vector<uint32_t> image;
    for (int i = 0; i < 70 * 3; i++) {
      image.append(frame * 1000 + uint32_t(i));
    }
    checkOk(uploadTexture(dev, {t}, image.data(), image.size() * 4), "a frame's image");
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(dev.device(), nullptr);
    Result<int> ticket = ring.copy(enc, {t});
    submit(dev, enc);
    if (checkOk(ticket.status(), "a frame's copy")) {
      tickets.append(ticket.value());
    }
    ring.submitted();
  }
  bool ok = tickets.size() == 4;
  for (int f = 0; ok && f < 4; f++) {
    Readback r;
    ok = checkOk(ring.take(tickets[f], &r), "a frame's data");
    const uint32_t *v = reinterpret_cast<const uint32_t *>(r.data.data());
    ok = ok && r.data.size() == 70 * 3 * 4 && v[0] == uint32_t(f) * 1000 && v[209] == uint32_t(f) * 1000 + 209;
  }
  CHECK(ok);
  const Vector<int> &order = ring.arrivals();
  CHECK(order.size() == 4 && order[0] == tickets[0] && order[1] == tickets[1] && order[2] == tickets[2] &&
        order[3] == tickets[3]);

  /* Every slot holding an unsubmitted copy: the next copy is refused. */
  WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(dev.device(), nullptr);
  Vector<int> pending;
  for (int i = 0; i < 3; i++) {
    Result<int> k = ring.copy(enc, {t});
    if (k.ok()) {
      pending.append(k.value());
    }
  }
  CHECK(pending.size() == 3 && !ring.copy(enc, {t}).ok());
  submit(dev, enc);
  ring.submitted();
  for (int k : pending) {
    Readback r;
    checkOk(ring.take(k, &r), "the last copies");
  }
  CHECK(!ring.ready(12345));
  release(t);
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const bool hardware = rtest::wantsHardware(argc, argv);
  if (!checkOk(loadLibraries(), "loading the GPU DLLs")) {
    return 1;
  }
  Device dev;
  const Status s = dev.init(hardware ? AdapterChoice::Hardware : AdapterChoice::Warp, processDiskCache());
  if (hardware && (!s.ok() || dev.adapter().type == WGPUAdapterType_CPU)) {
    printf("no hardware adapter: %s\n", s.ok() ? dev.adapter().toString().c_str() : s.message());
    return 77;
  }
  if (!checkOk(s, "the device")) {
    return 1;
  }
  printf("on %s\n", dev.adapter().toString().c_str());
  ShaderCompiler slang;
  if (!checkOk(slang.init(), "Slang")) {
    return 1;
  }
  return rtest::runCases(argc, argv, failures, [&](const char *which) {
    if (strcmp(which, "reflection") == 0) {
      testReflection(dev, slang);
    } else if (strcmp(which, "upload") == 0) {
      testUpload(dev);
    } else if (strcmp(which, "mips") == 0) {
      testMips(dev, slang);
    } else if (strcmp(which, "pipelines") == 0) {
      testPipelines(dev, slang);
    } else if (strcmp(which, "ring") == 0) {
      testRing(dev);
    } else {
      printf("usage: forgedcc_gpu_tests CASE[,CASE...] [warp|hardware]: reflection, upload, mips, pipelines, ring\n");
      return false;
    }
    checkOk(dev.takeErrors(), "uncaptured errors");
    return true;
  });
}
