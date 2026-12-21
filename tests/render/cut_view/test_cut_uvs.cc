/* A box colored by its UVs, cut across (C4b stage 4a): what is left of it shows what the whole box shows there, since the
 * cut works out the UVs of the vertices it makes. */
#include "parts.h"
#include "../uv_layouts.h"

#include "coredcc/api/resolve.h"
#include "coredcc/graph/def.h"
#include "coredcc/graph/provider.h"

#include "renderkit/renderkit.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace cutview {

void testUvs()
{
  Host h;
  if (!add(h, box("Wall", {0, 0, 0}, {4, 1, 2})) || !paint(h, "Wall", 0.0, 0.0, 0.0) || !addNetwork(h, "Wall")) {
    CHECK(false);
    return;
  }
  uvtest::Block *wall = uvtest::blockNamed(h, "Wall");
  if (!CHECK(wall != nullptr) || !CHECK(uvtest::writeLayout(*wall, "Map", uvtest::byPosition([](double x, double, double z) {
        return uvtest::float2(float(0.05 + 0.2 * x + 0.05 * z), float(0.9 - 0.4 * z));
      }))))
  {
    return;
  }
  coredcc::GraphDef *net = nullptr;
  const coredcc::Library &lib = *h.context().library();
  lib.forEach([&](coredcc::BlockHandle b, const coredcc::Datablock &) {
    if (renderkit::materialOf(lib, b) != nullptr) {
      net = coredcc::graphDefOf(*h.context().library(), renderkit::materialNetwork(lib, b));
    }
  });
  if (!CHECK(net != nullptr)) {
    return;
  }
  coredcc::NodeId principled;
  net->forEachNode([&](const coredcc::GraphNode &n) {
    principled = strcmp(n.typeName().c_str(), renderkit::kShaderPrincipledNode) == 0 ? n.id() : principled;
  });
  const coredcc::NodeId map = *net->addNode(renderkit::kShaderUvMapNode);
  checkOk(net->setParam(map, "set", coredcc::PropValue::ofString("Map")), "the set");
  checkOk(net->link({map, "uv"}, {principled, "emission"}).status(), "the link");
  checkOk(net->setLiteral(principled, "emissionStrength", coredcc::PropValue::ofFloat(50000.0)), "the strength"); /* in nits, so that it shows */

  RenderSettings s = dataSettings(160, 80);
  s.view = "front";
  const RenderResult whole = draw(h, s, "whole");
  CHECK(s.cutAt("right", 2.3).ok());
  const RenderResult half = draw(h, s, "cut");
  printWarnings("whole", whole);
  printWarnings("cut", half);
  CHECK(whole.warningCount() == 0 && half.warningCount() == 0);
  int same = 0, gone = 0, worst = 0, least = 255, most = 0;
  for (int y = 0; y < 80; y++) {
    for (int x = 0; x < 160; x++) {
      if (whole.idAt(x, y) == 0) {
        continue;
      }
      if (half.idAt(x, y) == 0) {
        gone++;
        continue;
      }
      same++;
      for (int c = 0; c < 3; c++) {
        worst = std::max(worst, std::abs(channel(whole, x, y, c) - channel(half, x, y, c)));
      }
      least = std::min(least, channel(half, x, y, 0));
      most = std::max(most, channel(half, x, y, 0));
    }
  }
  printf("%d pixels kept, %d left out; red from %d to %d; the most a kept pixel differs: %d of 255\n", same, gone, least,
         most, worst);
  /* 2.3 of its 4 units are kept; red follows u, so it has to vary for this to say anything. */
  CHECK(std::fabs(double(same) / (same + gone) - 2.3 / 4.0) < 0.02 && most - least > 40 && worst <= 1);
}

} // namespace cutview
