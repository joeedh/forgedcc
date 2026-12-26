#pragma once

/** \file
 * What a triangle reflects and gives off, as gathered light sees it: matt, with one color.
 */

#include "forgedcc/render/world.h"

namespace forgedcc::render::gather {

/** The material that triangle @p triangle of @p mesh is drawn with in object @p object (an index in
 * RenderWorld::objects), whose mesh it is: that of the triangle's part if the object has a material for each part. */
const RenderMaterial &materialOfTriangle(const RenderWorld &world, uint32_t object, const RenderMesh &mesh,
                                         uint32_t triangle);

/** The same for a copy whose object has materials for its groups, from row @p first of RenderWorld::partMaterials on. */
const RenderMaterial &materialOfCopy(const RenderWorld &world, uint32_t object, int32_t first, const RenderMesh &mesh,
                                     uint32_t triangle);

struct Surface {
  /** The base color, 0 to 1. */
  float3 reflects{0.0f, 0.0f, 0.0f};
  /** Radiance, with the exposure, as the GPU has it. */
  float3 glows{0.0f, 0.0f, 0.0f};
  /** The mean of `glows`; 0 for most. */
  float glow = 0.0f;
};

/**
 * What the world's shading networks reflect and give off on average: RenderShader::averageBaseColor and averageEmission,
 * with the means of their images. An image's mean is that of at most 65,536 of its pixels, evenly spread; one without
 * pixels is magenta, as it is drawn.
 */
class NetworkColors {
public:
  struct Entry {
    bool knownBase = false, knownEmission = false;
    float3 base{0.0f, 0.0f, 0.0f}, emission{0.0f, 0.0f, 0.0f};
  };

  explicit NetworkColors(const RenderWorld &world);
  const Entry *of(const RenderMaterial &material) const
  {
    return material.shader >= 0 && material.shader < int32_t(entries_.size()) ? &entries_[material.shader] : nullptr;
  }

private:
  litestl::util::Vector<Entry> entries_;
};

/** A material drawn with a shading network has its averages where they are known, else its own values. */
Surface surfaceOf(const RenderWorld &world, const NetworkColors &networks, const RenderMaterial &material);

} // namespace forgedcc::render::gather
