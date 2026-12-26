#include "copies.h"

#include "forgedcc/render/testing/meshes.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace copies {

using litestl::util::Vector;

namespace {

Mat4d asFloats(const Mat4d &m)
{
  Mat4d r;
  for (int i = 0; i < 3; i++) {
    for (int k = 0; k < 4; k++) {
      r.at(i, k) = double(float(m.at(i, k)));
    }
  }
  return r;
}

void addMeshes(RenderWorld *w, const CopyModel &model)
{
  for (const RenderMesh &m : model.meshes) {
    if (w->findMesh(m.id) == nullptr) {
      w->meshes.append(m);
    }
  }
}

/* The materials of @p mesh's copies whose own material is @p own. */
std::vector<RenderMaterial> materialsOf(const CopyModel &model, int mesh, int32_t own)
{
  std::vector<RenderMaterial> m = model.materials[size_t(mesh)];
  if (own >= 0) {
    m.assign(m.size(), model.own[size_t(own)]);
  }
  return m;
}

} // namespace

int CopyModel::addMesh(const RenderMesh &mesh, const std::vector<RenderMaterial> &drawnWith)
{
  meshes.push_back(mesh);
  materials.push_back(drawnWith);
  return int(meshes.size()) - 1;
}

bool placementsOf(const CopyModel &model, uint64_t id, RenderPlacements *out, Vector<GroupSource> *sources)
{
  std::vector<CopiedMesh> kinds;
  for (size_t i = 0; i < model.meshes.size(); i++) {
    const RenderMesh &m = model.meshes[i];
    kinds.push_back({m.id, m.id, m.bounds, uint32_t(model.materials[i].size())});
  }
  std::vector<float> rows;
  std::vector<int32_t> meshes, materials;
  for (const CopyModel::Copy &c : model.copies) {
    for (int k = 0; k < 12; k++) {
      rows.push_back(float(c.at.at(k / 4, k % 4)));
    }
    meshes.push_back(c.mesh);
    materials.push_back(c.material);
  }
  const bool ok = rtest::checkOk(makePlacements({rows, meshes, materials, kinds, model.origin}, out, sources),
                                 "making the placements");
  out->id = id;
  out->version = 1;
  return ok;
}

void addCopies(RenderWorld *w, const CopyModel &model, uint32_t id, const Mat4d &world)
{
  addMeshes(w, model);
  Vector<GroupSource> sources;
  RenderPlacements list;
  placementsOf(model, id, &list, &sources);
  w->placements.append(list);
  RenderObject o;
  o.id = id;
  o.source = 1000 + id;
  o.placements = id;
  o.world = world;
  o.placementMaterials = int32_t(w->partMaterials.size());
  for (const GroupSource &s : sources) {
    for (const RenderMaterial &m : materialsOf(model, s.kind, s.material)) {
      w->partMaterials.append(m);
    }
  }
  w->objects.append(o);
}

void addObjects(RenderWorld *w, const CopyModel &model, uint32_t firstId, const Mat4d &world)
{
  addMeshes(w, model);
  for (size_t i = 0; i < model.copies.size(); i++) {
    const CopyModel::Copy &c = model.copies[i];
    RenderObject o;
    o.id = firstId + uint32_t(i);
    o.source = 1000 + o.id;
    o.mesh = model.meshes[size_t(c.mesh)].id;
    /* The list's numbers are floats, so the objects have the same. */
    o.world = world * Mat4d::translation(model.origin) * asFloats(c.at);
    const std::vector<RenderMaterial> materials = materialsOf(model, c.mesh, c.material);
    o.material = materials[0];
    if (materials.size() > 1) {
      o.partMaterials = int32_t(w->partMaterials.size());
      for (const RenderMaterial &m : materials) {
        w->partMaterials.append(m);
      }
    }
    w->objects.append(o);
  }
}

RenderMaterial material(const float3 &color, float metallic, float roughness, int32_t shader)
{
  RenderMaterial m;
  m.baseColor = color;
  m.metallic = metallic;
  m.roughness = roughness;
  m.shader = shader;
  return m;
}

RenderWorld floorWorld(bool pointLight)
{
  RenderWorld w;
  w.meshes.append(testing::makePlane(1, 6, 6));
  w.objects.append(rtest::object(1, 1, Mat4d(), float3(0.5f, 0.5f, 0.5f), 0.0f, 0.8f));
  w.camera.world = lookAt(double3(1.0, -7.5, 4.5), double3(0, 0, 0.6), double3(0, 0, 1));
  w.camera.fovY = 0.75;
  w.lights.sun.direction = float3(0.5f, 0.4f, -1.0f);
  w.lights.environment.color = float3(0.25f, 0.3f, 0.4f);
  if (pointLight) {
    PointLight p;
    p.position = double3(-2.5, -2.0, 3.5);
    p.intensity = 12.0f;
    p.shadowed = true;
    w.lights.points.append(p);
  }
  return w;
}

FrameSettings settings()
{
  FrameSettings s;
  s.width = s.height = 256;
  s.shadowMapSize = 512;
  s.pointShadowSize = 256;
  s.outputs.id = s.outputs.depth = s.outputs.normal = s.outputs.sunMap = true;
  return s;
}

bool draw(Renderer &r, RenderCache &cache, const RenderWorld &w, const FrameSettings &s, FrameOutputs *out)
{
  for (int i = 0; i < 400; i++) {
    if (!rtest::checkOk(r.render(cache, w, s, out), "rendering")) {
      return false;
    }
    if (out->counts.programsPending == 0) {
      rtest::check(out->counts.programsFailed == 0, "the programs work", __LINE__);
      return true;
    }
  }
  rtest::check(false, "the programs are ready", __LINE__);
  return false;
}

bool drawNew(Renderer &r, const RenderWorld &w, const FrameSettings &s, FrameOutputs *out)
{
  RenderCache cache(r.device());
  return rtest::checkOk(w.validate(), "the world") && draw(r, cache, w, s, out);
}

std::string differing(const FrameOutputs &a, const FrameOutputs &b)
{
  struct Pair {
    const char *name;
    const forgedcc::gpu::Readback &a, &b;
  };
  const Pair pairs[] = {{"ids ", a.id, b.id},
                        {"depth ", a.depth, b.depth},
                        {"normals ", a.normal, b.normal},
                        {"sun_map ", a.sunMap, b.sunMap},
                        {"tone_mapped ", a.toneMapped, b.toneMapped}};
  std::string names;
  for (const Pair &p : pairs) {
    if (p.a.data.size() != p.b.data.size() ||
        (p.a.data.size() > 0 && memcmp(p.a.data.data(), p.b.data.data(), p.a.data.size()) != 0))
    {
      names += p.name;
    }
  }
  return names;
}

uint32_t idAt(const FrameOutputs &out, uint32_t x, uint32_t y)
{
  uint32_t id;
  memcpy(&id, out.id.data.data() + (size_t(y) * out.id.width + x) * 4, 4);
  return id;
}

bool Difference::within(double share) const
{
  const double most = share * double(pixels);
  return broken == 0 && ids <= most && depth <= most && normals <= most && colors <= most && map <= most;
}

Difference compare(const FrameOutputs &a, uint32_t id, const FrameOutputs &b, uint32_t firstId, uint32_t count)
{
  Difference d;
  const auto floatAt = [](const forgedcc::gpu::Readback &r, size_t i) {
    float f;
    memcpy(&f, r.data.data() + i * 4, 4);
    return double(f);
  };
  for (uint32_t y = 0; y < a.id.height; y++) {
    for (uint32_t x = 0; x < a.id.width; x++) {
      const uint32_t ia = idAt(a, x, y), ib = idAt(b, x, y);
      const bool copy = ib >= firstId && ib - firstId < count;
      d.pixels += ia == id;
      bool finite = true;
      double normal = 0.0, color = 0.0;
      for (int c = 0; c < 3; c++) {
        const double na = rtest::halfAt(a.normal, x, y, c), ca = rtest::halfAt(a.toneMapped, x, y, c);
        finite = finite && std::isfinite(na) && std::isfinite(ca);
        normal = std::fmax(normal, std::fabs(na - rtest::halfAt(b.normal, x, y, c)));
        color = std::fmax(color, std::fabs(ca - rtest::halfAt(b.toneMapped, x, y, c)));
      }
      d.broken += !finite;
      if (ia != (copy ? id : ib)) {
        d.ids++;
        continue;
      }
      const size_t i = size_t(y) * a.id.width + x;
      const double za = floatAt(a.depth, i), zb = floatAt(b.depth, i);
      const double off = zb > 0.0 ? std::fabs(za - zb) / zb : 0.0;
      d.mostDepth = std::fmax(d.mostDepth, off);
      d.depth += off > 1e-4;
      d.normals += normal > 0.01;
      d.colors += color > 0.01;
    }
  }
  const size_t texels = a.sunMap.data.size() / 4;
  if (texels != b.sunMap.data.size() / 4) {
    d.map = int(texels) + 1;
  }
  for (size_t i = 0; i < texels && i < b.sunMap.data.size() / 4; i++) {
    d.map += std::fabs(floatAt(a.sunMap, i) - floatAt(b.sunMap, i)) > 1e-4;
  }
  return d;
}

} // namespace copies
