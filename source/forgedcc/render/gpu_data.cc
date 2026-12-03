#include "forgedcc/render/gpu_data.h"

#include <cmath>
#include <cstring>

namespace forgedcc::render {

namespace {

void store3(float *dst, const float3 &v, float w)
{
  dst[0] = v[0];
  dst[1] = v[1];
  dst[2] = v[2];
  dst[3] = w;
}

} // namespace

void storeRows(float *dst, const Mat4d &m)
{
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) {
      dst[r * 4 + c] = float(m.at(r, c));
    }
  }
}

GpuView makeGpuView(const ViewMatrices &v, const RenderLights &lights, const ShadowView &shadow, uint32_t mapSize)
{
  GpuView g;
  memset(&g, 0, sizeof(g));
  storeRows(g.viewProj, v.viewProjection);
  Mat4d inverse;
  v.viewProjection.inverted(&inverse);
  storeRows(g.invViewProj, inverse);
  /* The eye is the origin. The camera looks down its −z: forward is minus the view matrix's third row. */
  store3(g.forward, float3(-float(v.view.at(2, 0)), -float(v.view.at(2, 1)), -float(v.view.at(2, 2))), 0.0f);
  if (shadow.valid && mapSize > 0) {
    storeRows(g.shadowViewProj, shadow.viewProjection);
    g.shadow[0] = 1.0f;
    g.shadow[1] = 1.0f / float(mapSize);
  }
  const float3 d = lights.sun.direction;
  const float len = std::sqrt(d.dot(d));
  store3(g.sunToward, float3(-d[0] / len, -d[1] / len, -d[2] / len), 0.0f);
  store3(g.sunRadiance, lights.sun.color * lights.sun.intensity, 0.0f);
  g.environment[0] = lights.environment.intensity;
  const int count = int(lights.points.size()) < kMaxPointLights ? int(lights.points.size()) : kMaxPointLights;
  g.counts[0] = uint32_t(count);
  for (int i = 0; i < count; i++) {
    const PointLight &p = lights.points[i];
    const double3 rel = p.position - v.origin;
    store3(g.points[i].position, float3(float(rel[0]), float(rel[1]), float(rel[2])), 1.0f);
    store3(g.points[i].radiance, p.color * p.intensity, 0.0f);
  }
  return g;
}

void storeEnvironment(GpuView *g, const IrradianceSh &sh, float intensity, uint32_t specularLevels)
{
  g->environment[0] = intensity;
  g->environment[1] = specularLevels > 0 ? float(specularLevels - 1) : 0.0f;
  for (int i = 0; i < 9; i++) {
    for (int k = 0; k < 3; k++) {
      g->irradiance[i][k] = float(sh.c[i][k] * double(intensity));
    }
    g->irradiance[i][3] = 0.0f;
  }
}

GpuObject makeGpuObject(const RenderObject &o, const double3 &origin)
{
  GpuObject g;
  memset(&g, 0, sizeof(g));
  storeRows(g.model, relativeTo(o.world, origin));
  storeRows(g.normalMatrix, normalMatrix(o.world));
  store3(g.baseColorMetallic, o.material.baseColor, o.material.metallic);
  store3(g.emissionRoughness, o.material.emission, o.material.roughness);
  g.id[0] = o.id;
  return g;
}

} // namespace forgedcc::render
