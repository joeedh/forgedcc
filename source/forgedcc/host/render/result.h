#pragma once

/** \file
 * What forgedcc::render gives back (host/render_api.h): its status, counts, times, and the pixels asked for.
 */

#include "coredcc/base/status.h"

#include "litestl/binding/binding.h"
#include "litestl/util/string.h"
#include "litestl/util/vector.h"

namespace forgedcc {

/** What a render did. A failed one has only its status (and the adapter, once there is one). */
struct RenderResult {
  coredcc::Status status;
  /** The adapter, as gpu::AdapterIdentity says it. */
  litestl::util::string adapter;
  int32_t width = 0;
  int32_t height = 0;

  /* The counts (render/renderer.h, FrameCounts; render/extract/extract.h, ExtractCounts). */
  int32_t objectsDrawn = 0;
  int32_t objectsWritten = 0;
  int32_t meshesUploaded = 0;
  double bytesUploaded = 0.0;
  int32_t lists = 0;
  int32_t listsCulled = 0;
  int32_t bundlesEncoded = 0;
  int32_t programsPending = 0;
  int32_t programsFailed = 0;
  /** Material programs compiled from Slang (a shading network's text not seen before). */
  int32_t programsCompiled = 0;
  /** Shading networks drawn: unchanged since the last render, given new values only, and compiled to new text. */
  int32_t networksKept = 0;
  int32_t networksRefilled = 0;
  int32_t networksCompiled = 0;
  int32_t meshesBuilt = 0;
  int32_t objectsSkipped = 0;
  int32_t facesSkipped = 0;
  /** Objects whose data is a light, or a camera, of the kit `render`. */
  int32_t lights = 0;
  int32_t cameras = 0;
  /** Whose lights were drawn: "scene" or "settings". */
  litestl::util::string lightsFrom;
  /** Whose camera was used: "scene" or "settings". */
  litestl::util::string cameraFrom;

  /* In milliseconds: starting the renderer (the GPU DLLs, the device and its pipelines; 0 after the first render),
   * the extractor (with the scene's evaluation), the renderer (with readback), writing the files, and all of it. */
  double startMs = 0.0;
  double extractMs = 0.0;
  double renderMs = 0.0;
  double writeMs = 0.0;
  double totalMs = 0.0;
  /** Compiling those programs, within renderMs; their pipelines are made afterwards, also within it. */
  double compileMs = 0.0;

  litestl::util::Vector<litestl::util::string> passList;
  litestl::util::Vector<int32_t> idList;
  litestl::util::Vector<litestl::util::string> objectList;
  litestl::util::Vector<litestl::util::string> warningList;
  litestl::util::Vector<uint32_t> idPixels;
  litestl::util::Vector<float> depthPixels;
  /** The picture: RGBA, 8 bits each, sRGB, rows from the top. */
  litestl::util::Vector<uint32_t> displayPixels;

  /** The id table's ids, in the order drawn; objectOf names each one's object. */
  litestl::util::Vector<int32_t> ids() const
  {
    return idList;
  }
  /** The names of the passes that ran, in order: "sun_shadow", "prepass", "main", "tone_map". */
  litestl::util::Vector<litestl::util::string> passes() const
  {
    return passList;
  }
  /** The frame's problems and what Dawn logged during it, one sentence each. */
  int32_t warningCount() const
  {
    return int32_t(warningList.size());
  }
  /** "" out of range. */
  litestl::util::string warning(int32_t i) const
  {
    return i >= 0 && i < warningCount() ? warningList[i] : litestl::util::string();
  }
  /** The id at pixel (@p x, @p y) from the top left; -1 outside the image or when ids weren't made. */
  int32_t idAt(int32_t x, int32_t y) const;
  /** The linear view depth there; 0 for the background, -1 outside or when depth wasn't made. */
  double depthAt(int32_t x, int32_t y) const;
  /** The picture's pixel as 0xAABBGGRR (red in the low byte); -1 outside it, or without the picture. */
  double colorAt(int32_t x, int32_t y) const;
  /** The object of id @p id as pointer text; "" for an id not in the table. */
  litestl::util::string objectOf(int32_t id) const;

  static const litestl::binding::types::Struct<RenderResult> *defineBindings();
};

} // namespace forgedcc
