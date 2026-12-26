/* What the nodes with relief read (docs/plans/2026-12-26-normal-and-height-maps.md, sections 3 and 5). A color doesn't say
 * which way its image lies, so a Normal Map's Color is followed back to the Image Texture nodes behind it, and the first
 * one's projection gives the directions. A Bump's Height is followed back to every node that must be written again at
 * other places. The notes are made with the values, so a refill makes them again. */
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

/* Follows a Bump's Height back to the nodes that give another height at another place on the surface. */
class HeightFinder {
public:
  HeightFinder(const FlatGraph &view, const Layout &layout) : view_(view), layout_(layout)
  {
    for (int i = 0; i < int(view.nodes.size()); i++) {
      depends_.append(-1);
      again_.append(false);
      color_.append(false);
    }
  }

  /* @p colors: the images whose color, not only their alpha, is read as a number. */
  Heights find(const FlatInput &height, Vector<int> *colors)
  {
    follow(height);
    Heights found;
    for (int i = 0; i < int(view_.nodes.size()); i++) {
      if (!again_[i]) {
        continue;
      }
      found.nodes.append(i);
      if (isType(view_.nodes[i], renderkit::kShaderImageTextureNode)) {
        found.images.append(i);
        if (color_[i]) {
          colors->append(i);
        }
      }
    }
    return found;
  }

private:
  /* Whether node @p i reads its place on the surface when nothing is linked to Vector. */
  static bool readsPlace(const FlatNode &n)
  {
    const FlatInput *vector = inputNamed(n, "vector");
    return (isType(n, renderkit::kShaderImageTextureNode) || isType(n, renderkit::kShaderNoiseNode)) &&
           (vector == nullptr || vector->state == FlatInput::State::Value);
  }

  /* An Image Texture's Normal only picks the sides, which stay those of the place that isn't moved. */
  static bool moves(const FlatNode &n, const FlatInput &in)
  {
    return in.state == FlatInput::State::Linked &&
           !(isType(n, renderkit::kShaderImageTextureNode) && strcmp(in.key.c_str(), "normal") == 0);
  }

  /* Whether output @p output of node @p i changes from place to place, as far as a Bump is concerned: normals don't. */
  bool dependsOnPlace(int i, int output)
  {
    const FlatNode &n = view_.nodes[i];
    if (isType(n, renderkit::kShaderGeometryNode)) {
      return output != 1;
    }
    if (depends_[i] >= 0) {
      return depends_[i] == 1;
    }
    bool yes = isType(n, renderkit::kShaderUvMapNode) || readsPlace(n);
    if (isType(n, renderkit::kShaderNormalMapNode) || isType(n, renderkit::kShaderBumpNode) ||
        (isType(n, renderkit::kShaderImageTextureNode) && layout_.imageAt[i] < 0))
    {
      yes = false;
    }
    else {
      for (const FlatInput &in : n.inputs) {
        yes = yes || (moves(n, in) && dependsOnPlace(in.node, in.output));
      }
    }
    depends_[i] = yes ? 1 : 0;
    return yes;
  }

  void follow(const FlatInput &in)
  {
    if (in.state != FlatInput::State::Linked || !dependsOnPlace(in.node, in.output)) {
      return;
    }
    color_[in.node] = color_[in.node] || in.output == 0;
    if (again_[in.node]) {
      return;
    }
    again_[in.node] = true;
    const FlatNode &n = view_.nodes[in.node];
    for (const FlatInput &from : n.inputs) {
      if (moves(n, from)) {
        follow(from);
      }
    }
  }

  const FlatGraph &view_;
  const Layout &layout_;
  /* By node: 1 or 0, and -1 while it isn't known. */
  Vector<int> depends_;
  Vector<bool> again_, color_;
};

/* The Normal Map behind the Normal of Principled node @p i, straight or through the Normals of Bumps, whose Color comes
 * straight from an image; else -1. Only then is the color's length that of an average of the image's normals. */
int lostBehind(const FlatGraph &view, const Layout &layout, int i)
{
  const FlatInput *in = inputNamed(view.nodes[i], "normal");
  while (in != nullptr && in->state == FlatInput::State::Linked && in->chain.size() == 1) {
    const FlatNode &from = view.nodes[in->node];
    if (isType(from, renderkit::kShaderNormalMapNode)) {
      return layout.reliefAt[in->node].direct ? in->node : -1;
    }
    in = isType(from, renderkit::kShaderBumpNode) ? inputNamed(from, "normal") : nullptr;
  }
  return -1;
}

} // namespace

const char *moduleOf(const FlatGraph &view)
{
  bool relief = false;
  for (const FlatNode &n : view.nodes) {
    if (isType(n, renderkit::kShaderBumpNode)) {
      return "bump";
    }
    relief = relief || isType(n, renderkit::kShaderNormalMapNode) || (isType(n, renderkit::kShaderPrincipledNode) && normalLinked(n));
  }
  return relief ? "relief" : "nodes";
}

bool normalLinked(const FlatNode &n)
{
  const FlatInput *in = inputNamed(n, "normal");
  return in != nullptr && (in->state == FlatInput::State::Linked || in->state == FlatInput::State::RootInterface);
}

void findRelief(const FlatGraph &view, Layout *layout, CompiledNetwork *out)
{
  for (int i = 0; i < int(view.nodes.size()); i++) {
    layout->reliefAt.append(Relief());
    layout->heightsAt.append(Heights());
    const FlatNode &n = view.nodes[i];
    if (isType(n, renderkit::kShaderBumpNode)) {
      const FlatInput *height = inputNamed(n, "height");
      Vector<int> colors;
      if (height != nullptr) {
        layout->heightsAt.last() = HeightFinder(view, *layout).find(*height, &colors);
      }
      for (int image : colors) {
        out->images[layout->imageAt[image]].numbersFor = describe(n);
      }
      if (layout->heightsAt.last().nodes.size() == 0) {
        out->notes.append(format("%s's Height is the same all over the surface, so it changes nothing.", describe(n).c_str()));
      }
      continue;
    }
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
  for (int i = 0; i < int(view.nodes.size()); i++) {
    const int map = isType(view.nodes[i], renderkit::kShaderPrincipledNode) ? lostBehind(view, *layout, i) : -1;
    layout->lostAt.append(map);
    if (map >= 0) {
      layout->reliefAt[map].lost = true;
    }
  }
}

} // namespace forgedcc::render::network::detail
