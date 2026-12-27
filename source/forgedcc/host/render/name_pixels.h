#pragma once

/** \file
 * What a frame's pixels show, by name: the faces' paths and the copies' keys, for RenderResult. The frame has numbers, which
 * name something only in the versions of the meshes and lists that it was drawn from, so this is done when the result is made.
 *
 * The bodies that a generated block lists as copies (docs/renderer/copies.md, "Bodies of a generated block") are named as
 * they are without the list: their pixels get the numbers that the faces have in the block's mesh.
 */

#include "forgedcc/host/render/frame.h"

namespace forgedcc {

/** Changes the numbers of faces in @p out where they are of listed bodies, and fills in @p r's faceKeys, facePathList,
 * instanceKeys and instanceIsBody. The copies in @p out become 1 + a place in instanceKeys. @p st is as it was drawn, with
 * the cut's lists. */
void namePixels(coredcc::Context &ctx, const RenderState &st, render::FrameOutputs *out, RenderResult *r);

} // namespace forgedcc
