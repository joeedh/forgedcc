#pragma once

/* What the renderer's GPU tests share (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md): checks, reading
 * textures back, and writing images. */

#include "forgedcc/gpu/readback.h"
#include "forgedcc/render/renderer.h"
#include "reference.h"

namespace rtest {

extern int failures;

void check(bool ok, const char *what, int line);
#define CHECK(expr) ::rtest::check((expr), #expr, __LINE__)

bool checkOk(const coredcc::Status &s, const char *what);

/** @p region of a texture, read back through a ring of its own. */
bool readTexture(forgedcc::gpu::Device &dev, const forgedcc::gpu::TextureRegion &region, forgedcc::gpu::Readback *out);

bool readLut(forgedcc::render::Renderer &r, forgedcc::render::reference::Lut *lut);

/** Channel @p c of texel (@p x, @p y) of an `rgba16float` readback. */
double halfAt(const forgedcc::gpu::Readback &b, uint32_t x, uint32_t y, int c);

/** The rgb of an `rgba8unorm` readback as a binary PPM. */
void writePpm(const char *path, const forgedcc::gpu::Readback &display);

} // namespace rtest
