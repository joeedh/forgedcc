#pragma once

/** \file
 * A document's materials as the render world has them: a material's values, checked, and its shading network as a row of
 * the world's shaders. extract.cc asks for each once a frame.
 */

#include "forgedcc/render/extract/extract.h"

namespace forgedcc::render::extract {

/** A network as the world has it this frame: its row of `shaders`, or -1 and why it can't be drawn. */
struct NetworkEntry {
  int32_t shader = -1;
  litestl::util::string error;
  litestl::util::Vector<litestl::util::string> notes;
};

/** What one frame draws, by network, so a network that several materials share is updated once. Each network's
 * compile is kept between frames (`kept`), so an unchanged one is neither flattened nor compiled (C4 §7). */
struct Networks {
  litestl::util::Map<uint64_t, NetworkEntry> entries;
  litestl::util::Map<uint64_t, Extractor::KeptEntry> *kept = nullptr;
  uint64_t extract = 0;
  ExtractCounts *counts = nullptr;

  const NetworkEntry &of(const coredcc::Library &lib, coredcc::BlockHandle net, RenderWorld *world);
};

/** The render material of @p block (a render.Material), or the default for a null handle. */
RenderMaterial materialFor(const coredcc::Library &lib, coredcc::BlockHandle block, ExtractCounts *counts,
                           Networks &networks, RenderWorld *world);

} // namespace forgedcc::render::extract
