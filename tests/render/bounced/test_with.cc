#include "bounced_cases.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace bounced {

using gather::meanOf;
using gather::RoomLight;

namespace {

constexpr uint32_t kWidth = 256, kHeight = 192;

bool ran(const FrameOutputs &f, const char *pass)
{
  for (const char *p : f.passes) {
    if (strcmp(p, pass) == 0) {
      return true;
    }
  }
  return false;
}

std::function<double3(uint32_t, uint32_t)> of(const FrameOutputs &f)
{
  return [&f](uint32_t x, uint32_t y) { return radianceAt(f, x, y); };
}

/* A room under a sky with a window and a block in it, all of it shiny. */
RenderWorld shinyRoom()
{
  RenderWorld w = gather::emptyRoom(RoomLight::SkyAndSun);
  for (RenderObject &o : w.objects) {
    o.material.roughness = 0.4f;
  }
  RenderObject block = w.objects[0];
  block.id = 950;
  block.world = Mat4d::translation({3.2, 2.6, 0.5});
  block.material.baseColor = float3(0.7f, 0.2f, 0.1f);
  w.objects.append(block);
  return w;
}

} // namespace

/* Accumulated frames gather once, and their mean light is a single frame's; so is each sample's by itself. */
void testAccumulated(Bench &b)
{
  const RenderWorld w = gather::emptyRoom(RoomLight::Lamp);
  RenderCache cache(b.dev);
  FrameSettings s = frameOf(kWidth, kHeight, true);
  const FrameOutputs one = draw(*b.renderer, cache, w, s);
  cache.clear();
  s.accumulate = 16;
  const FrameOutputs many = draw(*b.renderer, cache, w, s);
  printf("rays: %llu for one sample, %llu for 16\n", static_cast<unsigned long long>(one.counts.gatherRays),
         static_cast<unsigned long long>(many.counts.gatherRays));
  CHECK(one.counts.gatherRays > 0 && many.counts.gatherRays == one.counts.gatherRays);
  const Pixels p = pixelsOf(w, kWidth, kHeight);
  int pixels;
  const double off = mostOnFlat(p, of(one), of(many), &pixels);
  CHECK(pixels > 20000);
  within("16 samples against one, the worst pixel", off, 0.01);
  const FrameOutputs again = draw(*b.renderer, cache, w, s);
  CHECK(again.counts.gatherRays == 0 && again.counts.bundlesEncoded == 0 && sameBytes(many, again));
  /* One sample by itself: what bounced light adds to it, as the lamp's own light changes quickly near the lamp. */
  s.accumulate = 1;
  const auto added = [&](uint32_t sample) {
    s.firstSample = sample;
    s.bouncedLight.on = true;
    const FrameOutputs on = draw(*b.renderer, cache, w, s);
    CHECK(on.counts.gatherRays == 0);
    s.bouncedLight.on = false;
    const FrameOutputs off = draw(*b.renderer, cache, w, s);
    return [on, off](uint32_t x, uint32_t y) { return radianceAt(on, x, y) - radianceAt(off, x, y); };
  };
  const std::function<double3(uint32_t, uint32_t)> first = added(0);
  double worst = 0.0;
  for (const uint32_t sample : {1u, 7u, 15u}) {
    worst = std::fmax(worst, mostOnFlat(p, first, added(sample), &pixels));
  }
  within("samples 1, 7 and 15 by themselves", worst, 0.02);
}

/* With shadows from the environment asked for as well, its maps aren't drawn: the picture is the one without them. */
void testSky(Bench &b)
{
  const RenderWorld w = shinyRoom();
  FrameSettings s = frameOf(kWidth, kHeight, true);
  s.accumulate = 4;
  const FrameOutputs without = draw(b, w, s);
  s.environmentShadows = true;
  const FrameOutputs with = draw(b, w, s);
  CHECK(!ran(with, "environment_shadow") && with.counts.shadowMaps == without.counts.shadowMaps);
  CHECK(sameBytes(with, without));
  s.bouncedLight.on = false;
  CHECK(ran(draw(b, w, s), "environment_shadow"));
}

/* AO takes nothing from bounced light, and still darkens the environment's highlights. */
void testAo(Bench &b)
{
  RenderWorld sun = shinyRoom();
  sun.lights.environment.intensity = 0.0f;
  FrameSettings s = frameOf(kWidth, kHeight, true), ao = s;
  ao.ao.on = true;
  RenderCache cache(b.dev);
  FrameOutputs shaded; /* not by draw(): it says that there is no environment for AO to darken */
  CHECK(b.renderer->render(cache, sun, ao, &shaded).ok() && ran(shaded, "ao"));
  CHECK(sameBytes(draw(b, sun, s), shaded));

  /* What it takes with bounced light is what it takes from black surfaces, which have nothing but highlights. */
  const RenderWorld room = gather::thousandBoxes();
  RenderWorld black = room;
  for (RenderObject &o : black.objects) {
    o.material.baseColor = float3(0.0f, 0.0f, 0.0f);
  }
  const FrameOutputs plain = draw(b, room, s), darker = draw(b, room, ao);
  const FrameOutputs plainBlack = draw(b, black, s), darkerBlack = draw(b, black, ao);
  double most = 0.0, taken = 0.0;
  for (uint32_t y = 0; y < kHeight; y++) {
    for (uint32_t x = 0; x < kWidth; x++) {
      const double all = meanOf(radianceAt(plain, x, y) - radianceAt(darker, x, y));
      const double shine = meanOf(radianceAt(plainBlack, x, y) - radianceAt(darkerBlack, x, y));
      most = std::fmax(most, std::fabs(all - shine));
      taken = std::fmax(taken, shine);
    }
  }
  printf("AO takes up to %.3g from a highlight\n", taken);
  CHECK(taken > 0.001);
  within("what it takes from the rest, of that", most / taken, 0.1);
}

/* Bounced light is blurred under a surface like any other. */
void testScatter(Bench &b)
{
  RenderWorld w = gather::emptyRoom(RoomLight::Lamp);
  w.objects[0].material.subsurface = 1.0f;
  w.objects[0].material.scatterDistance = float3(0.08f, 0.03f, 0.02f);
  FrameSettings s = frameOf(kWidth, kHeight, true);
  const FrameOutputs plain = draw(b, w, s);
  s.scatter.on = true;
  const FrameOutputs on = draw(b, w, s);
  s.bouncedLight.on = false;
  const FrameOutputs dark = draw(b, w, s);
  CHECK(on.counts.scatterObjects > 0 && ran(on, "scatter_blur"));
  const Pixels p = pixelsOf(w, kWidth, kHeight);
  double sum = 0.0, right = 0.0, without = 0.0, most = 0.0;
  int pixels = 0;
  for (int i = 0; i < int(p.object.size()); i++) {
    const uint32_t x = uint32_t(i) % kWidth, y = uint32_t(i) / kWidth;
    const double here = meanOf(radianceAt(on, x, y)), there = meanOf(radianceAt(plain, x, y));
    if (p.object[i] == 0) {
      pixels++;
      sum += here;
      right += there;
      without += meanOf(radianceAt(dark, x, y));
    }
    else {
      most = std::fmax(most, std::fabs(here - there) / there);
    }
  }
  printf("the floor, %d pixels: %.4g of the light as without scattering, %.4g without bounced light\n", pixels,
         sum / right, without / right);
  CHECK(pixels > 5000 && without < 0.8 * right);
  within("the floor's light", std::fabs(sum / right - 1.0), 0.02);
  within("the other surfaces, the worst pixel", most, 0.002);
}

/* A shading network's program that says what the fixed material does. */
void testNetwork(Bench &b)
{
  RenderWorld w = shinyRoom();
  FrameSettings s = frameOf(kWidth, kHeight, true);
  const FrameOutputs fixed = draw(b, w, s);
  RenderShader program;
  program.source = R"(import mesh_interface;

Lit litAt(FragmentIn i, Shading shading)
{
    float4 a = materialValues[objects[i.slot].id.y];
    Surface s;
    s.position = i.position;
    s.normal = normalize(i.normal);
    s.baseColor = a.rgb;
    s.metallic = 0.0;
    s.roughness = a.a;
    s.emission = float3(0.0);
    s.subsurface = 0.0;
    s.scatterDistance = float3(1e-6);
    return litBy(s, reachingAt(i, shading), shading);
}
)";
  const int last = int(w.objects.size()) - 1;
  for (const int i : {0, last}) {
    RenderShader own = program;
    const RenderMaterial &m = w.objects[i].material;
    for (const float v : {m.baseColor[0], m.baseColor[1], m.baseColor[2], m.roughness}) {
      own.values.append(v);
    }
    w.shaders.append(own);
    w.objects[i].material.shader = int(w.shaders.size()) - 1;
  }
  const FrameOutputs f = draw(b, w, s);
  CHECK(f.counts.programsFailed == 0 && f.counts.programsPending == 0 && f.counts.programsCompiled > 0);
  within("a program against the fixed material, the worst pixel's radiance", mostDifference(fixed, f), 0.002);
  s.bouncedLight.on = false;
  CHECK(!sameBytes(f, draw(b, w, s)));
}

/* A transparent background: the surfaces' light is the same, and nothing is where there are none. */
void testTransparent(Bench &b)
{
  RenderWorld w = gather::thousandBoxes();
  w.objects[0].visible = false;
  FrameSettings s = frameOf(kWidth, kHeight, true);
  const FrameOutputs plain = draw(b, w, s);
  s.transparent = true;
  const FrameOutputs clear = draw(b, w, s);
  const Pixels p = pixelsOf(w, kWidth, kHeight);
  int empty = 0, covered = 0, wrong = 0;
  for (int i = 0; i < int(p.object.size()); i++) {
    const uint32_t x = uint32_t(i) % kWidth, y = uint32_t(i) / kWidth;
    const uint8_t alpha = clear.display.data[int(i * 4 + 3)];
    const double3 here = radianceAt(clear, x, y), there = radianceAt(plain, x, y);
    if (alpha == 0) {
      empty++;
      wrong += meanOf(here) != 0.0 ? 1 : 0;
    }
    else {
      covered++;
      wrong += alpha != 255 || meanOf(here - there) != 0.0 ? 1 : 0;
    }
  }
  printf("%d pixels covered, %d empty, %d wrong\n", covered, empty, wrong);
  CHECK(covered > 2000 && empty > 2000 && wrong == 0);
}

/* Soft shadows: what bounced light adds to them is what it adds to a single frame. */
void testSoft(Bench &b)
{
  RenderWorld w = shinyRoom();
  w.lights.environment.intensity = 0.0f;
  w.lights.sun.intensity = 0.0f;
  PointLight panel;
  panel.shape = LightShape::Rectangle;
  panel.position = double3(3.0, 2.5, 2.6);
  panel.right = float3(0.5f, 0.0f, 0.0f);
  panel.up = float3(0.0f, 0.5f, 0.0f);
  panel.intensity = 6.0f;
  panel.shadowed = true;
  w.lights.points.append(panel);
  FrameSettings s = frameOf(kWidth, kHeight, true);
  s.pointShadowSize = 128; /* the shadows cancel out below */
  const FrameOutputs one = draw(b, w, s);
  s.accumulate = 4;
  const FrameOutputs soft = draw(b, w, s);
  s.bouncedLight.on = false;
  const FrameOutputs softWithout = draw(b, w, s);
  s.accumulate = 1;
  const FrameOutputs oneWithout = draw(b, w, s);
  CHECK(ran(soft, "combine") && soft.counts.gatherRays == one.counts.gatherRays);
  const Pixels p = pixelsOf(w, kWidth, kHeight);
  int pixels;
  const double off = mostOnFlat(
      p, [&](uint32_t x, uint32_t y) { return radianceAt(one, x, y) - radianceAt(oneWithout, x, y); },
      [&](uint32_t x, uint32_t y) { return radianceAt(soft, x, y) - radianceAt(softWithout, x, y); }, &pixels);
  CHECK(pixels > 20000);
  within("what bounced light adds, 4 samples against one, the worst pixel", off, 0.03);
}

/* A room opened by a cut: the sky and the sun come in, and the cut's own faces have light. */
void testCut(Bench &b)
{
  const FrameSettings s = frameOf(512, 384, true);
  RenderWorld closed = closedRoom();
  closed.camera = gather::emptyRoom(RoomLight::Lamp).camera;
  const FrameOutputs before = draw(b, closed, s);
  double most = 0.0;
  for (uint32_t y = 0; y < s.height; y++) {
    for (uint32_t x = 0; x < s.width; x++) {
      most = std::fmax(most, meanOf(radianceAt(before, x, y)));
    }
  }
  within("the closed room, the brightest pixel", most, 0.0);
  int faces = 0;
  const RenderWorld opened = openedRoom(&faces);
  const auto isFace = [&](const Pixels &p, int i) { return p.object[i] >= faces; };
  const auto inside = [&](const Pixels &p, int i) {
    const double3 at = p.place(i);
    return p.object[i] < faces && at[0] > -0.001 && at[1] > -0.001 && at[0] < 6.001 && at[1] < 5.001;
  };
  const Judged cut = judge(b, opened, s.width, s.height, 300, 4096, isFace);
  print("the cut's faces", cut);
  CHECK(cut.pixels > 100);
  within("  median", cut.median, 0.03);
  within("  95% below", cut.most, 0.1);
  const Judged room = judge(b, opened, s.width, s.height, 800, 4096, inside);
  print("the opened room", room);
  within("  median", room.median, 0.04);
  within("  95% below", room.most, 0.15);
}

/* The environment's highlights are multiplied by the share of its light that arrives: none in a closed room, all of them on
 * open ground. */
void testShare(Bench &b)
{
  RenderWorld closed = closedRoom();
  closed.camera = gather::emptyRoom(RoomLight::Lamp).camera;
  for (RenderObject &o : closed.objects) {
    o.material.metallic = 1.0f;
    o.material.roughness = 0.3f;
  }
  const FrameOutputs inside = draw(b, closed, frameOf(kWidth, kHeight, true));
  const FrameOutputs lit = draw(b, closed, frameOf(kWidth, kHeight, false));
  double most = 0.0, had = 0.0;
  for (uint32_t y = 0; y < kHeight; y++) {
    for (uint32_t x = 0; x < kWidth; x++) {
      most = std::fmax(most, meanOf(radianceAt(inside, x, y)));
      had = std::fmax(had, meanOf(radianceAt(lit, x, y)));
    }
  }
  CHECK(had > 0.1);
  within("metal in a closed room, the brightest pixel", most, 0.0);

  Maker m;
  m.slab({-50.0, -50.0, -1.0}, {50.0, 50.0, 0.0}, float3(0.0f, 0.0f, 0.0f)).material.roughness = 0.3f;
  m.sky();
  m.look({0.0, -4.0, 3.0}, {0.0, 0.0, 0.0}, 0.7);
  const RenderWorld open = m.done();
  within("a black floor outdoors, the worst pixel's radiance",
         mostDifference(draw(b, open, frameOf(kWidth, kHeight, true)), draw(b, open, frameOf(kWidth, kHeight, false))),
         0.002);
}

} // namespace bounced
