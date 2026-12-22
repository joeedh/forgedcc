/* The frame as a list of passes on WARP or the hardware adapter (stage 1 of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md, "Tests").
 * - render_outputs_kept: with all five outputs asked for, each is byte for byte the one a frame that asks for it
 *   alone reads back, with 4 samples and with 1: the pool never gives two live targets one texture.
 * - render_picture_off: the renderer's first frame, without the picture, runs the prepass alone and compiles no
 *   program; 20 more release none; its ids, depth and normals are the picture's; after the first picture, turning
 *   the picture off and on encodes no bundle.
 * - render_pool: two sizes alternated 20 times make each texture once; textures unused for 8 renders go; across two
 *   large sizes, the unused textures stay within 256 MiB. */
#include "test_frame.h"

#include "harness.h"
#include "scene.h"

#include <cstdio>
#include <cstring>
#include <string>

using namespace forgedcc;
using namespace forgedcc::render;

namespace rtest {

namespace {

constexpr uint32_t kFrame = 128;

/* The fixed material's shading as a program, so that the frame has one to compile. */
const char *kProgram = R"(import mesh_interface;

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

/* The test scene, shadowed, with the sphere drawn by kProgram. */
RenderWorld sceneWithProgram()
{
  RenderWorld w = makeScene();
  w.lights.sun.shadowed = true;
  for (RenderObject &o : w.objects) {
    if (o.id != kSphere) {
      continue;
    }
    RenderShader sh;
    sh.source = kProgram;
    const RenderMaterial &m = o.material;
    for (float v : {m.baseColor[0], m.baseColor[1], m.baseColor[2], m.metallic, m.emission[0], m.emission[1],
                    m.emission[2], m.roughness})
    {
      sh.values.append(v);
    }
    w.shaders.append(sh);
    o.material.shader = int32_t(w.shaders.size()) - 1;
  }
  return w;
}

bool same(const gpu::Readback &a, const gpu::Readback &b)
{
  return a.data.size() > 0 && a.data.size() == b.data.size() && memcmp(a.data.data(), b.data.data(), a.data.size()) == 0;
}

std::string passes(const FrameOutputs &out)
{
  std::string s;
  for (const char *p : out.passes) {
    s += (s.empty() ? "" : " ") + std::string(p);
  }
  return s;
}

void testOutputsKept(Renderer &r)
{
  const RenderWorld w = sceneWithProgram();
  for (uint32_t samples : {4u, 1u}) {
    RenderCache cache(r.device());
    FrameSettings all;
    all.width = all.height = kFrame;
    all.samples = samples;
    all.outputs.depth = all.outputs.normal = all.outputs.id = true;
    FrameOutputs together;
    if (!checkOk(r.render(cache, w, all, &together), "all five")) {
      return;
    }
    printf("%u samples, all five: %s\n", samples, passes(together).c_str());
    CHECK(passes(together) == "sun_shadow prepass main tone_map");
    struct Alone {
      const char *name;
      gpu::Readback FrameOutputs::*field;
      bool OutputSet::*flag;
    };
    const Alone alone[] = {{"tone_mapped", &FrameOutputs::toneMapped, &OutputSet::toneMapped},
                           {"display", &FrameOutputs::display, &OutputSet::display},
                           {"depth", &FrameOutputs::depth, &OutputSet::depth},
                           {"normal", &FrameOutputs::normal, &OutputSet::normal},
                           {"id", &FrameOutputs::id, &OutputSet::id}};
    for (const Alone &a : alone) {
      FrameSettings one = all;
      one.outputs = OutputSet();
      one.outputs.display = one.outputs.toneMapped = false;
      one.outputs.*a.flag = true;
      FrameOutputs out;
      if (!checkOk(r.render(cache, w, one, &out), a.name)) {
        return;
      }
      const bool equal = same(together.*a.field, out.*a.field);
      printf("  %-12s alone: %s; %s\n", a.name, passes(out).c_str(), equal ? "the same" : "DIFFERENT");
      CHECK(equal);
    }
  }
}

void testPictureOff(Renderer &r)
{
  const RenderWorld w = sceneWithProgram();
  RenderCache cache(r.device());
  FrameSettings off;
  off.width = off.height = kFrame;
  off.picture = false;
  off.outputs.display = off.outputs.toneMapped = false;
  off.outputs.depth = off.outputs.normal = off.outputs.id = true;
  FrameOutputs first;
  if (!checkOk(r.render(cache, w, off, &first), "the first frame, without the picture")) {
    return;
  }
  const ProgramStats before = r.programStats();
  printf("without the picture: %s; %u programs compiled, %u kept, %u modules; shadow %s\n", passes(first).c_str(),
         first.counts.programsCompiled, before.live, before.sessionModules, first.shadow.valid ? "valid" : "not valid");
  CHECK(passes(first) == "prepass");
  CHECK(first.counts.programsCompiled == 0 && before.sessionModules == 0 && before.live == 1);
  CHECK(!first.shadow.valid && first.display.data.size() == 0);
  for (int i = 0; i < 20; i++) {
    FrameOutputs again;
    checkOk(r.render(cache, w, off, &again), "again without the picture");
    CHECK(again.counts.programsCompiled == 0 && again.counts.bundlesEncoded == 0);
  }
  CHECK(r.programStats().live == 1 && r.programStats().sessionModules == 0);

  FrameSettings on = off;
  on.picture = true;
  on.outputs.display = true;
  FrameOutputs pictured;
  if (!checkOk(r.render(cache, w, on, &pictured), "with the picture")) {
    return;
  }
  printf("with the picture: %s; %u programs compiled, %u bundles encoded\n", passes(pictured).c_str(),
         pictured.counts.programsCompiled, pictured.counts.bundlesEncoded);
  CHECK(passes(pictured) == "sun_shadow prepass main tone_map" && pictured.counts.programsCompiled == 1);
  CHECK(same(first.id, pictured.id) && same(first.depth, pictured.depth) && same(first.normal, pictured.normal));

  /* After the first picture, group 0 has the real map and cubes: switching back and forth encodes nothing. */
  for (int i = 0; i < 6; i++) {
    FrameOutputs out;
    checkOk(r.render(cache, w, i % 2 == 0 ? off : on, &out), "switching");
    printf("  %s: %u bundles encoded, %llu bytes written\n", i % 2 == 0 ? "off" : "on ", out.counts.bundlesEncoded,
           (unsigned long long)out.counts.bytesUploaded);
    CHECK(out.counts.bundlesEncoded == 0 && same(out.id, pictured.id));
  }
}

void testPool(Renderer &r)
{
  const RenderWorld w = makeScene();
  RenderCache cache(r.device());
  auto frame = [&](uint32_t size) {
    FrameSettings s;
    s.width = s.height = size;
    s.outputs.toneMapped = false;
    FrameOutputs out;
    return checkOk(r.render(cache, w, s, &out), "a frame");
  };
  frame(256);
  frame(320);
  const pipeline::PoolStats two = r.poolStats();
  for (int i = 0; i < 20; i++) {
    frame(i % 2 == 0 ? 256 : 320);
  }
  const pipeline::PoolStats alternated = r.poolStats();
  printf("two sizes: %u textures made, %u live; after 20 more frames, %u made, %u destroyed\n", two.made, two.live,
         alternated.made, alternated.destroyed);
  CHECK(alternated.made == two.made && alternated.destroyed == 0 && two.live == two.made);

  /* 384² for 8 renders: the others' textures are gone. */
  for (int i = 0; i < 8; i++) {
    frame(384);
  }
  const pipeline::PoolStats moved = r.poolStats();
  printf("after 8 frames at 384: %u live, %llu bytes, %llu of them unused; %u destroyed\n", moved.live,
         (unsigned long long)moved.liveBytes, (unsigned long long)moved.unusedBytes, moved.destroyed);
  CHECK(moved.unusedBytes == 0 && moved.destroyed == two.made);

  /* Two large sizes: the first's textures, 272 MiB, can't all be kept. */
  constexpr uint64_t kMiB = 1ull << 20;
  frame(2048);
  frame(2000);
  const pipeline::PoolStats large = r.poolStats();
  printf("2048 then 2000: %llu MiB live, %llu MiB unused\n", (unsigned long long)(large.liveBytes / kMiB),
         (unsigned long long)(large.unusedBytes / kMiB));
  CHECK(large.unusedBytes <= pipeline::TargetPool::kKeptBytes);
  CHECK(large.liveBytes <= 68ull * 2000 * 2000 + pipeline::TargetPool::kKeptBytes);
}

} // namespace

bool runFrameCase(const char *which, Renderer &r)
{
  if (runBackFaceCase(which, r)) {
    return true;
  }
  struct Case {
    const char *name;
    void (*run)(Renderer &);
  };
  static const Case kCases[] = {
      {"outputs_kept", testOutputsKept}, {"picture_off", testPictureOff}, {"pool", testPool}};
  for (const Case &c : kCases) {
    if (strcmp(which, c.name) == 0) {
      c.run(r);
      return true;
    }
  }
  return false;
}

} // namespace rtest
