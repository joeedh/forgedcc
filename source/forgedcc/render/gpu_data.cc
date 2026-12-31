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

/* Stores a map's matrix for looking points up. A surface square to the light has no slope for the casters' bias, and what is
 * left of that is less than the rounding of the point that is compared: it would shadow itself in specks. So the point is
 * moved to the light by @p rounding, in the world's units. */
void storeLookup(float *dst, const Mat4d &viewProjection, double rounding, double depthSpan)
{
  Mat4d nearer = viewProjection;
  nearer.at(2, 3) += rounding / depthSpan;
  storeRows(dst, nearer);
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

void storeViewProjection(GpuView *g, const ViewMatrices &v)
{
  storeRows(g->viewProj, v.viewProjection);
  Mat4d inverse;
  v.viewProjection.inverted(&inverse);
  storeRows(g->invViewProj, inverse);
}

void storeSunShadow(GpuView *g, const ShadowView &shadow, uint32_t mapSize)
{
  if (shadow.valid && mapSize > 0) {
    storeLookup(g->shadowViewProj, shadow.viewProjection, shadow.rounding, shadow.depthSpan);
    g->shadow[0] = 1.0f;
    g->shadow[1] = 1.0f / float(mapSize);
    g->shadow[3] = shadow.split ? float(mapSize / kSunQuarterSide) / float(mapSize) : 0.0f;
    for (uint32_t i = 0; shadow.split && i < kSunQuarters; i++) {
      const SunQuarter &q = shadow.quarters[i];
      if (q.valid) {
        storeLookup(g->sunQuarters[i], q.viewProjection, shadow.rounding, q.depthSpan);
        continue;
      }
      Mat4d outside;
      outside.at(0, 0) = 0.0;
      outside.at(0, 3) = 2.0;
      storeRows(g->sunQuarters[i], outside);
    }
  }
}

GpuView makeGpuView(const ViewMatrices &v, const RenderLights &lights, const ShadowView &shadow, uint32_t mapSize)
{
  GpuView g;
  memset(&g, 0, sizeof(g));
  storeViewProjection(&g, v);
  /* The eye is the origin. The camera looks down its −z: forward is minus the view matrix's third row. */
  store3(g.forward, float3(-float(v.view.at(2, 0)), -float(v.view.at(2, 1)), -float(v.view.at(2, 2))), 0.0f);
  storeSunShadow(&g, shadow, mapSize);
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
    GpuLight &l = g.points[i];
    store3(l.position, float3(float(rel[0]), float(rel[1]), float(rel[2])), float(int(p.shape)));
    store3(l.radiance, p.color * p.intensity, -1.0f);
    l.right[3] = -1.0f;
    l.up[3] = -2.0f;
    if (p.shape == LightShape::Rectangle || p.shape == LightShape::Disc) {
      store3(l.right, p.right, -1.0f);
      store3(l.up, p.up, -2.0f);
    }
    else if (p.shape == LightShape::Sphere) {
      l.up[0] = p.radius;
    }
    if (p.spotAngle > 0.0f) {
      /* The cosines stay apart, so that a cone without a blend divides by something. */
      const double half = 0.5 * double(p.spotAngle);
      const float outer = float(std::cos(half));
      const float inner = float(std::cos(half * (1.0 - double(p.spotBlend))));
      store3(l.right, p.direction, inner > outer + 1e-6f ? inner : outer + 1e-6f);
      l.up[3] = outer;
    }
  }
  return g;
}

void storeCube(GpuView *g, int light, const CubeShadow &c, uint32_t cube, const double3 &origin, uint32_t size)
{
  GpuLight &l = g->points[light];
  l.radiance[3] = float(cube);
  const double3 rows[3] = {c.x * c.k, c.y * c.k, c.z};
  const double nk = double(size) * c.k;
  const double w[3] = {c.nearDepth, 2.0 / nk, 1.0 / nk};
  for (int r = 0; r < 3; r++) {
    store3(l.toShadow[r], float3(float(rows[r][0]), float(rows[r][1]), float(rows[r][2])), float(w[r]));
  }
  const double3 p = c.position - origin;
  store3(l.shadowOrigin, float3(float(p[0]), float(p[1]), float(p[2])), float(2.0 / double(size)));
}

void storePlace(GpuView *g, int light, const LightPlace &place)
{
  GpuLight &l = g->points[light];
  if (l.position[3] == float(int(LightShape::Sphere))) {
    l.up[1] = place.normalZ;
    l.up[2] = place.normalTurn;
  }
}

void storeShading(GpuView *g, const RenderShading &s, const double3 &origin)
{
  store3(g->origin, float3(float(origin[0]), float(origin[1]), float(origin[2])), 0.0f);
  const float sum = s.luminance[0] + s.luminance[1] + s.luminance[2];
  const float k = sum > 0.0f ? 1.0f / sum : 0.0f;
  g->shading[0] = s.exposure;
  g->shading[1] = s.luminance[0] * k;
  g->shading[2] = s.luminance[1] * k;
  g->shading[3] = s.luminance[2] * k;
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

void storeBouncedLight(GpuView *g, uint32_t width, uint32_t height)
{
  g->irradiance[0][3] = float(width);
  g->irradiance[1][3] = float(height);
}

void storeEnvironmentPlace(GpuView *g, const EnvironmentPlace &place, float intensity, const ShadowView &shadow)
{
  const double3 d = place.toward, e = place.light * double(intensity);
  store3(g->environmentToward, float3(float(d[0]), float(d[1]), float(d[2])), shadow.valid ? 1.0f : 0.0f);
  store3(g->environmentLight, float3(float(e[0]), float(e[1]), float(e[2])), 0.0f);
  if (shadow.valid) {
    storeLookup(g->environmentViewProj, shadow.viewProjection, shadow.rounding, shadow.depthSpan);
  }
}

GpuObject makeGpuObject(const RenderObject &o, const double3 &origin, uint32_t valuesStart)
{
  GpuObject g;
  memset(&g, 0, sizeof(g));
  storeRows(g.model, relativeTo(o.world, origin));
  storeRows(g.normalMatrix, normalMatrix(o.world));
  g.id[0] = o.id;
  storeMaterial(&g, o.material, valuesStart);
  return g;
}

GpuObject makeGpuClump(const RenderObject &o, const RenderPlacements::Clump &c, const RenderPlacements::Group &group,
                       const double3 &origin, uint32_t firstTransform)
{
  GpuObject g;
  memset(&g, 0, sizeof(g));
  storeRows(g.model, relativeTo(o.world * Mat4d::translation(c.centre), origin));
  storeRows(g.normalMatrix, cofactorMatrix(o.world, group.mirrored));
  /* Directions don't use the last column (ObjectData in frame.slang). */
  for (int k = 0; k < 3; k++) {
    g.normalMatrix[k * 4 + 3] = group.objectSpace ? float(c.centre[k]) : 0.0f;
  }
  g.normalMatrix[15] = group.objectSpace ? 1.0f : 0.0f;
  g.id[0] = o.id;
  g.id[3] = firstTransform + 1;
  storeMaterial(&g, o.material, 0);
  return g;
}

void storeMaterial(GpuObject *g, const RenderMaterial &m, uint32_t valuesStart)
{
  store3(g->baseColorMetallic, m.baseColor, m.metallic);
  store3(g->emissionRoughness, m.emission, m.roughness);
  g->id[1] = valuesStart;
}

} // namespace forgedcc::render
