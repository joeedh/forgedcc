#include "forgedcc/render/world.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace forgedcc::render {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::Map;

namespace {

#if defined(__clang__)
#define FORGEDCC_PRINTF(f, a) __attribute__((format(printf, f, a)))
#else
#define FORGEDCC_PRINTF(f, a)
#endif

/* An InvalidArgument Status, with printf formatting. */
FORGEDCC_PRINTF(1, 2) Status invalid(const char *format, ...)
{
  char buf[256];
  va_list args;
  va_start(args, format);
  vsnprintf(buf, sizeof(buf), format, args);
  va_end(args);
  return Status::error(StatusCode::InvalidArgument, buf);
}

bool finite3(const float3 &v)
{
  return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

bool inside(const litestl::util::Vector<Range> &ranges, size_t size)
{
  for (const Range &r : ranges) {
    if (uint64_t(r.first) + r.count > size) {
      return false;
    }
  }
  return true;
}

} // namespace

void RenderMesh::computeBounds()
{
  bounds = Bounds3f();
  for (uint32_t v = 0; v < vertexCount(); v++) {
    bounds.add(position(v));
  }
}

const RenderUvSet *RenderMesh::findUvSet(const litestl::util::string &name) const
{
  for (const RenderUvSet &s : uvSets) {
    if (s.name == name) {
      return &s;
    }
  }
  return nullptr;
}

Status RenderMesh::validate() const
{
  const unsigned long long mid = id;
  if (positions.size() % 3 != 0) {
    return invalid("mesh %llu: %zu position floats, not whole vertices", mid, positions.size());
  }
  if (normals.size() != positions.size()) {
    return invalid("mesh %llu: %zu normal floats for %zu position floats", mid, normals.size(), positions.size());
  }
  if (indices.size() % 3 != 0) {
    return invalid("mesh %llu: %zu indices, not whole triangles", mid, indices.size());
  }
  const uint32_t n = vertexCount();
  for (int i = 0; i < int(indices.size()); i++) {
    if (indices[i] >= n) {
      return invalid("mesh %llu: index %d is %u, past its %u vertices", mid, i, indices[i], n);
    }
  }
  if (parts.size() > size_t(kMaxMeshParts)) {
    return invalid("mesh %llu: %zu parts, more than %d", mid, parts.size(), kMaxMeshParts);
  }
  uint64_t end = 0;
  for (int i = 0; i < int(parts.size()); i++) {
    if (parts[i].firstIndex != end || parts[i].indexCount % 3 != 0) {
      return invalid("mesh %llu: part %d is %u indices from %u: it needs whole triangles from %llu", mid, i,
                     parts[i].indexCount, parts[i].firstIndex, (unsigned long long)end);
    }
    end += parts[i].indexCount;
  }
  if (parts.size() > 0 && end != indices.size()) {
    return invalid("mesh %llu: its parts are %llu indices, of %zu", mid, (unsigned long long)end, indices.size());
  }
  if (sides.size() != (spaces.size() > 0 ? size_t(n) * 2 : 0)) {
    return invalid("mesh %llu: %zu side numbers for %u vertices", mid, sides.size(), n);
  }
  for (uint32_t s : sides) {
    if (s >= spaces.size()) {
      return invalid("mesh %llu: a side's space is %u, of %zu", mid, s, spaces.size());
    }
  }
  for (uint32_t v = 0; v < n; v++) {
    const float3 p = position(v);
    const float3 nv = normal(v);
    if (!finite3(p) || !finite3(nv)) {
      return invalid("mesh %llu: vertex %u isn't finite", mid, v);
    }
    if (std::fabs(nv.dot(nv) - 1.0f) > 1e-4f) {
      return invalid("mesh %llu: vertex %u's normal isn't unit length", mid, v);
    }
    if (!bounds.contains(p)) {
      return invalid("mesh %llu: vertex %u is outside its bounds (call computeBounds)", mid, v);
    }
  }
  for (const RenderUvSet &s : uvSets) {
    if (s.uvs.size() != size_t(n) * 2) {
      return invalid("mesh %llu: UV set '%s' has %zu floats for %u vertices", mid, s.name.c_str(), s.uvs.size(), n);
    }
    for (float f : s.uvs) {
      if (!std::isfinite(f)) {
        return invalid("mesh %llu: UV set '%s' isn't finite", mid, s.name.c_str());
      }
    }
    if (findUvSet(s.name) != &s) {
      return invalid("mesh %llu: two UV sets are called '%s'", mid, s.name.c_str());
    }
  }
  if (!inside(changedVertices, n) || !inside(changedIndices, indices.size())) {
    return invalid("mesh %llu: a changed range runs past the arrays", mid);
  }
  return Status();
}

float3 scatterDistanceOf(const float3 &radius, float scale)
{
  constexpr float kOverFourPi = float(1.0 / (4.0 * 3.14159265358979323846));
  const float s = (scale > 0.0f ? scale : 0.0f) * kOverFourPi;
  float3 d;
  for (int c = 0; c < 3; c++) {
    const float v = (radius[c] > 0.0f ? radius[c] : 0.0f) * s;
    d[c] = v > 1e-6f ? v : 1e-6f;
  }
  return d;
}

Status RenderMaterial::validate() const
{
  if (!finite3(baseColor) || !finite3(emission) || !std::isfinite(metallic) || !std::isfinite(roughness) ||
      !std::isfinite(subsurface) || !finite3(scatterDistance)) {
    return invalid("a material value isn't finite");
  }
  if (subsurface < 0.0f || subsurface > 1.0f) {
    return invalid("subsurface goes from 0 to 1 (%g)", double(subsurface));
  }
  for (int i = 0; i < 3; i++) {
    if (!(scatterDistance[i] >= 1e-6f)) {
      return invalid("a scattering distance is under 1 µm (%g)", double(scatterDistance[i]));
    }
  }
  for (int i = 0; i < 3; i++) {
    if (baseColor[i] < 0.0f || emission[i] < 0.0f) {
      return invalid("a material color is negative");
    }
  }
  if (metallic < 0.0f || metallic > 1.0f || roughness < 0.0f || roughness > 1.0f) {
    return invalid("metallic and roughness go from 0 to 1 (%g, %g)", double(metallic), double(roughness));
  }
  return Status();
}

Status RenderCamera::validate() const
{
  if (!world.finite()) {
    return invalid("the camera's matrix isn't finite");
  }
  if (!(nearClip > 0.0) || !(farClip > nearClip) || !std::isfinite(farClip)) {
    return invalid("the camera needs 0 < near < far (%g, %g)", nearClip, farClip);
  }
  if (projection == Projection::Perspective && !(fovY > 0.0 && fovY < 3.14159265358979)) {
    return invalid("the camera's field of view is %g radians, outside (0, pi)", fovY);
  }
  if (projection == Projection::Orthographic && !(orthoHeight > 0.0 && std::isfinite(orthoHeight))) {
    return invalid("the orthographic camera's height is %g", orthoHeight);
  }
  return Status();
}

double PointLight::radiantIntensity() const
{
  constexpr double kPi = 3.14159265358979323846;
  const float3 n = right.cross(up);
  switch (shape) {
    case LightShape::Point:
      break;
    case LightShape::Rectangle:
      return double(intensity) * 4.0 * std::sqrt(double(n.dot(n)));
    case LightShape::Disc:
      return double(intensity) * kPi * std::sqrt(double(n.dot(n)));
    case LightShape::Sphere:
      return double(intensity) * kPi * double(radius) * double(radius);
  }
  return intensity;
}

Status RenderLights::validate() const
{
  if (!finite3(sun.direction) || sun.direction.dot(sun.direction) == 0.0f) {
    return invalid("the sun's direction is zero or not finite");
  }
  if (!finite3(sun.color) || !std::isfinite(sun.intensity) || sun.intensity < 0.0f) {
    return invalid("the sun's color or intensity isn't finite and positive");
  }
  if (!(sun.angle >= 0.0f && sun.angle <= 1.0f)) {
    return invalid("the sun's angle is %g radians, outside 0 to 1", double(sun.angle));
  }
  if (int(points.size()) > kMaxPointLights) {
    return invalid("%zu point lights, more than %d", points.size(), kMaxPointLights);
  }
  for (const PointLight &p : points) {
    const bool ok = std::isfinite(p.position[0]) && std::isfinite(p.position[1]) && std::isfinite(p.position[2]);
    if (!ok || !finite3(p.color) || !std::isfinite(p.intensity) || p.intensity < 0.0f) {
      return invalid("a point light isn't finite and positive");
    }
    if (p.shape == LightShape::Rectangle || p.shape == LightShape::Disc) {
      const float3 n = p.right.cross(p.up);
      if (!finite3(p.right) || !finite3(p.up) || !(n.dot(n) > 0.0f) || p.spotAngle != 0.0f) {
        return invalid("a panel light has no size, or a cone");
      }
    }
    if (p.shape == LightShape::Sphere && !(p.radius > 0.0f && std::isfinite(p.radius))) {
      return invalid("a sphere light's radius is %g", double(p.radius));
    }
    if (!(p.spotAngle >= 0.0f && p.spotAngle <= 3.1415928f && p.spotBlend >= 0.0f && p.spotBlend <= 1.0f) ||
        (p.spotAngle > 0.0f && !(std::fabs(p.direction.dot(p.direction) - 1.0f) < 1e-3f)))
    {
      return invalid("a spot light's cone or direction is out of range");
    }
  }
  const Environment &e = environment;
  if (!finite3(e.color) || !std::isfinite(e.intensity) || e.intensity < 0.0f) {
    return invalid("the environment's color or intensity isn't finite and positive");
  }
  if (e.kind == EnvironmentKind::Image) {
    if (e.width == 0 || e.height == 0 || e.image.size() != size_t(e.width) * e.height * 3) {
      return invalid("the environment image has %zu floats for %ux%u rgb", e.image.size(), e.width, e.height);
    }
  }
  return Status();
}

const RenderMesh *RenderWorld::findMesh(uint64_t id) const
{
  for (const RenderMesh &m : meshes) {
    if (m.id == id) {
      return &m;
    }
  }
  return nullptr;
}

MeshIndex::MeshIndex(const RenderWorld &world)
{
  meshes_.reserve(world.meshes.size());
  for (const RenderMesh &m : world.meshes) {
    meshes_.add(m.id, &m);
  }
  placements_.reserve(world.placements.size());
  for (const RenderPlacements &p : world.placements) {
    placements_.add(p.id, &p);
  }
}

namespace {

/* One of an object's materials: its values, its shader, and the UV sets that the shader reads from @p mesh, if any. */
Status validMaterial(const RenderWorld &w, const RenderObject &o, const RenderMesh *mesh, const RenderMaterial &m)
{
  Status s = m.validate();
  if (!s.ok()) {
    return invalid("object %u: %s", o.id, s.message());
  }
  if (m.shader < -1 || m.shader >= int32_t(w.shaders.size())) {
    return invalid("object %u's shader %d isn't in the world", o.id, int(m.shader));
  }
  for (int k = 0; m.shader >= 0 && k < int(w.shaders[m.shader].uvSets.size()); k++) {
    const litestl::util::string &set = w.shaders[m.shader].uvSets[k];
    if (mesh != nullptr && mesh->findUvSet(set) == nullptr) {
      return invalid("object %u's mesh lacks the UV set '%s' that its shader reads", o.id, set.c_str());
    }
  }
  return Status();
}

/* What object @p o says of its placements: they exist, with their meshes and a material for each part of these. */
Status validPlacements(const RenderWorld &w, const MeshIndex &index, const RenderObject &o)
{
  const RenderPlacements *list = index.placements(o.placements);
  if (list == nullptr) {
    return invalid("object %u's placements %llu aren't in the world", o.id, (unsigned long long)o.placements);
  }
  Status s;
  for (int g = 0; s.ok() && g < int(list->groups.size()); g++) {
    const RenderPlacements::Group &group = list->groups[g];
    const RenderMesh *mesh = index.find(group.mesh);
    if (mesh == nullptr) {
      return invalid("object %u has copies of mesh %llu, which isn't in the world", o.id,
                     (unsigned long long)group.mesh);
    }
    if (o.placementMaterials < 0) {
      s = validMaterial(w, o, mesh, o.material);
      continue;
    }
    const uint64_t first = uint64_t(o.placementMaterials) + group.firstMaterial;
    const uint64_t count = mesh->parts.size() > 0 ? mesh->parts.size() : 1;
    if (first + count > w.partMaterials.size()) {
      return invalid("object %u's copies of mesh %llu have their materials at %llu of %zu", o.id,
                     (unsigned long long)group.mesh, (unsigned long long)first, w.partMaterials.size());
    }
    for (uint64_t k = 0; s.ok() && k < count; k++) {
      s = validMaterial(w, o, mesh, w.partMaterials[int(first + k)]);
    }
  }
  return s;
}

} // namespace

Status RenderPlacements::validate() const
{
  const unsigned long long pid = id;
  const uint32_t copies = copyCount();
  if (rows.size() != size_t(copies) * 12) {
    return invalid("placements %llu: %zu numbers for %u copies", pid, rows.size(), copies);
  }
  /* Whether any exponent is all ones, without a branch: this runs for each number in each frame. */
  uint32_t broken = 0;
  for (const float &f : rows) {
    uint32_t bits;
    memcpy(&bits, &f, 4);
    broken |= uint32_t((bits & 0x7f800000u) == 0x7f800000u);
  }
  if (broken != 0) {
    return invalid("placements %llu: a transform isn't finite", pid);
  }
  Map<uint64_t, uint32_t> keys;
  for (const Group &g : groups) {
    if (g.key == 0 || !keys.add(g.key, 0)) {
      return invalid("placements %llu: a group's key is 0, or another group's", pid);
    }
  }
  uint32_t end = 0;
  for (int i = 0; i < int(clumps.size()); i++) {
    const Clump &c = clumps[i];
    if (c.group >= groups.size() || c.first != end || c.count == 0 || c.count > kMaxClumpCopies) {
      return invalid("placements %llu: clump %d has %u copies from %u, in group %u of %zu", pid, i, c.count, c.first,
                     c.group, groups.size());
    }
    uint32_t &least = *keys.lookup_ptr(groups[int(c.group)].key);
    if (c.number < least) {
      return invalid("placements %llu: clump %d has the number %u in its group, after %u", pid, i, c.number, least - 1);
    }
    least = c.number + 1;
    const bool finite = std::isfinite(c.centre[0]) && std::isfinite(c.centre[1]) && std::isfinite(c.centre[2]);
    if (!finite || c.box.empty() || c.smallest.empty() || !finite3(c.box.min) || !finite3(c.box.max)) {
      return invalid("placements %llu: clump %d has no box, or one that isn't finite", pid, i);
    }
    end += c.count;
  }
  if (end != copies) {
    return invalid("placements %llu: the clumps have %u copies, of %u", pid, end, copies);
  }
  return Status();
}

Status RenderWorld::validate() const
{
  Map<uint64_t, int> meshIds;
  for (int i = 0; i < int(meshes.size()); i++) {
    if (meshes[i].id == 0) {
      return invalid("mesh %d has the id 0", i);
    }
    if (!meshIds.add(meshes[i].id, i)) {
      return invalid("two meshes have the id %llu", (unsigned long long)meshes[i].id);
    }
    Status s = meshes[i].validate();
    if (!s.ok()) {
      return s;
    }
  }
  Map<uint64_t, int> placementIds;
  for (int i = 0; i < int(placements.size()); i++) {
    if (placements[i].id == 0 || !placementIds.add(placements[i].id, i)) {
      return invalid("placements %d have the id 0, or that of others", i);
    }
    Status s = placements[i].validate();
    if (!s.ok()) {
      return s;
    }
  }
  const MeshIndex index(*this);
  Map<uint32_t, int> objectIds;
  for (int i = 0; i < int(objects.size()); i++) {
    const RenderObject &o = objects[i];
    if (o.id == 0) {
      return invalid("object %d has the id 0, which is the background's", i);
    }
    if (!objectIds.add(o.id, i)) {
      return invalid("two objects have the id %u", o.id);
    }
    const RenderMesh *mesh = o.mesh == 0 ? nullptr : index.find(o.mesh);
    if (mesh == nullptr && (o.mesh != 0 || o.placements == 0)) {
      return invalid("object %u's mesh %llu isn't in the world", o.id, (unsigned long long)o.mesh);
    }
    if (!o.world.finite()) {
      return invalid("object %u's matrix isn't finite", o.id);
    }
    Status s = validMaterial(*this, o, mesh, o.material);
    const size_t parts = mesh == nullptr ? 0 : mesh->parts.size();
    if (s.ok() && (o.partMaterials < -1 ||
                   (o.partMaterials >= 0 &&
                    (parts == 0 || uint64_t(o.partMaterials) + parts > partMaterials.size()))))
    {
      return invalid("object %u's materials start at %d of %zu, for a mesh of %zu parts", o.id, int(o.partMaterials),
                     partMaterials.size(), parts);
    }
    for (int k = 0; s.ok() && o.partMaterials >= 0 && k < int(parts); k++) {
      s = validMaterial(*this, o, mesh, partMaterials[o.partMaterials + k]);
    }
    if (s.ok() && o.placementMaterials < -1) {
      return invalid("object %u's copies have their materials at %d", o.id, int(o.placementMaterials));
    }
    if (s.ok() && o.placements != 0) {
      s = validPlacements(*this, index, o);
    }
    if (!s.ok()) {
      return s;
    }
  }
  for (int i = 0; i < int(shaders.size()); i++) {
    if (shaders[i].values.size() % 4 != 0) {
      return invalid("shader %d has %d values: they are whole float4s", i, int(shaders[i].values.size()));
    }
    if (shaders[i].uvSets.size() > kMaxUvSets) {
      return invalid("shader %d reads %d UV sets: at most %d", i, int(shaders[i].uvSets.size()), kMaxUvSets);
    }
  }
  Status s = camera.validate();
  if (!s.ok()) {
    return s;
  }
  return lights.validate();
}

Bounds3d RenderWorld::bounds() const
{
  Bounds3d all;
  const MeshIndex index(*this);
  for (const RenderObject &o : objects) {
    if (!o.visible) {
      continue;
    }
    const Bounds3d b = objectBounds(index, o);
    if (!b.empty()) {
      all.add(b.min);
      all.add(b.max);
    }
  }
  return all;
}

Bounds3d objectBounds(const MeshIndex &index, const RenderObject &o)
{
  Bounds3d all;
  forEachPlaced(index, o, [&](const Placed &p) {
    const Bounds3d b = p.bounds();
    if (!b.empty()) {
      all.add(b.min);
      all.add(b.max);
    }
  });
  return all;
}

bool hasCopies(const RenderWorld &world)
{
  for (const RenderObject &o : world.objects) {
    if (o.visible && o.placements != 0) {
      return true;
    }
  }
  return false;
}

uint64_t tracedTriangles(const RenderWorld &world, const MeshIndex &index)
{
  uint64_t count = 0;
  Map<uint64_t, bool> copied;
  for (const RenderObject &o : world.objects) {
    if (!o.visible) {
      continue;
    }
    /* By clumps: a list that the cut view shortened can have groups without any. */
    forEachPlaced(index, o, [&](const Placed &p) {
      if (p.clump != nullptr) {
        if (copied.contains(p.mesh->id)) {
          return;
        }
        copied.insert(p.mesh->id, true);
      }
      count += p.mesh->triangleCount();
    });
  }
  return count;
}

Bounds3d RenderWorld::sceneBounds() const
{
  return whole.empty() ? bounds() : whole;
}

Bounds3d worldBounds(const Bounds3f &local, const Mat4d &world)
{
  if (local.empty()) {
    return Bounds3d();
  }
  /* Arvo (Graphics Gems, 1990): each output axis is the translation plus, per input axis, the
   * smaller and the larger of the matrix element times that axis's min and max. */
  Bounds3d r;
  for (int row = 0; row < 3; row++) {
    r.min[row] = r.max[row] = world.at(row, 3);
    for (int c = 0; c < 3; c++) {
      const double a = world.at(row, c) * double(local.min[c]);
      const double b = world.at(row, c) * double(local.max[c]);
      r.min[row] += a < b ? a : b;
      r.max[row] += a < b ? b : a;
    }
  }
  return r;
}

} // namespace forgedcc::render
