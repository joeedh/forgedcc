/* Each shader node on the GPU against node_reference.cc (C4 N5, docs/plans/2026-12-13-c4-shading-networks.md,
 * "Tests"). A box spanning -1 to 1 is seen from above by an orthographic camera whose view is the top face;
 * the node's output goes into Principled's Emission Color, with a black base color and no lights, so each pixel
 * is that color, clamped to 0 to 1. The tone map is Reinhard at an exposure of 0.25, undone here: every pixel's
 * value, to 1e-3 beyond the readback's rounding (kReadback). */
#include "node_bench.h"
#include "test_nodes.h"

namespace {

V3 splat(float v)
{
  return V3{v, v, v};
}

float mean(V3 p)
{
  return (p.x + p.y + p.z) / 3.0f;
}

void testGeometry(Bench &b)
{
  const NodeId g = b.add(renderkit::kShaderGeometryNode);
  b.link(g, "position", b.principled, "emission");
  Linear img;
  /* Position is the world's: the same where the camera moves. */
  for (double camX : {0.0, 0.4}) {
    if (b.frame(camX, &img)) {
      compare(img, camX, [](V3 p) { return p; }, camX == 0.0 ? "position" : "position, camera moved");
    }
  }
  b.link(g, "normal", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3) { return V3{0.0f, 0.0f, 1.0f}; }, "normal");
  }
}

void testMath(Bench &b)
{
  const NodeId g = b.add(renderkit::kShaderGeometryNode), m = b.add(renderkit::kShaderMathNode);
  b.link(g, "position", m, "a"); /* a vector into a number: the mean */
  b.literal(m, "b", PropValue::ofFloat(0.7));
  b.link(m, "value", b.principled, "emission");
  for (int op = 0; op < 12; op++) {
    b.set(m, "operation", PropValue::ofEnum(op));
    Linear img;
    char what[32];
    snprintf(what, sizeof(what), "math %d", op);
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [op](V3 p) { return splat(nref::nodeMath(mean(p), 0.7f, op)); }, what);
    }
  }
}

void testVectorMath(Bench &b)
{
  const NodeId g = b.add(renderkit::kShaderGeometryNode), v = b.add(renderkit::kShaderVectorMathNode);
  const V3 k{0.3f, -0.2f, 0.5f};
  b.link(g, "position", v, "a");
  b.literal(v, "b", PropValue::ofVec3(0.3, -0.2, 0.5));
  b.literal(v, "scale", PropValue::ofFloat(0.5));
  for (int op = 0; op < 10; op++) {
    const bool value = op == 5 || op == 8 || op == 9;
    b.link(v, value ? "value" : "vector", b.principled, "emission");
    b.set(v, "operation", PropValue::ofEnum(op));
    Linear img;
    char what[32];
    snprintf(what, sizeof(what), "vector math %d", op);
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [&](V3 p) {
        return value ? splat(nref::vectorMathValue(p, k, op)) : nref::vectorMathVector(p, k, 0.5f, op);
      }, what);
    }
  }
}

void testMixColor(Bench &b)
{
  const NodeId g = b.add(renderkit::kShaderGeometryNode), m = b.add(renderkit::kShaderMixColorNode);
  const V3 k{0.2f, 0.9f, 0.4f};
  b.link(g, "position", m, "factor");
  b.link(g, "position", m, "a");
  b.literal(m, "b", PropValue::ofVec3(0.2, 0.9, 0.4));
  b.link(m, "color", b.principled, "emission");
  for (int blend = 0; blend < 9; blend++) {
    const bool clampResult = blend == 8;
    b.set(m, "blend", PropValue::ofEnum(clampResult ? 1 : blend));
    b.set(m, "clamp", PropValue::ofBool(clampResult));
    Linear img;
    char what[32];
    snprintf(what, sizeof(what), clampResult ? "mix color, add clamped" : "mix color %d", blend);
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [&](V3 p) { return nref::mixColor(mean(p), p, k, clampResult ? 1 : blend, clampResult); },
              what);
    }
  }
}

PropValue stop(double position, double r, double g, double bl, double alpha)
{
  litestl::util::Vector<PropValue::Field> f;
  f.append({"position", PropValue::ofFloat(position)});
  f.append({"color", PropValue::ofVec3(r, g, bl)});
  f.append({"alpha", PropValue::ofFloat(alpha)});
  return PropValue::ofStruct(std::move(f));
}

void testRamp(Bench &b)
{
  const NodeId g = b.add(renderkit::kShaderGeometryNode), r = b.add(renderkit::kShaderColorRampNode);
  b.link(g, "position", r, "factor");
  /* Out of order: the compiler sorts them. */
  litestl::util::Vector<PropValue> stops;
  stops.append(stop(0.8, 0.1, 0.9, 0.2, 0.3));
  stops.append(stop(0.1, 1.0, 0.0, 0.0, 1.0));
  stops.append(stop(0.5, 0.2, 0.3, 0.9, 0.6));
  b.set(r, "stops", PropValue::ofList(std::move(stops)));
  const std::vector<nref::RampStop> sorted = {
      {0.1f, {1.0f, 0.0f, 0.0f}, 1.0f}, {0.5f, {0.2f, 0.3f, 0.9f}, 0.6f}, {0.8f, {0.1f, 0.9f, 0.2f}, 0.3f}};
  for (int interpolation = 0; interpolation < 4; interpolation++) {
    const bool alpha = interpolation == 3;
    b.set(r, "interpolation", PropValue::ofEnum(alpha ? 0 : interpolation));
    b.link(r, alpha ? "alpha" : "color", b.principled, "emission");
    Linear img;
    char what[32];
    snprintf(what, sizeof(what), alpha ? "ramp alpha" : "ramp %d", interpolation);
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [&](V3 p) {
        V3 c;
        float a;
        const float f = mean(p);
        for (const nref::RampStop &st : sorted) {
          if (interpolation == 1 && std::fabs(f - st.position) < 1e-3f) {
            return splat(NAN); /* Constant steps there: the GPU's factor may fall on either side. */
          }
        }
        nref::colorRamp(sorted, f, alpha ? 0 : interpolation, &c, &a);
        return alpha ? splat(a) : c;
      }, what);
    }
  }
}

void testNoise(Bench &b)
{
  const NodeId g = b.add(renderkit::kShaderGeometryNode), n = b.add(renderkit::kShaderNoiseNode);
  b.literal(n, "scale", PropValue::ofFloat(3.0));
  b.literal(n, "detail", PropValue::ofFloat(2.5));
  b.literal(n, "roughness", PropValue::ofFloat(0.6));
  b.link(g, "position", n, "vector");
  Linear img;
  b.link(n, "color", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3 p) {
      float f;
      V3 c;
      nref::noiseTexture(p, 3.0f, 2.5f, 0.6f, &f, &c);
      return c;
    }, "noise color");
  }
  b.link(n, "factor", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3 p) {
      float f;
      V3 c;
      nref::noiseTexture(p, 3.0f, 2.5f, 0.6f, &f, &c);
      return splat(f);
    }, "noise factor");
  }
  /* Unlinked, Vector is the Object Position. */
  Linear linked, unlinked;
  b.link(g, "objectPosition", n, "vector");
  const bool a = b.frame(0.0, &linked);
  checkOk(b.unlink(n, "vector"), "unlinking the vector");
  if (a && b.frame(0.0, &unlinked)) {
    float worst = 0.0f;
    for (size_t i = 0; i < linked.rgb.size(); i++) {
      worst = std::max(worst, std::fabs(linked.rgb[i] - unlinked.rgb[i]));
    }
    printf("noise, Vector unlinked against Object Position linked: largest difference %g\n", double(worst));
    CHECK(worst == 0.0f);
  }
}

void testValues(Bench &b)
{
  const NodeId v = b.add(renderkit::kShaderValueNode), c = b.add(renderkit::kShaderRgbNode);
  b.set(v, "value", PropValue::ofFloat(0.37));
  b.set(c, "color", PropValue::ofVec3(0.1, 0.5, 0.8));
  Linear img;
  b.link(v, "value", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3) { return splat(0.37f); }, "value");
  }
  b.link(c, "color", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3) { return V3{0.1f, 0.5f, 0.8f}; }, "rgb");
  }
}

void testMixShader(Bench &b)
{
  /* A glows (1, 0.2, 0.1); B glows (0.1, 0.3, 1) at half strength. */
  const NodeId q = b.add(renderkit::kShaderPrincipledNode), m = b.add(renderkit::kShaderMixNode);
  b.literal(b.principled, "emission", PropValue::ofVec3(1.0, 0.2, 0.1));
  b.literal(q, "baseColor", PropValue::ofVec3(0.0, 0.0, 0.0));
  b.literal(q, "emission", PropValue::ofVec3(0.1, 0.3, 1.0));
  b.literal(q, "emissionStrength", PropValue::ofFloat(0.5));
  b.link(b.principled, "bsdf", m, "a");
  b.link(q, "bsdf", m, "b");
  b.link(m, "shader", b.output, "surface");
  const V3 a{1.0f, 0.2f, 0.1f}, bb{0.05f, 0.15f, 0.5f};
  for (double f : {0.0, 1.0, 0.5}) {
    b.literal(m, "factor", PropValue::ofFloat(f));
    Linear img;
    char what[32];
    snprintf(what, sizeof(what), "mix shader at %g", f);
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [&](V3) {
        const float t = float(f);
        return V3{a.x * (1 - t) + bb.x * t, a.y * (1 - t) + bb.y * t, a.z * (1 - t) + bb.z * t};
      }, what);
    }
  }
  /* Lit: factor 0 draws exactly what A alone draws. */
  b.lit = true;
  b.literal(b.principled, "baseColor", PropValue::ofVec3(0.7, 0.4, 0.2));
  b.literal(b.principled, "roughness", PropValue::ofFloat(0.3));
  b.literal(m, "factor", PropValue::ofFloat(0.0));
  Linear mixed, alone;
  const bool ok = b.frame(0.0, &mixed);
  b.link(b.principled, "bsdf", b.output, "surface");
  if (ok && b.frame(0.0, &alone)) {
    float worst = 0.0f;
    for (size_t i = 0; i < mixed.rgb.size(); i++) {
      worst = std::max(worst, std::fabs(mixed.rgb[i] - alone.rgb[i]));
    }
    printf("lit, mix at 0 against A alone: largest difference %g\n", double(worst));
    CHECK(worst == 0.0f);
  }
}

} // namespace

int runNodeCase(const char *which, bool hardware)
{
  struct Case {
    const char *name;
    void (*fn)(Bench &);
  };
  const Case cases[] = {{"nodes_geometry", testGeometry}, {"nodes_math", testMath},
                        {"nodes_vector", testVectorMath}, {"nodes_mixcolor", testMixColor},
                        {"nodes_ramp", testRamp},         {"nodes_noise", testNoise},
                        {"nodes_values", testValues},     {"nodes_mix", testMixShader}};
  for (const Case &c : cases) {
    if (strcmp(c.name, which) == 0) {
      /* On the heap: MSVC reserves a block's locals in the function's frame, and two Benches overflowed its 1 MB stack. */
      failures = 0;
      const std::unique_ptr<Bench> b = std::make_unique<Bench>();
      if (b->start(hardware)) {
        c.fn(*b);
      }
      return failures;
    }
  }
  const int image = runImageNodeCase(which, hardware);
  return image >= 0 ? image : runUvNodeCase(which, hardware);
}
