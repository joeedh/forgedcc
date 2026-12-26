/* What a Normal Map node reads (docs/plans/2026-12-26-normal-and-height-maps.md, section 3). A color doesn't say which way
 * its image lies, so its Color is followed back to the Image Texture nodes behind it, and the first one's projection gives
 * the directions. The notes are made with the values, so a refill makes them again. */
#include "forgedcc/render/network/internal.h"

#include <cstring>

namespace forgedcc::render::network::detail {

namespace {

bool isType(const FlatNode &n, const char *type)
{
  return strcmp(n.typeName.c_str(), type) == 0;
}

const FlatInput *inputNamed(const FlatNode &n, const char *key)
{
  for (const FlatInput &in : n.inputs) {
    if (strcmp(in.key.c_str(), key) == 0) {
      return &in;
    }
  }
  return nullptr;
}

bool has(const Vector<int> &list, int v)
{
  for (int have : list) {
    if (have == v) {
      return true;
    }
  }
  return false;
}

/* The Image Texture nodes behind @p node, each once, in the order of the inputs. */
void imagesBehind(const FlatGraph &view, int node, Vector<int> *seen, Vector<int> *found)
{
  if (has(*seen, node)) {
    return;
  }
  seen->append(node);
  const FlatNode &n = view.nodes[node];
  if (isType(n, renderkit::kShaderImageTextureNode)) {
    found->append(node);
    return;
  }
  for (const FlatInput &in : n.inputs) {
    /* A mask in Mix Color's Factor says nothing of the relief. */
    const bool mask = isType(n, renderkit::kShaderMixColorNode) && strcmp(in.key.c_str(), "factor") == 0;
    if (in.state == FlatInput::State::Linked && !mask) {
      imagesBehind(view, in.node, seen, found);
    }
  }
}

/* Whether input @p key of the nodes @p a and @p b reads the same: both nothing, one output, or one UV set. */
bool sameInput(const FlatGraph &view, const Layout &layout, int a, int b, const char *key)
{
  const FlatInput *p = inputNamed(view.nodes[a], key), *q = inputNamed(view.nodes[b], key);
  const bool linkedA = p != nullptr && p->state == FlatInput::State::Linked;
  const bool linkedB = q != nullptr && q->state == FlatInput::State::Linked;
  if (!linkedA || !linkedB) {
    return linkedA == linkedB;
  }
  const int uv = layout.uvAt[p->node];
  return (p->node == q->node && p->output == q->output) || (uv >= 0 && uv == layout.uvAt[q->node]);
}

int projectionOf(const FlatNode &n)
{
  const int k = paramIndex(n, "projection");
  return k < 0 ? 0 : int(n.params[k].value.asEnum());
}

bool sameLie(const FlatGraph &view, const Layout &layout, int a, int b)
{
  const int projection = projectionOf(view.nodes[a]);
  return projection == projectionOf(view.nodes[b]) && sameInput(view, layout, a, b, "vector") &&
         (projection != 0 || sameInput(view, layout, a, b, "normal"));
}

} // namespace

bool viewHasRelief(const FlatGraph &view)
{
  for (const FlatNode &n : view.nodes) {
    if (isType(n, renderkit::kShaderNormalMapNode) || (isType(n, renderkit::kShaderPrincipledNode) && normalLinked(n))) {
      return true;
    }
  }
  return false;
}

bool normalLinked(const FlatNode &principled)
{
  const FlatInput *in = inputNamed(principled, "normal");
  return in != nullptr && (in->state == FlatInput::State::Linked || in->state == FlatInput::State::RootInterface);
}

void findRelief(const FlatGraph &view, Layout *layout, CompiledNetwork *out)
{
  for (int i = 0; i < int(view.nodes.size()); i++) {
    layout->reliefAt.append(Relief());
    const FlatNode &n = view.nodes[i];
    if (!isType(n, renderkit::kShaderNormalMapNode)) {
      continue;
    }
    Relief &r = layout->reliefAt.last();
    const FlatInput *color = inputNamed(n, "color");
    if (color != nullptr && color->state == FlatInput::State::Linked) {
      Vector<int> seen;
      imagesBehind(view, color->node, &seen, &r.images);
      r.direct = r.images.size() == 1 && r.images[0] == color->node && color->output == 0 && color->chain.size() == 1;
    }
    if (r.images.size() == 0) {
      out->notes.append(format("%s has no Image Texture node behind its Color, so it changes nothing.", describe(n).c_str()));
      continue;
    }
    bool same = true;
    for (int image : r.images) {
      same = same && sameLie(view, *layout, r.images[0], image);
      const int binding = layout->imageAt[image];
      if (binding >= 0) {
        out->images[binding].numbersFor = describe(n);
      }
    }
    if (!same) {
      out->notes.append(format("%s reads images whose projections or Vectors differ. It leans the surface by the directions "
                               "of the first, %s.",
                               describe(n).c_str(), describe(view.nodes[r.images[0]]).c_str()));
    }
  }
}

} // namespace forgedcc::render::network::detail
