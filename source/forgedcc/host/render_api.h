#pragma once

/** \file
 * `forgedcc::render` (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The script API"): draws a document's scene
 * offscreen, writes the files asked for, and says what it drew.
 *
 * - **The renderer** is one per process, made on the first render with the adapter `FORGEDCC_ADAPTER` names
 *   (`warp`, the default, or `hardware`). It is never destroyed: documents' render state may outlive any point
 *   at which it could go, and the DLLs stay loaded anyway. A renderer that failed to start fails every render
 *   with the same status.
 * - **Each document** keeps its render state (RenderState): the extractor, so ids stay the same from render to
 *   render, the render world, and the renderer's cache. The document drops it first when it goes.
 * - **Ids:** 0 is the background; the result's id table names each id's object as pointer text, the form
 *   `coredcc::sceneObjects` gives.
 */

#include "coredcc/base/status.h"

#include "litestl/binding/binding.h"
#include "litestl/math/vector.h"
#include "litestl/util/string.h"
#include "litestl/util/vector.h"

namespace litestl::binding {
struct BindingManager;
}

namespace forgedcc {

class Host;
struct RenderState;

/** How to render. Made with `construct('forgedcc::RenderSettings')`; every member has a default. */
struct RenderSettings {
  int32_t width = 512;
  int32_t height = 512;

  /** Place the camera so the whole scene fills the image (render/view.h, frameAll), from the front, right and
   * above; the eye, target and up below are then ignored. */
  bool frameAll = true;
  litestl::math::double3 eye{6.0, -8.0, 5.0};
  litestl::math::double3 target{0.0, 0.0, 0.0};
  litestl::math::double3 up{0.0, 0.0, 1.0};
  bool orthographic = false;
  /** Vertical, in radians. */
  double fovY = 0.8;
  /** For an orthographic camera, the view's height in world units; frameAll sets it. */
  double orthoHeight = 10.0;
  /** frameAll sets both. */
  double nearClip = 0.1;
  double farClip = 1000.0;

  /** The direction the sunlight travels. */
  litestl::math::double3 sunDirection{-0.4, 0.3, -1.0};
  litestl::math::double3 sunColor{1.0, 1.0, 1.0};
  double sunIntensity = 3.0;
  bool sunShadowed = true;
  /** The environment's radiance in every direction, unless an image is given. */
  litestl::math::double3 environmentColor{0.05, 0.05, 0.05};
  /** A Radiance `.hdr` file, equirectangular with +z at the top; "" for the constant color. */
  litestl::util::string environmentPath;
  double environmentIntensity = 1.0;

  /** Multiplies the picture after it is lit, in the settings' relative light units (as in C2). */
  double exposure = 1.0;
  /**
   * The exposure, as EV100, for photometric values from the document: an emissive material's nits (C3). 15 is a
   * sunny day. They are multiplied by `1 / (1.2 · 2^ev100)` before they reach the GPU.
   */
  double ev100 = 15.0;
  /**
   * Whose lights: "auto" (the scene's when it has a visible light of the kit `render`, else these settings'),
   * "scene" or "settings". The scene's are photometric and pre-exposed by `ev100`, and `exposure` isn't used.
   */
  litestl::util::string lightsFrom = "auto";
  /**
   * Whose camera: "auto" (the scene's when it has one, else these settings'), "scene" (an error without one) or
   * "settings". The scene's camera's EV100 then replaces `ev100`. lookFrom sets "settings".
   */
  litestl::util::string cameraFrom = "auto";
  /** "aces" or "reinhard". */
  litestl::util::string toneMap = "aces";
  /** 1 or 4. */
  int32_t samples = 4;

  /** Outputs: each is made when its path is given or it's asked for here (to read from the result). */
  litestl::util::string displayPath;
  litestl::util::string depthPath;
  litestl::util::string normalPath;
  /** Raw little-endian uint32, rows from the top. */
  litestl::util::string idPath;
  /** The ids as a PNG for people: the low 24 bits as RGB. */
  litestl::util::string idPngPath;
  bool depth = false;
  bool ids = false;

  /** Looks from (@p ex, @p ey, @p ez) at (@p tx, @p ty, @p tz), with z up; turns frameAll off and uses these
   * settings' camera over the scene's. */
  void lookFrom(double ex, double ey, double ez, double tx, double ty, double tz)
  {
    eye = litestl::math::double3(ex, ey, ez);
    target = litestl::math::double3(tx, ty, tz);
    frameAll = false;
    cameraFrom = "settings";
  }

  static const litestl::binding::types::Struct<RenderSettings> *defineBindings();
};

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
  /** The picture's pixel as 0xAABBGGRR (red in the low byte); -1 outside it. */
  double colorAt(int32_t x, int32_t y) const;
  /** The object of id @p id as pointer text; "" for an id not in the table. */
  litestl::util::string objectOf(int32_t id) const;

  static const litestl::binding::types::Struct<RenderResult> *defineBindings();
};

/** Renders @p h's scene with @p settings. Scripts call it `forgedcc::render`; in C++ that name is the namespace. */
RenderResult renderDocument(Host &h, const RenderSettings &settings);

/** Drops a document's render state (its GPU resources too); null is fine. */
void destroyRenderState(RenderState *state);

/** Binds `forgedcc::render` and its types. */
void addRenderBindings(litestl::binding::BindingManager *mgr);

} // namespace forgedcc
