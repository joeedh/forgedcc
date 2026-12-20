#pragma once

/** \file
 * The images a render world's shaders read, from the process's files (C4b, docs/plans/2026-12-20-c4b-image-textures.md
 * §3 and §5). No GPU: the renderer uploads what this fills in (render/image_textures.h).
 */

#include "forgedcc/render/images/files.h"
#include "forgedcc/render/world.h"

namespace forgedcc::render::images {

/**
 * For a render that draws the picture: reads each RenderImage of @p world's shaders through @p files, with relative paths
 * from @p folder, and fills in its pixels and generation and its two flags in its shader's values. An image that can't be
 * read stays without pixels, so it is magenta, and @p warnings says why, once a file.
 */
void loadWorldImages(ImageFiles &files, const char *folder, const DecodeLimits &limits, RenderWorld *world,
                     litestl::util::Vector<litestl::util::string> *warnings);

} // namespace forgedcc::render::images
