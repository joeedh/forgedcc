#include "maker.h"

#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"

#include <cstdio>
#include <cstdlib>

namespace forgedcc::render::gather {

Maker::Maker()
{
  world.lights.sun.intensity = 0.0f;
  world.lights.environment.color = float3(0.0f, 0.0f, 0.0f);
  box = add(testing::makeBox(1, float3(0.5f, 0.5f, 0.5f)));
}

uint64_t Maker::add(RenderMesh mesh)
{
  mesh.id = world.meshes.size() + 1;
  world.meshes.append(mesh);
  return mesh.id;
}

RenderObject &Maker::put(uint64_t mesh, const Mat4d &place, const float3 &color)
{
  RenderObject o;
  o.id = uint32_t(world.objects.size()) + 1;
  o.mesh = mesh;
  o.world = place;
  o.material.baseColor = color;
  world.objects.append(o);
  return world.objects.last();
}

RenderObject &Maker::slab(const double3 &from, const double3 &to, const float3 &color, const Mat4d &place)
{
  return put(box, place * Mat4d::translation((from + to) * 0.5) * Mat4d::scaling(to - from), color);
}

RenderObject &Maker::sheet(const double3 &from, const double3 &to, bool up, const float3 &color)
{
  const uint64_t mesh = add(testing::makePlane(1, float((to[0] - from[0]) / 2), float((to[1] - from[1]) / 2)));
  const Mat4d turn = up ? Mat4d() : Mat4d::rotation({1.0, 0.0, 0.0}, kPi);
  return put(mesh, Mat4d::translation((from + to) * 0.5) * turn, color);
}

float3 Maker::anyColor()
{
  return float3(float(between(0.1, 0.8)), float(between(0.1, 0.8)), float(between(0.1, 0.8)));
}

void Maker::wall(int axis, const double3 &from, const double3 &to, double a, double b, double low, double high)
{
  const auto part = [&](double start, double end, double bottom, double top) {
    double3 p = from, q = to;
    p[axis] = start;
    q[axis] = end;
    p[2] = bottom;
    q[2] = top;
    slab(p, q, kWall);
  };
  const double in = 0.01, bottom = from[2] - in, top = to[2] + in;
  if (a >= b) {
    part(from[axis], to[axis], bottom, top);
    return;
  }
  part(from[axis], a, bottom, top);
  part(b, to[axis], bottom, top);
  part(a - in, b + in, high, top);
  if (low > from[2]) {
    part(a - in, b + in, bottom, low);
  }
}

PointLight &Maker::lamp(const double3 &place, float intensity)
{
  PointLight l;
  l.position = place;
  l.color = float3(1.0f, 0.85f, 0.65f);
  l.intensity = intensity;
  l.shadowed = true;
  world.lights.points.append(l);
  return world.lights.points.last();
}

void Maker::sky()
{
  world.lights.environment.color = float3(0.8f, 0.95f, 1.2f);
}

void Maker::sun(const float3 &direction)
{
  world.lights.sun.direction = direction;
  world.lights.sun.color = float3(1.0f, 0.95f, 0.85f);
  world.lights.sun.intensity = 12.0f;
}

RenderObject &Maker::glowingPanel(const double3 &middle, double size, float radiance)
{
  RenderObject &o = slab(middle - double3(size / 2, size / 2, 0.01), middle + double3(size / 2, size / 2, 0.01),
                         float3(0.8f, 0.8f, 0.8f));
  o.material.emission = float3(radiance, radiance, radiance);
  return o;
}

void Maker::look(const double3 &eye, const double3 &at, double fov)
{
  world.camera.projection = Projection::Perspective;
  world.camera.world = lookAt(eye, at, double3(0.0, 0.0, 1.0));
  world.camera.fovY = fov;
  world.camera.nearClip = 0.05;
  world.camera.farClip = 200.0;
}

void Maker::lookDown(const double3 &eye, double height)
{
  world.camera.projection = Projection::Orthographic;
  world.camera.world = lookAt(eye, eye - double3(0.0, 0.0, 1.0), double3(0.0, 1.0, 0.0));
  world.camera.orthoHeight = height;
  world.camera.nearClip = 0.05;
  world.camera.farClip = 200.0;
}

RenderWorld inPlace(const RenderWorld &world)
{
  RenderWorld out = world;
  out.meshes.clear();
  for (RenderObject &o : out.objects) {
    RenderMesh mesh = *world.findMesh(o.mesh);
    const Mat4d normals = normalMatrix(o.world);
    for (uint32_t v = 0; v < mesh.vertexCount(); v++) {
      const double3 p = o.world.point(wide(mesh.position(v)));
      double3 n = normals.direction(wide(mesh.normal(v)));
      n.normalize();
      for (int k = 0; k < 3; k++) {
        mesh.positions[int(v) * 3 + k] = float(p[k]);
        mesh.normals[int(v) * 3 + k] = float(n[k]);
      }
    }
    mesh.computeBounds();
    mesh.id = out.meshes.size() + 1;
    out.meshes.append(mesh);
    o.mesh = mesh.id;
    o.world = Mat4d();
  }
  return out;
}

RenderWorld inOne(const RenderWorld &world, bool shattered)
{
  RenderWorld out = world;
  out.meshes.clear();
  out.objects.clear();
  RenderMesh all;
  all.id = 1;
  all.version = 1;
  RenderObject one;
  one.id = 1;
  one.mesh = 1;
  RenderMaterial wrong;
  wrong.baseColor = float3(1.0f, 0.0f, 1.0f);
  wrong.emission = float3(50.0f, 0.0f, 50.0f);
  one.material = wrong;
  one.partMaterials = 0;
  const auto part = [&](uint32_t count, const RenderMaterial &m) {
    all.parts.append({uint32_t(all.indices.size()), count});
    out.partMaterials.append(m);
  };
  part(0, wrong);
  for (const RenderObject &o : world.objects) {
    const RenderMesh &mesh = *world.findMesh(o.mesh);
    const uint32_t first = all.vertexCount(), step = shattered ? 3 : uint32_t(mesh.indices.size());
    for (int i = 0; i < int(mesh.positions.size()); i++) {
      all.positions.append(mesh.positions[i]);
      all.normals.append(mesh.normals[i]);
    }
    for (uint32_t i = 0; i < uint32_t(mesh.indices.size()); i += step) {
      part(step, o.material);
      for (uint32_t k = 0; k < step; k++) {
        all.indices.append(first + mesh.indices[int(i + k)]);
      }
    }
    part(0, wrong);
  }
  all.computeBounds();
  out.meshes.append(all);
  out.objects.append(one);
  return out;
}

RenderWorld Maker::done()
{
  const coredcc::Status s = world.validate();
  if (!s.ok()) {
    fprintf(stderr, "a world of the program's own isn't valid: %s\n", s.toString().c_str());
    exit(1);
  }
  return std::move(world);
}

} // namespace forgedcc::render::gather
