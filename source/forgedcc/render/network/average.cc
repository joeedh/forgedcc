/* What a network's base color and emission are on average (docs/plans/2026-12-24-bounced-light.md, section 3): a
 * constant or an image, else unknown. Only bounced light reads them; no program and no value depends on them. */
#include "forgedcc/render/network/internal.h"

#include <algorithm>
#include <cstring>

namespace forgedcc::render::network::detail {

namespace {

using coredcc::GraphValue;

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

AverageColor constant(double r, double g, double b)
{
  AverageColor c;
  c.known = true;
  c.color = {float(r), float(g), float(b)};
  return c;
}

AverageColor averageColor(const FlatGraph &view, const Layout &layout, const FlatNode &n, const char *key)
{
  const FlatInput *in = inputNamed(n, key);
  if (in != nullptr && in->state == FlatInput::State::Value && in->value.type() == GraphValue::Type::Vec3) {
    const auto &v = in->value.components();
    return constant(v[0], v[1], v[2]);
  }
  /* A link that converts, from a number to a color say, isn't followed. */
  if (in == nullptr || in->state != FlatInput::State::Linked || in->chain.size() > 1 || in->output != 0) {
    return AverageColor();
  }
  const FlatNode &from = view.nodes[in->node];
  const int color = paramIndex(from, "color");
  if (isType(from, renderkit::kShaderRgbNode) && color >= 0) {
    const coredcc::PropValue &v = from.params[color].value;
    return constant(v.component(0), v.component(1), v.component(2));
  }
  if (isType(from, renderkit::kShaderImageTextureNode)) {
    const int image = layout.imageAt[in->node];
    /* Without an image the node gives magenta. */
    AverageColor c = image < 0 ? constant(1.0, 0.0, 1.0) : constant(1.0, 1.0, 1.0);
    c.image = image;
    return c;
  }
  return AverageColor();
}

} // namespace

void findAverages(const FlatGraph &view, const Layout &layout, CompiledNetwork *out)
{
  out->averageBaseColor = AverageColor();
  out->averageEmission = AverageColor();
  if (view.roots.size() != 1) {
    return;
  }
  const FlatInput *surface = inputNamed(view.nodes[view.roots[0]], "surface");
  if (surface == nullptr || surface->state != FlatInput::State::Linked ||
      !isType(view.nodes[surface->node], renderkit::kShaderPrincipledNode))
  {
    return;
  }
  const FlatNode &principled = view.nodes[surface->node];
  out->averageBaseColor = averageColor(view, layout, principled, "baseColor");
  const FlatInput *strength = inputNamed(principled, "emissionStrength");
  if (strength == nullptr || strength->state != FlatInput::State::Value ||
      strength->value.type() != GraphValue::Type::Float)
  {
    return;
  }
  const float bright = (std::max)(0.0f, float(strength->value.asFloat()));
  AverageColor glow = bright > 0.0f ? averageColor(view, layout, principled, "emission") : constant(0.0, 0.0, 0.0);
  /* As principled() in nodes.slang: the color from 0 to 1, then the strength. */
  for (int c = 0; c < 3; c++) {
    glow.color[c] = (std::min)(1.0f, (std::max)(0.0f, glow.color[c])) * bright;
  }
  out->averageEmission = glow;
}

} // namespace forgedcc::render::network::detail
