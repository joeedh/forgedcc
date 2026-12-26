#pragma once

/* The compiler's parts (render/network/compile.h): what they share. Not for use outside render/network/. */

#include "forgedcc/render/network/compile.h"

#include "renderkit/renderkit.h"

#include "coredcc/graph/flat.h"

namespace forgedcc::render::network::detail {

using coredcc::FlatGraph;
using coredcc::FlatInput;
using coredcc::FlatNode;
using coredcc::Result;
using coredcc::SocketType;
using coredcc::Status;
using litestl::util::string;
using litestl::util::Vector;

/* The ramp's block in the values: a count, 32 stops of (position, r, g, b), their alphas four to a float4. */
inline constexpr int kRampFloat4s = 1 + renderkit::kMaxRampStops + renderkit::kMaxRampStops / 4;

string format(const char *fmt, ...);
/** An error that sends the material back to its own values. */
Status refused(const string &text);

/* How a socket type's values live in a program: numbers as a float, vec3 and color as a float3. */
enum class Repr { None, Float, Float3, Closure };
Repr reprOf(const SocketType *t);
inline int componentsOf(Repr r)
{
  return r == Repr::Float3 ? 3 : 1;
}

/** `node 12 (Principled BSDF)`, for messages. */
string describe(const FlatNode &n);
/** @p e, of type @p from, as @p to: coredcc's conversion table (graph/socket_type.cc) in Slang. */
Result<string> cast(const string &e, const SocketType *from, const SocketType *to);
/** The Slang that reads @p count floats at float @p offset of the material's values. */
string readValues(int offset, int count);
/** The index of @p n's param named @p name, or -1. */
int paramIndex(const FlatNode &n, const char *name);

/* The Image Texture nodes behind a Normal Map's Color; the first one's projection gives the directions. */
struct Relief {
  Vector<int> images;
  /** Whether Color comes straight from the first one's Color. */
  bool direct = false;
  /** Whether a Principled node asks what the image's mipmaps averaged away (Layout::lostAt). */
  bool lost = false;
};

/* The nodes behind a Bump's Height that are written again for each of the four places it is read at, in the view's order:
 * those that depend on the place on the surface. A Normal Map or another Bump behind it doesn't. */
struct Heights {
  Vector<int> nodes;
  /** Those among them that read an image. The step is at least a texel of the finest one. */
  Vector<int> images;
};

/* Where each value the program reads starts, in floats from the material's first; -1 where none. */
struct Layout {
  Vector<Vector<int>> inputAt;
  Vector<Vector<int>> paramAt;
  /** By node: the binding of an Image Texture node's image, or -1 when it has none. */
  Vector<int> imageAt;
  /** By node: which of CompiledNetwork::uvSets a UV Map node reads, or -1. */
  Vector<int> uvAt;
  /** By node: for an Image Texture node with an image that projects Flat with Vector unlinked, which of
   * CompiledNetwork::uvSets it reads (the active set, ""), or -1. */
  Vector<int> imageUvAt;
  /** By node: what a Normal Map node reads. */
  Vector<Relief> reliefAt;
  /** By node: what a Bump node reads. */
  Vector<Heights> heightsAt;
  /** By node: for a Principled node, the Normal Map node whose averaged relief makes it rougher, or -1. */
  Vector<int> lostAt;
};

/** Lays out the view's values in the order of FlatGraph::values(), and writes them with the notes they give. */
Status layOut(const FlatGraph &view, Layout *layout, CompiledNetwork *out);
/** Works out the averages of @p view (CompiledNetwork::averageBaseColor and averageEmission); layOut calls it. */
void findAverages(const FlatGraph &view, const Layout &layout, CompiledNetwork *out);
/** Whether a Principled node of @p view scatters: its Subsurface linked, or above 0 (CompiledNetwork::scatters). */
bool viewScatters(const FlatGraph &view);
/** Fills in Layout::reliefAt, heightsAt and lostAt, marks the images read as numbers, and adds the notes; layOut calls it. */
void findRelief(const FlatGraph &view, Layout *layout, CompiledNetwork *out);
/** Whether something is linked to the Normal of a Principled or a Bump node. */
bool normalLinked(const FlatNode &n);
/** The module that the text of @p view imports: `bump` with a Bump node, which brings `relief`; `relief` with a Normal
 * Map or a linked Normal; else `nodes`. */
const char *moduleOf(const FlatGraph &view);
/** The body of `litAt`, after `b` (the material's first float4) is declared. */
Result<string> emitBody(const FlatGraph &view, const Layout &layout, const Vector<NetworkImage> &images);

} // namespace forgedcc::render::network::detail
