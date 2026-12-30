/* How light falls on a surface whose Normal is linked, against relief_reference.cc (section 7 of
 * docs/plans/2026-12-26-normal-and-height-maps.md): the cases of forgedcc_relief_tests with a constant normal. */
#include "cases.h"
#include "relief_bench.h"

/* harness.h has it, whose CHECK is node_bench.h's too. */
namespace rtest {
bool readLut(render::Renderer &r, render::reference::Lut *lut);
}

namespace {

/* The table of the split sum is filtered with 8 bits, and the radiance has 11. */
constexpr double kShade = 8e-3;
const double3 kEye(0.0, 0.0, 5.0);

void setNormal(Bench &b, NodeId n, const double3 &v)
{
  b.literal(n, "a", PropValue::ofVec3(v[0], v[1], v[2]));
}

/* Extracts, and lights what comes of it with @p lights. */
bool draws(Bench &b, const render::RenderLights &lights, const render::FrameSettings &fs, Light *out)
{
  Linear ignored;
  if (!b.frame(0.0, &ignored)) {
    return false;
  }
  b.world.lights = lights;
  return shoot(b, fs, out);
}

render::RenderLights sunFrom(const double3 &toward)
{
  render::RenderLights l;
  l.environment.color = render::float3(0.0f, 0.0f, 0.0f);
  l.sun.intensity = 3.0f;
  l.sun.shadowed = false; /* the box's own shadow map softens the sides that the sun grazes */
  l.sun.direction = render::float3(float(-toward[0]), float(-toward[1]), float(-toward[2]));
  return l;
}

render::RenderLights pointAt(const double3 &at, float spotAngle = 0.0f)
{
  render::RenderLights l;
  l.environment.color = render::float3(0.0f, 0.0f, 0.0f);
  l.sun.intensity = 0.0f;
  render::PointLight p;
  p.position = at;
  p.color = render::float3(1.0f, 0.8f, 0.6f);
  p.intensity = 4.0f;
  p.spotAngle = spotAngle; /* the whole face is inside the cone, where a spot is a point */
  const double3 d = relief::unit(at * -1.0);
  p.direction = render::float3(float(d[0]), float(d[1]), float(d[2]));
  l.points.append(p);
  return l;
}

render::RenderLights sky()
{
  render::RenderLights l;
  l.environment.color = render::float3(0.5f, 0.7f, 1.0f);
  l.sun.intensity = 0.0f;
  return l;
}

/* Normals that lean by 25 to 75 degrees, under the sun, near and far points, a spot and the environment. The sun and the
 * points also shine from behind the relief and from behind the surface. */
void testLit(Bench &b)
{
  render::reference::Lut lut;
  if (!rtest::readLut(*b.renderer, &lut)) {
    CHECK(false);
    return;
  }
  const NodeId n = constantNormal(b);
  b.placed = true;
  struct Lamp {
    const char *what;
    render::RenderLights l;
  };
  const Lamp lamps[] = {{"the sun from the side it leans to", sunFrom(double3(0.8, 0.1, 0.5))},
                        {"the sun low on that side", sunFrom(double3(1.0, 0.1, 0.12))},
                        {"the sun from the other side", sunFrom(double3(-0.7, 0.2, 0.6))},
                        {"the sun from below", sunFrom(double3(0.9, 0.0, -0.2))},
                        {"a point", pointAt(double3(1.3, 0.4, 1.9))},
                        {"a spot", pointAt(double3(0.8, -0.5, 3.0), 2.6f)},
                        {"the environment", sky()}};
  const double3 normals[] = {double3(0.45, 0.1, 0.9), double3(0.95, -0.2, 0.3), double3(0.5, 0.8, 0.45)};
  for (float metallic : {0.0f, 1.0f}) {
    const render::RenderMaterial m = paint(b, metallic, metallic > 0.0f ? 0.35f : 0.6f);
    for (int lie : {0, 9}) {
      b.placement = centred(lies()[size_t(lie)].m);
      for (const Lamp &lamp : lamps) {
        for (const double3 &normal : normals) {
          setNormal(b, n, normal);
          Light img;
          char what[120];
          snprintf(what, sizeof(what), "%s, %s, metallic %g, normal (%g, %g, %g)", lamp.what, lies()[size_t(lie)].what,
                   double(metallic), normal[0], normal[1], normal[2]);
          if (draws(b, lamp.l, plainFrame(), &img)) {
            differs(b, img, [&](const Hit &h) {
              return relief::lit(lamp.l, lut, m, h, relief::usable(normal, h, kEye), kEye);
            }, what, kShade, 1e-2);
          }
        }
      }
    }
  }
}

/* Normals that no map should give: none, behind the surface, away from the camera, and very long and short ones. */
void testOdd(Bench &b)
{
  render::reference::Lut lut;
  if (!rtest::readLut(*b.renderer, &lut)) {
    CHECK(false);
    return;
  }
  const NodeId n = constantNormal(b);
  const render::RenderMaterial m = paint(b, 0.0f, 0.5f);
  render::RenderLights all = sunFrom(double3(0.6, 0.3, 0.7));
  all.points.append(pointAt(double3(1.3, 0.4, 2.6)).points[0]);
  all.environment.color = render::float3(0.3f, 0.3f, 0.4f);
  b.placed = true;
  const double3 normals[] = {double3(0, 0, 0),       double3(0, 0, -1),    double3(0.8, 0.1, -0.6),
                             double3(-0.2, -1, -1),  double3(2e6, 0, 3e6), double3(2e-6, 0, 3e-6)};
  for (int lie : {0, 9}) {
    b.placement = centred(lies()[size_t(lie)].m);
    for (const double3 &normal : normals) {
      setNormal(b, n, normal);
      Light img;
      char what[96];
      snprintf(what, sizeof(what), "%s, normal (%g, %g, %g)", lies()[size_t(lie)].what, normal[0], normal[1], normal[2]);
      if (!draws(b, all, plainFrame(), &img)) {
        continue;
      }
      if (lie == 0 && normal[2] == -1.0) {
        /* Straight away from the camera, to one side or the other of each pixel's view: only that it is a number. */
        for (double v : img.rgb) {
          CHECK(std::isfinite(v) && v >= 0.0);
        }
        continue;
      }
      differs(b, img, [&](const Hit &h) { return relief::lit(all, lut, m, h, relief::usable(normal, h, kEye), kEye); },
              what, 2e-2);
    }
  }
}

/* Half of a Mix Shader leans and the other half doesn't: each has the light it has alone. */
void testMixed(Bench &b)
{
  const NodeId n = constantNormal(b);
  setNormal(b, n, double3(0.7, 0.2, 0.6));
  paint(b, 0.0f, 0.4f);
  const NodeId plain = b.add(renderkit::kShaderPrincipledNode), mix = b.add(renderkit::kShaderMixNode);
  b.literal(plain, "baseColor", PropValue::ofVec3(0.1, 0.3, 0.8));
  b.literal(plain, "roughness", PropValue::ofFloat(0.7));
  b.literal(mix, "factor", PropValue::ofFloat(0.5));
  b.link(b.principled, "bsdf", mix, "a");
  b.link(plain, "bsdf", mix, "b");
  render::RenderLights all = sunFrom(double3(0.9, 0.0, 0.3));
  all.environment.color = render::float3(0.2f, 0.3f, 0.4f);
  Light parts[2], both;
  b.link(b.principled, "bsdf", b.output, "surface");
  bool ok = draws(b, all, plainFrame(), &parts[0]);
  b.link(plain, "bsdf", b.output, "surface");
  ok = ok && draws(b, all, plainFrame(), &parts[1]);
  b.link(mix, "shader", b.output, "surface");
  if (!ok || !draws(b, all, plainFrame(), &both)) {
    return;
  }
  double worst = 0.0, most = 0.0, apart = 0.0;
  for (size_t i = 0; i < both.rgb.size(); i++) {
    worst = std::max(worst, std::fabs(both.rgb[i] - 0.5 * (parts[0].rgb[i] + parts[1].rgb[i])));
    most = std::max(most, both.rgb[i]);
    apart = std::max(apart, std::fabs(parts[0].rgb[i] - parts[1].rgb[i]));
  }
  printf("mixed: up to %g, %g from the mean of its halves, which are up to %g apart\n", most, worst, apart);
  CHECK(worst < 2e-3 * most && apart > 0.1 * most);
}

} // namespace

int runReliefLightCase(const char *which, bool hardware)
{
  struct Case {
    const char *name;
    void (*fn)(Bench &);
  };
  const Case cases[] = {{"lit", testLit}, {"odd", testOdd}, {"mixed", testMixed}};
  for (const Case &c : cases) {
    if (strcmp(c.name, which) == 0) {
      failures = 0;
      const std::unique_ptr<Bench> b = std::make_unique<Bench>();
      if (b->start(hardware)) {
        c.fn(*b);
      }
      return failures;
    }
  }
  return -1;
}
