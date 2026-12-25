#include "worlds.h"

#include "paths.h"

#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"

#include <cstdio>
#include <cstdlib>

namespace forgedcc::render::gather {

namespace {

const float3 kWall(0.75f, 0.74f, 0.70f), kCeiling(0.82f, 0.82f, 0.82f), kFloor(0.45f, 0.31f, 0.20f),
    kWood(0.50f, 0.33f, 0.18f), kGround(0.25f, 0.30f, 0.17f);

/** A tube around z from 0 to 1, its radius @p bottom to @p top, closed, with smooth sides in @p rings rows. */
RenderMesh makeTube(uint64_t id, float bottom, float top, int sides, int rings)
{
  RenderMesh m;
  m.id = id;
  m.version = 1;
  const auto vertex = [&m](double x, double y, double z, double3 n) {
    n.normalize();
    for (const double v : {x, y, z}) {
      m.positions.append(float(v));
    }
    for (int k = 0; k < 3; k++) {
      m.normals.append(float(n[k]));
    }
  };
  const auto triangle = [&m](uint32_t a, uint32_t b, uint32_t c) {
    for (const uint32_t i : {a, b, c}) {
      m.indices.append(i);
    }
  };
  for (int r = 0; r <= rings; r++) {
    const double z = double(r) / rings, radius = bottom + (top - bottom) * z;
    for (int s = 0; s < sides; s++) {
      const double turn = 2.0 * kPi * s / sides, x = std::cos(turn), y = std::sin(turn);
      vertex(radius * x, radius * y, z, double3(x, y, bottom - top));
    }
  }
  for (int r = 0; r < rings; r++) {
    for (int s = 0; s < sides; s++) {
      const uint32_t a = uint32_t(r * sides + s), b = uint32_t(r * sides + (s + 1) % sides), up = uint32_t(sides);
      triangle(a, b, b + up);
      triangle(a, b + up, a + up);
    }
  }
  for (const int end : {0, 1}) {
    const uint32_t first = m.vertexCount();
    const double radius = end == 0 ? bottom : top;
    for (int s = 0; s < sides; s++) {
      const double turn = 2.0 * kPi * s / sides;
      vertex(radius * std::cos(turn), radius * std::sin(turn), end, double3(0.0, 0.0, end == 0 ? -1.0 : 1.0));
    }
    for (uint32_t s = 1; s + 1 < uint32_t(sides); s++) {
      if (end == 0) {
        triangle(first, first + s + 1, first + s);
      }
      else {
        triangle(first, first + s, first + s + 1);
      }
    }
  }
  m.computeBounds();
  return m;
}

struct Maker {
  RenderWorld world;
  Random random{7};
  uint64_t box = 0;

  Maker()
  {
    world.lights.sun.intensity = 0.0f;
    world.lights.environment.color = float3(0.0f, 0.0f, 0.0f);
    box = add(testing::makeBox(1, float3(0.5f, 0.5f, 0.5f)));
  }

  uint64_t add(RenderMesh mesh)
  {
    mesh.id = world.meshes.size() + 1;
    world.meshes.append(mesh);
    return mesh.id;
  }
  RenderObject &put(uint64_t mesh, const Mat4d &place, const float3 &color)
  {
    RenderObject o;
    o.id = uint32_t(world.objects.size()) + 1;
    o.mesh = mesh;
    o.world = place;
    o.material.baseColor = color;
    world.objects.append(o);
    return world.objects.last();
  }
  RenderObject &slab(const double3 &from, const double3 &to, const float3 &color, const Mat4d &place = Mat4d())
  {
    return put(box, place * Mat4d::translation((from + to) * 0.5) * Mat4d::scaling(to - from), color);
  }
  double between(double a, double b)
  {
    return a + (b - a) * random.next();
  }
  float3 anyColor()
  {
    return float3(float(between(0.1, 0.8)), float(between(0.1, 0.8)), float(between(0.1, 0.8)));
  }

  /**
   * A wall from @p from to @p to along x (`axis` 0) or y, with an opening from @p a to @p b along it and from @p low to
   * @p high, unless a = b. Its parts reach 1 cm into each other and into floor and ceiling, so no ray slips between.
   */
  void wall(int axis, const double3 &from, const double3 &to, double a, double b, double low, double high)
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

  void lamp(const double3 &place, float intensity)
  {
    PointLight l;
    l.position = place;
    l.color = float3(1.0f, 0.85f, 0.65f);
    l.intensity = intensity;
    l.shadowed = true;
    world.lights.points.append(l);
  }
  void sky()
  {
    world.lights.environment.color = float3(0.8f, 0.95f, 1.2f);
  }
  void sun(const float3 &direction)
  {
    world.lights.sun.direction = direction;
    world.lights.sun.color = float3(1.0f, 0.95f, 0.85f);
    world.lights.sun.intensity = 12.0f;
  }
  /** Half of its 2 cm are in the ceiling: a gap above it is a place that the test for walls doesn't see into. */
  void glowingPanel(const double3 &middle, double size, float radiance)
  {
    slab(middle - double3(size / 2, size / 2, 0.01), middle + double3(size / 2, size / 2, 0.01), float3(0.8f, 0.8f, 0.8f))
        .material.emission = float3(radiance, radiance, radiance);
  }
  void look(const double3 &eye, const double3 &at, double fov)
  {
    world.camera.projection = Projection::Perspective;
    world.camera.world = lookAt(eye, at, double3(0.0, 0.0, 1.0));
    world.camera.fovY = fov;
    world.camera.nearClip = 0.05;
    world.camera.farClip = 200.0;
  }

  RenderWorld done()
  {
    const coredcc::Status s = world.validate();
    if (!s.ok()) {
      fprintf(stderr, "a world of the program's own isn't valid\n");
      exit(1);
    }
    return std::move(world);
  }
};

/** The furniture of one room, whose floor's low corner is at @p corner; 5 x 4 m. */
struct Furniture {
  Maker &m;
  uint64_t ball, leg, shade;

  Furniture(Maker &maker, int detail) : m(maker)
  {
    ball = m.add(testing::makeUvSphere(1, 0.5f, detail * 2, detail));
    leg = m.add(makeTube(1, 0.5f, 0.35f, detail, detail));
    shade = m.add(makeTube(1, 0.5f, 0.3f, detail * 2, detail));
  }

  void legs(const Mat4d &at, double x, double y, double height, double thick, const float3 &color)
  {
    for (const double sx : {-1.0, 1.0}) {
      for (const double sy : {-1.0, 1.0}) {
        /* Upside down, so the thin end is on the floor. */
        m.put(leg,
              at * Mat4d::translation({sx * x, sy * y, height}) * Mat4d::rotation({1, 0, 0}, kPi) *
                  Mat4d::scaling({thick, thick, height}),
              color);
      }
    }
  }
  void chair(const Mat4d &at, const float3 &color)
  {
    legs(at, 0.19, 0.19, 0.44, 0.045, kWood);
    m.slab({-0.22, -0.22, 0.44}, {0.22, 0.22, 0.48}, color, at);
    m.slab({-0.22, 0.19, 0.48}, {0.22, 0.22, 0.92}, color, at);
  }
  void shelf(const Mat4d &at)
  {
    for (int i = 0; i <= 5; i++) {
      m.slab({-0.6, -0.15, i * 0.38}, {0.6, 0.15, i * 0.38 + 0.025}, kWood, at);
    }
    m.slab({-0.62, -0.15, 0.0}, {-0.6, 0.15, 1.925}, kWood, at);
    m.slab({0.6, -0.15, 0.0}, {0.62, 0.15, 1.925}, kWood, at);
    m.slab({-0.62, 0.14, 0.0}, {0.62, 0.15, 1.925}, kWood, at);
    for (int i = 0; i < 5; i++) {
      double x = -0.58;
      for (int k = 0; k < 12; k++) {
        const double wide = m.between(0.02, 0.05), high = m.between(0.2, 0.32), z = i * 0.38 + 0.025;
        m.slab({x, -0.12, z}, {x + wide, 0.08, z + high}, m.anyColor(), at);
        x += wide + 0.002;
      }
      m.put(ball, at * Mat4d::translation({0.35, 0.0, i * 0.38 + 0.115}) * Mat4d::scaling({0.2, 0.2, 0.18}), m.anyColor());
    }
  }
  void sofa(const Mat4d &at)
  {
    const float3 color = m.anyColor();
    m.slab({-0.95, -0.4, 0.08}, {0.95, 0.4, 0.40}, color, at);
    m.slab({-0.95, 0.28, 0.40}, {0.95, 0.4, 0.85}, color, at);
    m.slab({-0.95, -0.4, 0.40}, {-0.8, 0.28, 0.6}, color, at);
    m.slab({0.8, -0.4, 0.40}, {0.95, 0.28, 0.6}, color, at);
    for (int i = -1; i <= 1; i++) {
      m.put(ball,
            at * Mat4d::translation({i * 0.5, 0.12, 0.62}) * Mat4d::rotation({1, 0, 0}, -0.3) *
                Mat4d::scaling({0.45, 0.16, 0.42}),
            m.anyColor());
    }
  }

  void room(const double3 &corner)
  {
    const auto at = [&](double x, double y, double turn) {
      return Mat4d::translation(corner + double3(x, y, 0.0)) * Mat4d::rotation({0, 0, 1}, turn);
    };
    m.slab({corner[0] + 1.0, corner[1] + 0.9, 0.0}, {corner[0] + 3.6, corner[1] + 2.9, 0.012}, m.anyColor());
    const Mat4d table = at(2.3, 1.9, m.between(-0.2, 0.2));
    legs(table, 0.62, 0.34, 0.71, 0.07, kWood);
    m.slab({-0.7, -0.42, 0.71}, {0.7, 0.42, 0.75}, kWood, table);
    for (int i = 0; i < 4; i++) {
      const double side = i < 2 ? -1.0 : 1.0;
      chair(table * Mat4d::translation({i % 2 == 0 ? -0.33 : 0.33, side * 0.62, 0.0}) *
                Mat4d::rotation({0, 0, 1}, (side > 0.0 ? 0.0 : kPi) + m.between(-0.35, 0.35)),
            m.anyColor());
      m.put(ball,
            table * Mat4d::translation({-0.5 + i * 0.33, m.between(-0.25, 0.25), 0.81}) * Mat4d::scaling({0.12, 0.12, 0.12}),
            m.anyColor());
    }
    shelf(at(1.0, 3.8, 0.0));
    shelf(at(4.8, 1.0, -kPi / 2));
    sofa(at(3.3, 3.5, 0.0));
    const Mat4d lamp = at(4.6, 2.2, 0.0);
    m.put(leg, lamp * Mat4d::scaling({0.05, 0.05, 1.4}), kWood);
    m.put(shade, lamp * Mat4d::translation({0.0, 0.0, 1.4}) * Mat4d::scaling({0.4, 0.4, 0.3}), float3(0.8f, 0.7f, 0.5f));
    for (int i = 0; i < 6; i++) {
      const double size = m.between(0.08, 0.25);
      m.put(ball,
            at(m.between(0.8, 4.2), m.between(0.4, 1.0), 0.0) * Mat4d::translation({0.0, 0.0, size / 2 + 0.012}) *
                Mat4d::scaling({size, size, size}),
            m.anyColor());
    }
  }
};

RenderWorld houseWith(int detail, HouseLight light)
{
  Maker m;
  constexpr double kX = 5.0, kY = 4.0, kZ = 2.7, kInner = 0.12, kOuter = 0.3;
  const double wide = 3 * kX + 2 * kInner, deep = 2 * kY + kInner;
  m.slab({-kOuter, -kOuter, -0.2}, {wide + kOuter, deep + kOuter, 0.0}, kFloor);
  m.slab({-kOuter, -kOuter, kZ}, {wide + kOuter, deep + kOuter, kZ + 0.25}, kCeiling);
  m.slab({-30.0, -30.0, -0.5}, {45.0, 40.0, -0.15}, kGround);
  /* The front and back, a window for each room; parts of a wall end inside the next. */
  for (int i = 0; i < 3; i++) {
    const double x = i * (kX + kInner), start = i == 0 ? -kOuter : x - kInner, end = i == 2 ? wide + kOuter : x + kX;
    m.wall(0, {start, -kOuter, 0.0}, {end, 0.0, kZ}, x + 1.6, x + 3.4, 0.9, 2.2);
    m.wall(0, {start, deep, 0.0}, {end, deep + kOuter, kZ}, x + 1.8, x + 3.0, 1.95, 2.45);
    if (i > 0) {
      for (int j = 0; j < 2; j++) {
        const double y = j * (kY + kInner);
        m.wall(1, {x - kInner, y - kInner, 0.0}, {x, y + kY + kInner, kZ}, y + 2.9, y + 3.6, 0.0, 2.05);
      }
    }
    m.wall(0, {start, kY, 0.0}, {end, kY + kInner, kZ}, x + 1.7, x + 2.3, 0.0, 2.05);
  }
  m.wall(1, {-kOuter, -kOuter, 0.0}, {0.0, deep + kOuter, kZ}, 0.0, 0.0, 0.0, 0.0);
  m.wall(1, {wide, -kOuter, 0.0}, {wide + kOuter, deep + kOuter, kZ}, 0.0, 0.0, 0.0, 0.0);

  Furniture furniture(m, detail);
  for (int j = 0; j < 2; j++) {
    for (int i = 0; i < 3; i++) {
      const double3 corner(i * (kX + kInner), j * (kY + kInner), 0.0);
      furniture.room(corner);
      const double3 middle = corner + double3(2.5, 2.0, 2.3);
      const bool seen = i == 1 && j == 0;
      if (light == HouseLight::Panel ? seen : false) {
        m.glowingPanel({middle[0], middle[1], kZ}, 0.6, 20.0f);
      }
      if (light == HouseLight::SunAndSixLamps || (light == HouseLight::SunAndLamp && seen)) {
        m.lamp(middle, 2.5f);
      }
    }
  }
  m.sky();
  m.sun(float3(0.25f, 0.8f, -0.55f));
  const double x = kX + kInner;
  m.look({x + 0.35, 0.4, 1.6}, {x + 3.4, 3.2, 0.85}, 1.05);
  return m.done();
}

} // namespace

RenderWorld emptyRoom(RoomLight light, double panel)
{
  Maker m;
  constexpr double kX = 6.0, kY = 5.0, kZ = 3.0, kThick = 0.2;
  const bool window = light == RoomLight::Sky || light == RoomLight::SkyAndSun;
  const float3 grey(0.7f, 0.7f, 0.7f);
  m.slab({-kThick, -kThick, -0.2}, {kX + kThick, kY + kThick, 0.0}, grey);
  m.slab({-kThick, -kThick, kZ}, {kX + kThick, kY + kThick, kZ + 0.2}, grey);
  m.wall(0, {-kThick, -kThick, 0.0}, {kX + kThick, 0.0, kZ}, window ? 2.0 : 0.0, window ? 4.0 : 0.0, 0.9, 2.3);
  m.wall(0, {-kThick, kY, 0.0}, {kX + kThick, kY + kThick, kZ}, 0.0, 0.0, 0.0, 0.0);
  m.wall(1, {-kThick, -kThick, 0.0}, {0.0, kY + kThick, kZ}, 0.0, 0.0, 0.0, 0.0);
  m.wall(1, {kX, -kThick, 0.0}, {kX + kThick, kY + kThick, kZ}, 0.0, 0.0, 0.0, 0.0);
  for (RenderObject &o : m.world.objects) {
    o.material.baseColor = grey;
  }
  if (window) {
    m.slab({-30.0, -30.0, -0.5}, {36.0, 35.0, -0.1}, float3(0.3f, 0.3f, 0.3f));
    m.sky();
  }
  if (light == RoomLight::SkyAndSun) {
    m.sun(float3(0.25f, 0.8f, -0.55f));
  }
  if (light == RoomLight::Lamp) {
    m.lamp({3.4, 2.7, 2.2}, 3.0f);
  }
  if (light == RoomLight::Panel) {
    m.glowingPanel({3.0, 2.5, kZ}, panel, 20.0f);
  }
  m.look({0.4, 0.5, 1.7}, {4.6, 4.0, 1.2}, 1.05);
  return m.done();
}

RenderWorld furnishedHouse(uint32_t triangles, HouseLight light)
{
  int detail = 4;
  RenderWorld w = houseWith(detail, light);
  while (drawnTriangles(w) < triangles) {
    /* Triangles grow with the square of the detail, beside the flat things' own. */
    detail += (std::max)(1, detail / 24);
    w = houseWith(detail, light);
  }
  return w;
}

RenderWorld thousandBoxes()
{
  Maker m;
  m.slab({-10.0, -10.0, -0.5}, {50.0, 35.0, 0.0}, kGround);
  for (int i = 0; i < 1000; i++) {
    const double x = i % 40, y = i / 40;
    m.slab({x, y, 0.0}, {x + 0.8, y + 0.8, 0.8}, m.anyColor());
  }
  m.sky();
  m.sun(float3(0.4f, 0.5f, -0.8f));
  Bounds3d boxes;
  boxes.add({0.0, 0.0, 0.0});
  boxes.add({39.8, 24.8, 0.8});
  frameAll(&m.world.camera, boxes, 512, 512, double3(kFrameFrom[0], kFrameFrom[1], kFrameFrom[2]));
  return m.done();
}

RenderWorld glowingBox(float share)
{
  Maker m;
  RenderMesh inside = testing::makeBox(1, float3(1.0f, 1.0f, 1.0f));
  for (int i = 0; i < int(inside.indices.size()); i += 3) {
    std::swap(inside.indices[i + 1], inside.indices[i + 2]);
  }
  for (float &n : inside.normals) {
    n = -n;
  }
  m.put(m.add(inside), Mat4d(), float3(share, share, share)).material.emission = float3(1.0f, 1.0f, 1.0f);
  m.look({-0.7, -0.6, 0.3}, {0.5, 0.6, -0.2}, 1.2);
  return m.done();
}

uint32_t drawnTriangles(const RenderWorld &world)
{
  const MeshIndex meshes(world);
  uint32_t n = 0;
  for (const RenderObject &o : world.objects) {
    n += o.visible ? meshes.find(o.mesh)->triangleCount() : 0;
  }
  return n;
}

} // namespace forgedcc::render::gather
