/* The renderer's material programs (C4 N2, docs/plans/2026-12-13-c4-shading-networks.md §6, "Tests"). A
 * hand-written Slang program that reads the fixed material's values from the document's buffer stands in for a
 * compiled network: it must draw the fixed material's pixels. */
#include "test_programs.h"

#include "harness.h"
#include "scene.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace forgedcc;
using namespace forgedcc::render;

namespace rtest {

namespace {

constexpr uint32_t kFrame = 128;

/* The fixed material's shading, from two float4s of the values buffer: base color and metallic, then
 * emission and roughness. `variant` only changes the text, to make a new program. */
litestl::util::string fixedProgram(int variant = 0)
{
  char head[64];
  snprintf(head, sizeof(head), "// variant %d\n", variant);
  return litestl::util::string(head) + R"(import mesh_interface;

Lit litAt(FragmentIn i, Shading shading)
{
    uint at = objects[i.slot].id.y;
    float4 a = materialValues[at];
    float4 b = materialValues[at + 1];
    Surface s;
    s.position = i.position;
    s.normal = normalize(i.normal);
    s.baseColor = a.rgb;
    s.metallic = a.a;
    s.roughness = b.a;
    s.emission = b.rgb * view.shading.x;
    s.subsurface = 0.0;
    s.scatterDistance = float3(1e-6);
    return litBy(s, reachingAt(i, shading), shading);
}
)";
}

/* The fixed program, ignoring the version, with a specialization constant of its own at @p id: anything but its
 * default 0 draws black. */
litestl::util::string ownConstantProgram(int id)
{
  const std::string fixed = fixedProgram(1).c_str();
  const std::string from = "    return litBy(s, reachingAt(i, shading), shading);";
  const size_t at = fixed.find(from);
  const std::string import = "import mesh_interface;\n";
  const size_t after = fixed.find(import) + import.size();
  const std::string text = fixed.substr(0, after) + "[vk::constant_id(" + std::to_string(id) +
                           ")] const int kOwnConstant = 0;\n" +
                           fixed.substr(after, at - after) +
                           "    Shading plain = shadingOf(kPlain, false, false);\n"
                           "    Lit l = litBy(s, reachingAt(i, plain), plain);\n"
                           "    l.color *= kOwnConstant == 0 ? 1.0 : 0.0;\n"
                           "    return l;" +
                           fixed.substr(at + from.size());
  return litestl::util::string(text.c_str());
}

FrameSettings settings()
{
  FrameSettings s;
  s.width = s.height = kFrame;
  return s;
}

bool draw(Renderer &r, RenderCache &cache, const RenderWorld &w, FrameOutputs *out)
{
  return checkOk(r.render(cache, w, settings(), out), "rendering");
}

int objectIndex(const RenderWorld &w, uint32_t id)
{
  for (int i = 0; i < int(w.objects.size()); i++) {
    if (w.objects[i].id == id) {
      return i;
    }
  }
  return -1;
}

/* Gives object @p id its own shader of @p source, with its fixed values; returns the shader's row. */
int32_t useProgram(RenderWorld &w, uint32_t id, const litestl::util::string &source)
{
  RenderObject &o = w.objects[objectIndex(w, id)];
  RenderShader sh;
  sh.source = source;
  const RenderMaterial &m = o.material;
  for (float v : {m.baseColor[0], m.baseColor[1], m.baseColor[2], m.metallic, m.emission[0], m.emission[1],
                  m.emission[2], m.roughness}) {
    sh.values.append(v);
  }
  w.shaders.append(sh);
  o.material.shader = int32_t(w.shaders.size()) - 1;
  return o.material.shader;
}

/* The largest difference between two readbacks' bytes; 256 when their sizes differ. */
int maxDiff(const gpu::Readback &a, const gpu::Readback &b)
{
  if (a.data.size() != b.data.size()) {
    return 256;
  }
  int worst = 0;
  for (size_t i = 0; i < a.data.size(); i++) {
    const int d = abs(int(a.data[int(i)]) - int(b.data[int(i)]));
    worst = d > worst ? d : worst;
  }
  return worst;
}

void print(const char *what, const FrameCounts &c)
{
  printf("%s: %u compiled in %.1f ms, %u failed; %llu bytes written; %u lists, %u bundles encoded\n", what,
         c.programsCompiled, c.compileMilliseconds, c.programsFailed, (unsigned long long)c.bytesUploaded, c.lists,
         c.bundlesEncoded);
}

void testEqual(Renderer &r)
{
  /* Every object on the program, emission and an exposure other than 1 included: the fixed material's image. */
  RenderWorld fixed = makeScene();
  fixed.objects[objectIndex(fixed, 2)].material.emission = float3(0.5f, 0.2f, 0.1f);
  fixed.shading.exposure = 1.7f;
  RenderWorld w = fixed;
  for (const RenderObject &o : fixed.objects) {
    useProgram(w, o.id, fixedProgram());
  }
  RenderCache a(r.device()), b(r.device());
  FrameOutputs viaFixed, viaProgram;
  if (!draw(r, a, fixed, &viaFixed) || !draw(r, b, w, &viaProgram)) {
    return;
  }
  print("program", viaProgram.counts);
  CHECK(viaProgram.counts.programsCompiled == 1 && viaProgram.counts.programsFailed == 0);
  CHECK(viaProgram.problems.size() == 0 && viaProgram.counts.lists == 1);
  for (const litestl::util::string &p : viaProgram.problems) {
    printf("problem: %s\n", p.c_str());
  }
  const int display = maxDiff(viaFixed.display, viaProgram.display);
  const int toneMapped = maxDiff(viaFixed.toneMapped, viaProgram.toneMapped);
  printf("largest difference from the fixed material: display %d, tone mapped %d\n", display, toneMapped);
  CHECK(display == 0 && toneMapped == 0);
  /* The program, not the fixed fields, drew it: a value in the buffer alone changes the image. */
  RenderWorld changed = w;
  changed.shaders[changed.objects[objectIndex(changed, 2)].material.shader].values[1] = 0.95f;
  RenderCache c(r.device());
  FrameOutputs viaValues;
  if (draw(r, c, changed, &viaValues)) {
    printf("with one value changed in the buffer: largest difference %d\n", maxDiff(viaProgram.display, viaValues.display));
    CHECK(maxDiff(viaProgram.display, viaValues.display) > 0);
  }
}

void testShare(Renderer &r)
{
  /* Two documents, the same program text with their own values: one compile, and each draws its own. */
  RenderWorld first = makeScene(), second = makeScene();
  useProgram(first, 2, fixedProgram());
  second.objects[objectIndex(second, 2)].material.baseColor = float3(0.1f, 0.9f, 0.1f);
  useProgram(second, 2, fixedProgram());
  RenderCache a(r.device()), b(r.device());
  FrameOutputs a1, b1, a2;
  if (!draw(r, a, first, &a1) || !draw(r, b, second, &b1) || !draw(r, a, first, &a2)) {
    return;
  }
  print("first document", a1.counts);
  print("second document", b1.counts);
  CHECK(a1.counts.programsCompiled == 1 && b1.counts.programsCompiled == 0 && a2.counts.programsCompiled == 0);
  CHECK(r.programStats().live == 1);
  CHECK(maxDiff(a1.display, b1.display) > 0);
  CHECK(maxDiff(a1.display, a2.display) == 0 && a2.counts.bytesUploaded == 0 && a2.counts.bundlesEncoded == 0);
}

void testValues(Renderer &r)
{
  RenderWorld w = makeScene();
  useProgram(w, 2, fixedProgram());
  RenderCache cache(r.device());
  FrameOutputs first, same, edited, grown;
  if (!draw(r, cache, w, &first) || !draw(r, cache, w, &same)) {
    return;
  }
  print("unchanged", same.counts);
  CHECK(same.counts.bytesUploaded == 0 && same.counts.bundlesEncoded == 0);
  /* A value edited: one float4 written, nothing re-encoded or compiled. */
  w.shaders[0].values[0] = 0.9f;
  if (!draw(r, cache, w, &edited)) {
    return;
  }
  print("edited", edited.counts);
  CHECK(edited.counts.bytesUploaded == 16 && edited.counts.bundlesEncoded == 0 && edited.counts.programsCompiled == 0);
  /* Three more materials outgrow the buffer: a new one, so the lists' bundles are encoded again. */
  for (uint32_t id : {3u, 4u, 1u}) {
    useProgram(w, id, fixedProgram());
  }
  if (!draw(r, cache, w, &grown)) {
    return;
  }
  print("grown", grown.counts);
  CHECK(grown.counts.bundlesEncoded > 0 && grown.counts.programsCompiled == 0);
  RenderCache fresh(r.device());
  FrameOutputs again;
  if (draw(r, fresh, w, &again)) {
    CHECK(maxDiff(grown.display, again.display) == 0);
  }
}

void testRelease(Renderer &r)
{
  RenderWorld with = makeScene(), without = makeScene();
  useProgram(with, 2, fixedProgram());
  RenderCache cache(r.device());
  FrameOutputs out;
  if (!draw(r, cache, with, &out)) {
    return;
  }
  CHECK(r.programStats().live == 1);
  /* Seven renders without it keep it; the eighth releases it. */
  for (int i = 0; i < 7; i++) {
    draw(r, cache, without, &out);
  }
  CHECK(r.programStats().live == 1);
  draw(r, cache, without, &out);
  printf("after 8 renders without it: %u programs\n", r.programStats().live);
  CHECK(r.programStats().live == 0);
  /* Drawn again: compiled again, and the same image. */
  FrameOutputs back, fresh;
  if (draw(r, cache, with, &back)) {
    RenderCache other(r.device());
    CHECK(back.counts.programsCompiled == 1);
    if (draw(r, other, with, &fresh)) {
      CHECK(maxDiff(back.display, fresh.display) == 0);
    }
  }
}

void testSessions(Renderer &r)
{
  /* 70 structural edits in a row: 70 programs, and the generated session is replaced after 64 modules. */
  RenderWorld w = makeScene();
  const int32_t row = useProgram(w, 2, fixedProgram(0));
  RenderCache cache(r.device());
  FrameOutputs out;
  double total = 0.0;
  for (int i = 1; i <= 70; i++) {
    w.shaders[row].source = fixedProgram(i);
    if (!draw(r, cache, w, &out)) {
      return;
    }
    total += out.counts.compileMilliseconds;
    CHECK(out.counts.programsCompiled == 1 && out.counts.programsFailed == 0);
  }
  const ProgramStats s = r.programStats();
  printf("70 programs in %.0f ms; %u live, %u modules in the session, %u sessions\n", total, s.live, s.sessionModules,
         s.sessions);
  CHECK(s.sessions == 2 && s.sessionModules <= 64 && s.live <= 8);
}

void testOwnConstant(Renderer &r)
{
  /* Id 0 is the version's: a program's own constant there fails to compile, and says why. */
  {
    RenderWorld w = makeScene();
    useProgram(w, 2, ownConstantProgram(0));
    RenderCache c(r.device());
    FrameOutputs out;
    if (!draw(r, c, w, &out)) {
      return;
    }
    bool said = false;
    for (const litestl::util::string &p : out.problems) {
      said = said || strstr(p.c_str(), "'@id' values must be unique") != nullptr;
    }
    printf("own constant at id 0: %u failed, %s\n", out.counts.programsFailed, said ? "said why" : "not said why");
    CHECK(out.counts.programsFailed == 1 && said);
  }
  /* At id 1, drawn with the full version, it keeps its value: only the version's constant is set. */
  RenderWorld fixed = makeScene(), w = makeScene();
  useProgram(w, 2, ownConstantProgram(1));
  RenderCache a(r.device()), b(r.device());
  FrameSettings full = settings();
  full.ao.on = true;
  full.ao.strength = 0.0f;
  FrameOutputs viaFixed, plain, viaFull;
  if (!draw(r, a, fixed, &viaFixed) || !draw(r, b, w, &plain) ||
      !checkOk(r.render(b, w, full, &viaFull), "rendering with AO on")) {
    return;
  }
  for (const litestl::util::string &p : viaFull.problems) {
    printf("problem: %s\n", p.c_str());
  }
  const int againstFixed = maxDiff(viaFixed.display, plain.display);
  const int againstPlain = maxDiff(plain.display, viaFull.display);
  printf("own constant at id 1: largest difference from the fixed material %d, with AO on (strength 0) %d; %u failed\n",
         againstFixed, againstPlain, plain.counts.programsFailed + viaFull.counts.programsFailed);
  CHECK(plain.counts.programsFailed == 0 && viaFull.counts.programsFailed == 0);
  CHECK(againstFixed == 0 && againstPlain == 0);

  /* With shadows from the environment (stage 7), whose constant has the last id, and a soft light, whose frames use the
   * second entry point. Also a program that never calls litBy, so its own code doesn't read that constant. */
  std::string bare = fixedProgram(1).c_str();
  const std::string from = "    return litBy(s, reachingAt(i, shading), shading);";
  bare.replace(bare.find(from), from.size(), "    Lit l = noLight();\n    l.color = s.baseColor;\n    return l;");
  for (bool soft : {false, true}) {
    RenderWorld sky = makeScene(), own = makeScene(), flat = makeScene();
    useProgram(own, 2, ownConstantProgram(1));
    useProgram(flat, 2, litestl::util::string(bare.c_str()));
    for (RenderWorld *each : {&sky, &own, &flat}) {
      if (soft) {
        PointLight ball;
        ball.position = double3(1.5, -1.5, 2.5);
        ball.shape = LightShape::Sphere;
        ball.radius = 0.3f;
        ball.intensity = 6.0f;
        ball.shadowed = true;
        each->lights.points.append(ball);
      }
    }
    FrameSettings s = settings();
    s.accumulate = 4;
    s.environmentShadows = true;
    RenderCache c(r.device()), d(r.device()), e(r.device());
    FrameOutputs viaSky, viaOwn, viaFlat;
    if (!checkOk(r.render(c, sky, s, &viaSky), "the fixed material") || !checkOk(r.render(d, own, s, &viaOwn), "own") ||
        !checkOk(r.render(e, flat, s, &viaFlat), "a program without litBy")) {
      return;
    }
    const int apart = maxDiff(viaSky.display, viaOwn.display);
    printf("with shadows from the environment%s: own constant %d from the fixed material; %u and %u failed\n",
           soft ? " and a soft light" : "", apart, viaOwn.counts.programsFailed, viaFlat.counts.programsFailed);
    CHECK(viaOwn.counts.programsFailed == 0 && viaFlat.counts.programsFailed == 0);
    CHECK(soft || apart == 0);
  }
}

} // namespace

bool runProgramCase(const char *which, Renderer &r)
{
  struct Case {
    const char *name;
    void (*run)(Renderer &);
  };
  static const Case kCases[] = {{"programs_equal", testEqual},
                                {"programs_share", testShare},
                                {"programs_values", testValues},
                                {"programs_release", testRelease},
                                {"programs_sessions", testSessions},
                                {"programs_own_constant", testOwnConstant}};
  for (const Case &c : kCases) {
    if (strcmp(which, c.name) == 0) {
      c.run(r);
      return true;
    }
  }
  return false;
}

} // namespace rtest
