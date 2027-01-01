#pragma once

/** \file
 * `forgedcc::render` (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The script API"): draws a document's scene
 * offscreen, writes the files asked for, and says what it drew.
 *
 * - **The renderer** is one per process, made on the first render with the adapter `FORGEDCC_ADAPTER` names
 *   (`warp`, the default, or `hardware`). The process never destroys the renderer, because there is no point at
 *   which every document's render state is certain to be gone. The DLLs stay loaded in any case. A renderer that failed to start fails every render
 *   with the same status.
 * - **Each document** keeps its render state (RenderState): the extractor, so ids stay the same from render to
 *   render, the render world, and the renderer's cache. The document drops it first when it goes.
 * - **Ids:** 0 is the background; the result's id table names each id's object as pointer text, the form
 *   `coredcc::sceneObjects` gives.
 * - **The frame** is the renderer's list of passes (render/renderer.h); the result names those that ran. Without the
 *   picture (RenderSettings::picture), only the prepass runs, when ids, depth or normals are asked for.
 *
 * The settings are in host/render/settings.h, the result in host/render/result.h, and the render itself in
 * host/render/document.cc. `forgedcc::compareRenders`, what changed between two results, is in host/render/compare.h.
 */

#include "forgedcc/host/render/compare.h"
#include "forgedcc/host/render/result.h"
#include "forgedcc/host/render/settings.h"

namespace litestl::binding {
struct BindingManager;
}

namespace forgedcc {

class Host;
struct RenderState;

/** Renders @p h's scene with @p settings. Scripts call it `forgedcc::render`; in C++ that name is the namespace. */
RenderResult renderDocument(Host &h, const RenderSettings &settings);

/**
 * Renders @p h's scene once for each view in @p views ("front, top, right, iso": RenderSettings::view's names), each
 * a tile of @p settings' width and height: one row for up to 3 views, else a grid of ⌈√n⌉ columns. The result's
 * pixels cover the sheet, and its pixel functions use the camera of the tile they fall in; tileAt names it. The
 * camera fields stay at their defaults, and useCameraOf refuses the result. @p settings' files are written for the
 * whole sheet.
 */
RenderResult renderSheet(Host &h, const RenderSettings &settings, const litestl::util::string &views);

/**
 * What a render of the whole scene would draw, without drawing it: a result with only the status, the warnings about the
 * objects, and the id table (ids, objectOf), which is the one a render gives. Lights, empty groups, hidden objects and
 * objects without triangles aren't in it.
 */
RenderResult drawnObjects(Host &h);

/** Frees a document's render state, including its GPU resources. @p state may be null. */
void destroyRenderState(RenderState *state);

/** Binds `forgedcc::render` and its types. */
void addRenderBindings(litestl::binding::BindingManager *mgr);

} // namespace forgedcc
