#pragma once

/** \file
 * What document.cc, views.cc and sheet.cc share (host/render_api.h): a document's render state, one frame of a
 * render without its files, and the camera's placement. Not for scripts.
 */

#include "forgedcc/host/render/cut.h"
#include "forgedcc/host/render_api.h"
#include "forgedcc/render/extract/extract.h"
#include "forgedcc/render/renderer.h"
#include "forgedcc/render/world.h"

#include "coredcc/api/context.h"

namespace forgedcc {

/* A document's: render_api.h. */
struct RenderState {
  render::extract::Extractor extractor;
  render::RenderWorld world;
  render::RenderCache *cache = nullptr;
  /* The environment image the world holds, by path. */
  litestl::util::string environmentPath;
  /* The cut view's geometry, kept between renders. */
  SceneCut cut;
};

/**
 * Renders one frame of @p h with @p settings into @p out and @p r: the status, the counts, the warnings, the id
 * table and the camera, but no files and no pixels. False when @p r's status is an error.
 */
bool renderFrame(Host &h, const RenderSettings &settings, RenderResult *r, render::FrameOutputs *out);

/** Starts a call to render: its frames look at each image file once, so a sheet's tiles agree (images/files.h). */
void beginRenderCall();

/** Writes @p settings' files from @p out, and copies the pixels asked for into @p r. */
void finishRender(const RenderSettings &settings, const render::FrameOutputs &out, RenderResult *r);

/** The object of @p h as pointer text, as the id table gives it; "" when it is gone. */
litestl::util::string objectText(coredcc::Context &ctx, coredcc::BlockHandle h);

/**
 * Applies the settings' hidden and isolated objects to @p st's world (RenderObject::visible). An error names an
 * object that isn't in the scene.
 */
coredcc::Status applyVisibility(coredcc::Context &ctx, RenderState &st, const RenderSettings &s);

/**
 * Places the world's camera from the settings: a named view (`view`), "frame all", or `eye`, `target` and `up`.
 * The framing fits `frameOn`'s object when it names one, else the visible scene. An error names an object that isn't
 * in the scene.
 */
coredcc::Status placeCamera(coredcc::Context &ctx, RenderState &st, const RenderSettings &s);

/** The camera @p w was drawn with, into @p r (RenderResult, "The camera that was used"). */
void describeCamera(const render::RenderWorld &w, double ev100, RenderResult *r);

} // namespace forgedcc
