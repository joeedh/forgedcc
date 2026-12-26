#pragma once

/** \file
 * The shading network compiler (C4, docs/plans/2026-12-13-c4-shading-networks.md §5): a graph of kind
 * `render.shader` as Slang text and the numbers it reads. It runs in the extractor, which has no GPU; the
 * renderer compiles the text (render/programs.cc).
 *
 * The program draws the network's active output. It imports `nodes` (render/shaders/nodes.slang), defines
 * `Lit litAt(FragmentIn i, Shading shading)` and nothing else (no entry point: render/programs.cc appends those), and reads its numbers from the document's values buffer at its object's
 * `ObjectData.id.y`: unlinked inputs, value params the code reads, and defaults of the root's interface.
 * Code params are written into the text as constants.
 *
 * A network the compiler can't draw is an error whose text names the node; the extractor then draws the
 * material's own fields and reports it.
 */

#include "forgedcc/render/world.h"

#include "coredcc/base/sip_hash.h"
#include "coredcc/base/status.h"
#include "coredcc/graph/flat.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

namespace forgedcc::render::network {

/** Written into every program's text, so a new compiler gives new text, and so a new program. */
inline constexpr int kCompilerVersion = 8;
/** The most Principled nodes one output may draw (§4). */
inline constexpr int kMaxLobes = 8;
/** The most Image Texture nodes with an image one network may have: the textures of group 3 (C4b §4). */
inline constexpr int kMaxImages = 8;

/** An Image Texture node's image: binding `image<i>` for the i-th of CompiledNetwork::images. */
struct NetworkImage {
  /** The render.Image block; looked up every frame, as a changed path changes no network. */
  coredcc::BlockId block;
  /** Where its flags start in the values (RenderImage::flagsAt). */
  uint32_t flagsAt = 0;
  /** The node that reads its colors as numbers, a Normal Map or a Bump, for a warning when it was opened as srgb; else empty. */
  litestl::util::string numbersFor;
};

struct CompiledNetwork {
  /** A module that imports `nodes` and defines `litAt`. */
  litestl::util::string source;
  /** What it reads from its object's first float4 on: whole float4s. */
  litestl::util::Vector<float> values;
  /** Its Image Texture nodes with an image, in the view's order. Filled with the values, so a refill gets new blocks. */
  litestl::util::Vector<NetworkImage> images;
  /** The names of the UV sets it reads, each once: `uv0` on in the text, which has no names, so that networks which differ
   * only in them share a program. */
  litestl::util::Vector<litestl::util::string> uvSets;
  /** Whether a Principled node it draws scatters: its Subsurface linked, or above 0. One that doesn't has Subsurface 0
   * in its text, so a raise from 0 compiles once (docs/plans/2026-12-21-subsurface-scattering.md). */
  bool scatters = false;
  /** RenderShader::averageBaseColor and averageEmission. They follow the values, so a refill makes them again. */
  AverageColor averageBaseColor, averageEmission;
  /** What was drawn other than as asked, the network still drawn: several active outputs, say. */
  litestl::util::Vector<litestl::util::string> notes;
};

/** Compiles @p def, a graph of kind `render.shader`. An error means: draw the fixed fields, and say why. */
coredcc::Result<CompiledNetwork> compileNetwork(const coredcc::GraphDef &def);

/**
 * A network's last compile, kept from frame to frame so an unchanged network costs nothing (§7, coredcc G5).
 * `error` is not ok when the network can't be drawn; `compiled` holds the result otherwise.
 */
struct KeptNetwork {
  /** Whether `view` and `hash` are what the result was made from: false before the first update, and when
   * the network had no output or couldn't be flattened. */
  bool hasView = false;
  coredcc::FlatGraph view;
  coredcc::Hash128 hash;
  coredcc::Status error;
  CompiledNetwork compiled;
};

/** What updateNetwork did. */
enum class NetworkUpdate {
  /** The view is current (FlatGraph::current): nothing flattened, nothing made. */
  Kept,
  /** Flattened again with the same structure hash: the values and notes made again, the text kept. */
  Refilled,
  /** Compiled: the text made again, or the network refused. */
  Compiled,
};

/** Brings @p kept up to date with @p def, doing as little as its change needs. */
NetworkUpdate updateNetwork(const coredcc::GraphDef &def, KeptNetwork *kept);

} // namespace forgedcc::render::network
