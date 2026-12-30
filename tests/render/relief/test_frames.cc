/* Relief in whole frames: what must stay as it was, and with soft shadows, shadows from the environment and bounced light.
 * The cases of forgedcc_relief_tests that compare one frame with another. */
#include "cases.h"
#include "relief_bench.h"

namespace {

/* A sun that grazes the top face, a point near it and a dim environment. */
render::RenderLights grazing()
{
  render::RenderLights l;
  l.environment.color = render::float3(0.1f, 0.12f, 0.15f);
  l.sun.intensity = 3.0f;
  l.sun.direction = render::float3(-1.0f, -0.2f, -0.02f);
  render::PointLight p;
  p.position = double3(1.2, 0.3, 1.05); /* 0.05 above the face */
  p.intensity = 0.5f;
  l.points.append(p);
  return l;
}

double most(const Light &a)
{
  return *std::max_element(a.rgb.begin(), a.rgb.end());
}

/* The largest difference, as a share of the brightest value. */
double apart(const Light &a, const Light &b, const char *what)
{
  double worst = 0.0;
  for (size_t i = 0; i < a.rgb.size(); i++) {
    const double d = std::fabs(a.rgb[i] - b.rgb[i]);
    worst = std::isfinite(d) ? std::max(worst, d) : 1e30;
  }
  printf("%s: up to %.3g, and %.2e of it apart\n", what, most(a), worst / most(a));
  return worst / most(a);
}

bool draws(Bench &b, const render::RenderLights &lights, const render::FrameSettings &fs, Light *out,
           render::FrameOutputs *all = nullptr)
{
  Linear ignored;
  if (!b.frame(0.0, &ignored)) {
    return false;
  }
  b.world.lights = lights;
  return shoot(b, fs, out, all);
}

bool sameBytes(const gpu::Readback &a, const gpu::Readback &b)
{
  return a.data.size() == b.data.size() && a.data.size() > 0 && memcmp(&a.data[0], &b.data[0], size_t(a.data.size())) == 0;
}

/* Strength 0, a missing image and a flat map draw what no map does, also where the light grazes; and a map changes the
 * picture, but not the data outputs. */
void testSame(Bench &b)
{
  if (!startImages(b, "relief_same")) {
    return;
  }
  writePng(b, "lean.png", 4, 4, 3, leaningPixels(), false);
  /* 0.5, 0.5, 1: 8 bits don't have it. */
  std::vector<float> flat;
  for (int i = 0; i < 4; i++) {
    flat.insert(flat.end(), {0.5f, 0.5f, 1.0f});
  }
  const imageTests::Bytes bytes = imageTests::hdr(2, 2, flat.data());
  FILE *f = fopen((b.folder + "/flat.hdr").c_str(), "wb");
  CHECK(f != nullptr && fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size());
  if (f != nullptr) {
    fclose(f);
  }
  paint(b, 0.0f, 0.5f);
  render::FrameSettings fs = plainFrame();
  fs.outputs.depth = fs.outputs.normal = fs.outputs.id = fs.outputs.face = true;
  b.placed = true;
  b.placement = centred(Mat4d());
  Light without, with;
  render::FrameOutputs before, after;
  if (!draws(b, grazing(), fs, &without, &before)) {
    return;
  }
  const NodeId image = b.add(renderkit::kShaderImageTextureNode), map = b.add(renderkit::kShaderNormalMapNode);
  setImage(b, image, openImage(b, "lean.png", "Lean", "data"));
  b.link(image, "color", map, "color");
  b.link(map, "normal", b.principled, "normal");
  if (draws(b, grazing(), fs, &with, &after)) {
    CHECK(apart(without, with, "a map") > 0.05);
    CHECK(sameBytes(before.depth, after.depth) && sameBytes(before.normal, after.normal) && sameBytes(before.id, after.id) &&
          sameBytes(before.face, after.face));
  }
  b.literal(map, "strength", PropValue::ofFloat(0.0));
  if (draws(b, grazing(), fs, &with)) {
    CHECK(apart(without, with, "strength 0") < 1.5e-3);
  }
  b.literal(map, "strength", PropValue::ofFloat(1.0));
  setImage(b, image, openImage(b, "flat.hdr", "Flat", "data"));
  if (draws(b, grazing(), fs, &with)) {
    CHECK(apart(without, with, "a flat map") < 1.5e-3);
  }
  b.allowed = {"couldn't be read"};
  setImage(b, image, openImage(b, "gone.png", "Gone", "data"));
  if (draws(b, grazing(), fs, &with)) {
    CHECK(apart(without, with, "a file that isn't there") < 1.5e-3);
  }
}

/* A panel with nothing in its way: the same with soft shadows as without. */
void testSoft(Bench &b)
{
  const NodeId n = constantNormal(b);
  b.literal(n, "a", PropValue::ofVec3(0.6, 0.3, 0.7));
  paint(b, 0.0f, 0.4f);
  render::RenderLights l;
  l.sun.intensity = 0.0f;
  l.environment.color = render::float3(0.0f, 0.0f, 0.0f);
  render::PointLight panel;
  panel.shape = render::LightShape::Rectangle;
  panel.position = double3(1.0, 0.5, 3.0);
  panel.intensity = 5.0f;
  l.points.append(panel);
  render::FrameSettings fs = plainFrame();
  fs.accumulate = 8;
  Light open, soft;
  bool ok = draws(b, l, fs, &open);
  l.points[0].shadowed = true;
  if (ok && draws(b, l, fs, &soft)) {
    CHECK(apart(open, soft, "a panel's soft shadow") < 5e-3);
  }
}

/* A sky with a color for every direction, linear in it: 1 + 0.7 x red, 1 + 0.7 y green, 1 + 0.7 z blue. */
render::RenderLights coloredSky()
{
  render::RenderLights l;
  l.sun.intensity = 0.0f;
  l.environment.kind = render::EnvironmentKind::Image;
  l.environment.width = 64;
  l.environment.height = 32;
  const double pi = 3.14159265358979323846;
  for (int row = 0; row < 32; row++) {
    const double up = std::cos((row + 0.5) / 32 * pi), out = std::sin((row + 0.5) / 32 * pi);
    for (int col = 0; col < 64; col++) {
      const double a = (col + 0.5) / 64 * 2 * pi;
      for (double d : {out * std::cos(a), out * std::sin(a), up}) {
        l.environment.image.append(float(1.0 + 0.7 * d));
      }
    }
  }
  return l;
}

/* An even sky with shadows, on a normal that leans by t: what a plane that leans so gets from above the horizon of the
 * real one, (1 + cos t) / 2. No light arrives from below, although nothing is there to block it. */
void testSky(Bench &b)
{
  const NodeId n = constantNormal(b);
  paint(b, 1.0f, 1.0f); /* only to have the network's values; the light below is diffuse */
  b.literal(b.principled, "metallic", PropValue::ofFloat(0.0));
  render::RenderLights l;
  l.sun.intensity = 0.0f;
  l.environment.color = render::float3(1.0f, 1.0f, 1.0f);
  render::FrameSettings fs = plainFrame();
  fs.accumulate = 128;
  fs.environmentShadows = true;
  fs.environmentShadowSize = 512; /* nothing stands in the way */
  Light straight;
  b.literal(n, "a", PropValue::ofVec3(0.0, 0.0, 1.0));
  if (!draws(b, l, fs, &straight)) {
    return;
  }
  /* The highlight's part, which a black base color leaves. */
  const auto diffuse = [&](const double3 &normal) {
    Light all, black;
    b.literal(n, "a", PropValue::ofVec3(normal[0], normal[1], normal[2]));
    b.literal(b.principled, "baseColor", PropValue::ofVec3(1.0, 1.0, 1.0));
    bool ok = draws(b, l, fs, &all);
    b.literal(b.principled, "baseColor", PropValue::ofVec3(0.0, 0.0, 0.0));
    ok = ok && draws(b, l, fs, &black);
    const size_t at = (kSize / 2 * kSize + kSize / 2) * 3;
    return ok ? all.rgb[at] - black.rgb[at] : -1.0;
  };
  const double level = diffuse(double3(0, 0, 1));
  for (double degrees : {20.0, 70.0}) {
    const double t = degrees / 57.29577951308232;
    const double got = diffuse(double3(std::sin(t), 0.0, std::cos(t))) / level, want = 0.5 + 0.5 * std::cos(t);
    printf("shadows from an even sky, a normal that leans by %g degrees: %.3f of the level one's light, by integration %.3f\n",
           degrees, got, want);
    CHECK(std::fabs(got - want) < 0.03);
  }
}

/* A box alone gathers all of the sky, so bounced light changes nothing: not for a level normal, nor for one that leans,
 * whose part of the sky is another than the one that was gathered. */
void testBounced(Bench &b)
{
  const NodeId n = constantNormal(b);
  paint(b, 0.0f, 0.6f);
  render::FrameSettings fs = plainFrame();
  render::FrameSettings gathered = fs;
  gathered.bouncedLight.on = true;
  gathered.bouncedLight.rays = 256;
  Light level;
  const double3 normals[] = {double3(0, 0, 1), double3(0.8, 0.1, 0.6), double3(-0.9, -0.3, 0.3)};
  for (const double3 &normal : normals) {
    b.literal(n, "a", PropValue::ofVec3(normal[0], normal[1], normal[2]));
    Light plain, bounced;
    render::FrameOutputs o;
    if (!draws(b, coloredSky(), fs, &plain) || !draws(b, coloredSky(), gathered, &bounced, &o)) {
      return;
    }
    CHECK(o.bouncedLight);
    char what[80];
    snprintf(what, sizeof(what), "bounced light, normal (%g, %g, %g)", normal[0], normal[1], normal[2]);
    CHECK(apart(plain, bounced, what) < 2e-2);
    CHECK(*std::min_element(bounced.rgb.begin(), bounced.rgb.end()) >= 0.0);
    if (level.rgb.empty()) {
      level = bounced;
    }
    else {
      CHECK(apart(level, bounced, "  against the level one") > 0.1);
    }
  }
}

} // namespace

int runReliefFrameCase(const char *which, bool hardware)
{
  struct Case {
    const char *name;
    void (*fn)(Bench &);
  };
  const Case cases[] = {{"same", testSame}, {"soft", testSoft}, {"sky", testSky}, {"bounced", testBounced}};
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
