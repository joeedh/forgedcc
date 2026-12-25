#include "forgedcc/render/gather/material.h"

#include <algorithm>

namespace forgedcc::render::gather {

const RenderMaterial &materialOfTriangle(const RenderWorld &world, uint32_t object, uint32_t /*triangle*/)
{
  return world.objects[int(object)].material;
}

Surface surfaceOf(const RenderWorld &world, const RenderMaterial &material)
{
  Surface s;
  for (int k = 0; k < 3; k++) {
    s.reflects[k] = (std::min)(1.0f, (std::max)(0.0f, material.baseColor[k]));
    s.glows[k] = (std::max)(0.0f, material.emission[k]) * world.shading.exposure;
  }
  s.glow = (s.glows[0] + s.glows[1] + s.glows[2]) / 3.0f;
  return s;
}

} // namespace forgedcc::render::gather
