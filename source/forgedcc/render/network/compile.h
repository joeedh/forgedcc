#pragma once

/** \file
 * The shading network compiler (C4, docs/plans/2026-12-13-c4-shading-networks.md §5): a graph of kind
 * `render.shader` as Slang text and the numbers it reads. It runs in the extractor, which has no GPU; the
 * renderer compiles the text (render/programs.cc).
 *
 * The program draws the network's active output. It imports `nodes` (render/shaders/nodes.slang), defines
 * `mainFragment`, and reads its numbers from the document's values buffer at its object's
 * `ObjectData.id.y`: unlinked inputs, value params the code reads, and defaults of the root's interface.
 * Code params are written into the text as constants.
 *
 * A network the compiler can't draw is an error whose text names the node; the extractor then draws the
 * material's own fields and reports it.
 */

#include "coredcc/base/status.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

namespace coredcc {
class GraphDef;
}

namespace forgedcc::render::network {

/** Written into every program's text, so a new compiler gives new text, and so a new program. */
inline constexpr int kCompilerVersion = 1;
/** The most Principled nodes one output may draw (§4). */
inline constexpr int kMaxLobes = 8;

struct CompiledNetwork {
  /** A module that imports `nodes` and defines `mainFragment`. */
  litestl::util::string source;
  /** What it reads from its object's first float4 on: whole float4s. */
  litestl::util::Vector<float> values;
  /** What was drawn other than as asked, the network still drawn: several active outputs, say. */
  litestl::util::Vector<litestl::util::string> notes;
};

/** Compiles @p def, a graph of kind `render.shader`. An error means: draw the fixed fields, and say why. */
coredcc::Result<CompiledNetwork> compileNetwork(const coredcc::GraphDef &def);

} // namespace forgedcc::render::network
