/* The plan of a frame and the pool's sharing (stage 1 of docs/plans/2026-12-17-renderer-pipeline-implementation.md).
 * No GPU: the renderer's pass list and the plan are plain data.
 *
 *   forgedcc_pipeline_tests plan|combinations|lives
 *
 * - plan: each output alone and all together run the expected passes; a pass nobody needs is skipped; a missing
 *   maker, a second maker, a late writer of `id`, a use before the maker and a bundle pass reading a pooled target
 *   are refused, with their names in the text.
 * - combinations: every combination of FrameInfo's switches and the outputs gives a plan, except an output of the
 *   picture without the picture, or the back-face mask without back faces, which are refused.
 * - lives: textures are shared only between targets whose lives don't overlap, an output never shares one with a
 *   later target, a second frame makes nothing, and the default frame takes 68 bytes a pixel.
 * Exits 0 on success, 1 on a failure. */
#include "forgedcc/render/pipeline/plan.h"
#include "forgedcc/render/pipeline/targets.h"
#include "forgedcc/render/renderer.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace forgedcc::render;
using namespace forgedcc::render::pipeline;
using litestl::util::Vector;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

struct Frame {
  Vector<PassDesc> passes = Renderer::framePasses();
  Vector<TargetDesc> targets = Renderer::frameTargets();
};

coredcc::Result<FramePlan> plan(const Frame &f, const FrameInfo &info, std::initializer_list<const char *> outputs)
{
  Vector<const char *> o;
  for (const char *n : outputs) {
    o.append(n);
  }
  return planFrame(spanOf(f.passes), spanOf(f.targets), info, spanOf(o));
}

/* The names of the passes that run, joined by spaces. */
std::string ran(const Frame &f, const FramePlan &p)
{
  std::string s;
  for (int i : p.passes) {
    s += (s.empty() ? "" : " ") + std::string(f.passes[i].name);
  }
  return s;
}

std::string ran(const Frame &f, const FrameInfo &info, std::initializer_list<const char *> outputs)
{
  coredcc::Result<FramePlan> p = plan(f, info, outputs);
  return p.ok() ? ran(f, *p) : std::string("error: ") + p.status().message();
}

bool says(const coredcc::Status &s, std::initializer_list<const char *> words)
{
  printf("  refused: %s\n", s.message());
  if (s.ok()) {
    return false;
  }
  for (const char *w : words) {
    if (strstr(s.message(), w) == nullptr) {
      return false;
    }
  }
  return true;
}

void noEncode(FrameContext &, WGPUCommandEncoder) {}

PassDesc pass(const char *name, std::initializer_list<PassUse> uses, bool bundles = false)
{
  PassDesc p;
  p.name = name;
  p.uses = uses;
  p.encode = noEncode;
  p.bundles = bundles;
  return p;
}

bool always(const FrameInfo &)
{
  return true;
}

void testPlan()
{
  const Frame f;
  CHECK(checkPasses(spanOf(f.passes), spanOf(f.targets)).ok());
  FrameInfo info;
  info.sunShadow = true;
  struct Case {
    std::vector<const char *> outputs;
    const char *passes;
  };
  const Case expected[] = {
      {{"display"}, "sun_shadow main tone_map"},
      {{"tone_mapped"}, "sun_shadow main tone_map"},
      {{"depth"}, "prepass"},
      {{"normal"}, "prepass"},
      {{"id"}, "prepass"},
      {{"tone_mapped", "display", "depth", "normal", "id"}, "sun_shadow prepass main tone_map"},
  };
  for (const Case &c : expected) {
    Vector<const char *> outputs;
    for (const char *o : c.outputs) {
      outputs.append(o);
    }
    coredcc::Result<FramePlan> p = planFrame(spanOf(f.passes), spanOf(f.targets), info, spanOf(outputs));
    const std::string got = p.ok() ? ran(f, *p) : std::string("error: ") + p.status().message();
    printf("%-32s %s\n", (c.outputs[0] + std::string(c.outputs.size() > 1 ? " and the rest" : "")).c_str(),
           got.c_str());
    CHECK(got == c.passes);
  }
  info.sunShadow = false;
  CHECK(ran(f, info, {"display"}) == "main tone_map");
  info.picture = false;
  CHECK(ran(f, info, {"id", "depth"}) == "prepass");
  CHECK(ran(f, info, {}) == "");
  CHECK(says(plan(f, info, {"display"}).status(), {"'display'", "no pass"}));

  /* The main pass reads the sun's map; without the shadow pass, it is a stand-in. */
  info.picture = true;
  coredcc::Result<FramePlan> p = plan(f, info, {"display"});
  const FramePlan::Life *map = p.ok() ? p->life(targetIndex(spanOf(f.targets), "sun_map")) : nullptr;
  CHECK(map != nullptr && map->standIn);

  /* Made-up lists: what planFrame and checkPasses refuse. */
  Vector<TargetDesc> targets;
  targets.append({"x", WGPUTextureFormat_RGBA16Float});
  targets.append({"id", WGPUTextureFormat_R32Uint});
  targets.append({"out", WGPUTextureFormat_RGBA8Unorm});
  Vector<PassDesc> missing;
  missing.append(pass("finish", {{"x", UseKind::Needs}, {"out", UseKind::Makes}}));
  Vector<const char *> out;
  out.append("out");
  CHECK(says(planFrame(spanOf(missing), spanOf(targets), info, spanOf(out)).status(), {"'finish'", "'x'"}));
  CHECK(says(checkPasses(spanOf(missing), spanOf(targets)), {"'finish'", "'x'"}));

  Vector<PassDesc> twice;
  twice.append(pass("first", {{"x", UseKind::Makes, always}}));
  twice.append(pass("second", {{"x", UseKind::Makes, always}, {"out", UseKind::Makes}}));
  twice.append(pass("finish", {{"x", UseKind::Needs}}));
  Vector<PassDesc> twiceAlways;
  twiceAlways.append(pass("first", {{"x", UseKind::Makes}}));
  twiceAlways.append(pass("second", {{"x", UseKind::Makes}, {"out", UseKind::Makes}}));
  CHECK(checkPasses(spanOf(twice), spanOf(targets)).ok());
  CHECK(says(checkPasses(spanOf(twiceAlways), spanOf(targets)), {"'first'", "'second'", "'x'"}));
  /* Both run, since each changes the output, and both make `x`: the frame is refused. */
  Vector<PassDesc> both;
  both.append(pass("first", {{"x", UseKind::Makes, always}, {"out", UseKind::Changes, always}}));
  both.append(pass("second", {{"x", UseKind::Makes, always}, {"out", UseKind::Changes}}));
  both.append(pass("start", {{"out", UseKind::Makes}}));
  Vector<PassDesc> ordered;
  ordered.append(both[2]);
  ordered.append(both[0]);
  ordered.append(both[1]);
  CHECK(says(planFrame(spanOf(ordered), spanOf(targets), info, spanOf(out)).status(), {"'first'", "'second'", "'x'"}));

  Vector<PassDesc> lateId;
  lateId.append(pass("prepass", {{"id", UseKind::Makes}}));
  lateId.append(pass("outline", {{"id", UseKind::Changes}}));
  CHECK(says(checkPasses(spanOf(lateId), spanOf(targets)), {"'outline'", "'id'"}));

  Vector<PassDesc> early;
  early.append(pass("use", {{"x", UseKind::Reads}}));
  early.append(pass("make", {{"x", UseKind::Makes}}));
  CHECK(says(checkPasses(spanOf(early), spanOf(targets)), {"'use'", "'x'", "'make'"}));

  Vector<PassDesc> bundled;
  bundled.append(pass("make", {{"x", UseKind::Makes}}));
  bundled.append(pass("draw", {{"x", UseKind::Reads}}, true));
  CHECK(says(checkPasses(spanOf(bundled), spanOf(targets)), {"'draw'", "'x'", "pooled"}));
}

void testCombinations()
{
  const Frame f;
  const char *const names[6] = {"tone_mapped", "display", "depth", "normal", "id", "back_mask"};
  int plans = 0, refused = 0;
  for (int bits = 0; bits < 16; bits++) {
    FrameInfo info;
    info.picture = (bits & 1) != 0;
    info.sunShadow = (bits & 2) != 0;
    info.samples = (bits & 4) ? 4 : 1;
    info.backFaces = (bits & 8) != 0;
    for (int set = 0; set < 64; set++) {
      Vector<const char *> outputs;
      for (int i = 0; i < 6; i++) {
        if (set & (1 << i)) {
          outputs.append(names[i]);
        }
      }
      coredcc::Result<FramePlan> p = planFrame(spanOf(f.passes), spanOf(f.targets), info, spanOf(outputs));
      const bool wantsPicture = (set & 3) != 0, wantsPrepass = (set & 28) != 0, wantsMask = (set & 32) != 0;
      if ((wantsPicture && !info.picture) || (wantsMask && !info.backFaces)) {
        CHECK(!p.ok());
        refused++;
        continue;
      }
      CHECK(p.ok());
      if (!p.ok()) {
        printf("  %s\n", p.status().message());
        continue;
      }
      plans++;
      const std::string r = ran(f, *p);
      /* The back faces are drawn for the mask, or for the picture to mark them. */
      const bool backFaces = info.backFaces && (wantsMask || wantsPicture);
      std::string expect;
      auto add = [&](bool on, const char *name) {
        expect += on ? (expect.empty() ? "" : " ") + std::string(name) : std::string();
      };
      add(wantsPicture && info.sunShadow, "sun_shadow");
      add(wantsPrepass || backFaces, "prepass");
      add(backFaces, "back_faces");
      add(wantsPicture, "main");
      add(wantsPicture, "tone_map");
      CHECK(r == expect);
      if (r != expect) {
        printf("  bits %d, outputs %d: ran \"%s\", expected \"%s\"\n", bits, set, r.c_str(), expect.c_str());
      }
    }
  }
  printf("%d plans, %d refused\n", plans, refused);
  /* Without back faces, as before stage 2b: 160 plans of the first 32 output sets, and the mask refused. With them,
   * 4 * 64 + 4 * 16 plans. */
  CHECK(plans == 160 + 320 && refused == 16 * 64 - 480);

  /* Stage 3b: with faces, `prepass_faces` runs in the prepass's place, and only it makes `face`. */
  FrameInfo info;
  info.faces = true;
  const std::string faceOnly = ran(f, info, {"face"}), idOnly = ran(f, info, {"id"});
  const std::string withPicture = ran(f, info, {"display", "face"});
  printf("with faces: %s; %s; %s\n", faceOnly.c_str(), idOnly.c_str(), withPicture.c_str());
  CHECK(faceOnly == "prepass_faces" && idOnly == "prepass_faces" && withPicture == "prepass_faces main tone_map");
  info.faces = false;
  Vector<const char *> face;
  face.append("face");
  CHECK(!planFrame(spanOf(f.passes), spanOf(f.targets), info, spanOf(face)).ok());

  /* Lines and sharpening: `lines` before the tone map, which makes `display_soft` for `sharpen` instead of `display`. */
  for (int bits = 0; bits < 8; bits++) {
    FrameInfo l;
    l.lines = (bits & 1) != 0;
    l.sharpen = (bits & 2) != 0;
    l.faces = (bits & 4) != 0;
    const char *prepass = l.faces ? "prepass_faces" : "prepass";
    const std::string picture = ran(f, l, {"display"}), ids = ran(f, l, {"id"});
    std::string expect = l.lines ? std::string(prepass) + " main lines tone_map" : std::string("main tone_map");
    expect += l.sharpen ? " sharpen" : "";
    printf("lines %d, sharpen %d, faces %d: %s; ids alone: %s\n", int(l.lines), int(l.sharpen), int(l.faces),
           picture.c_str(), ids.c_str());
    CHECK(picture == expect && ids == prepass);
    Vector<const char *> factor;
    factor.append("factor");
    coredcc::Result<FramePlan> fp = planFrame(spanOf(f.passes), spanOf(f.targets), l, spanOf(factor));
    CHECK(fp.ok() == l.lines);
    CHECK(!fp.ok() || ran(f, *fp) == std::string(prepass) + " lines");
  }
}

/* The pooled lives of @p p and their keys, at @p size² with @p samples. */
void keysOf(const Frame &f, const FramePlan &p, uint32_t size, uint32_t samples, Vector<FramePlan::Life> *lives,
            Vector<TextureKey> *keys)
{
  Vector<const char *> all;
  for (const char *n : {"tone_mapped", "display", "depth", "normal", "id", "back_mask"}) {
    all.append(n);
  }
  const Vector<WGPUTextureUsage> usages = targetUsages(spanOf(f.passes), spanOf(f.targets), spanOf(all));
  for (const FramePlan::Life &l : p.targets) {
    const TargetDesc &d = f.targets[l.target];
    if (!d.pooled) {
      continue;
    }
    TextureKey k;
    k.format = d.format;
    k.width = k.height = l.standIn ? 1 : size;
    k.samples = d.multisampled ? samples : 1;
    k.usage = usages[l.target];
    lives->append(l);
    keys->append(k);
  }
}

void testLives()
{
  const Frame f;
  const char *const names[6] = {"tone_mapped", "display", "depth", "normal", "id", "back_mask"};
  int shared = 0;
  for (int bits = 0; bits < 8; bits++) {
    FrameInfo info;
    info.sunShadow = (bits & 1) != 0;
    info.samples = (bits & 2) ? 4 : 1;
    info.backFaces = (bits & 4) != 0;
    for (int set = 1; set < (info.backFaces ? 64 : 32); set++) {
      Vector<const char *> outputs;
      for (int i = 0; i < 6; i++) {
        if (set & (1 << i)) {
          outputs.append(names[i]);
        }
      }
      coredcc::Result<FramePlan> p = planFrame(spanOf(f.passes), spanOf(f.targets), info, spanOf(outputs));
      if (!p.ok()) {
        CHECK(p.ok());
        continue;
      }
      Vector<FramePlan::Life> lives;
      Vector<TextureKey> keys, made;
      keysOf(f, *p, 512, info.samples, &lives, &keys);
      const Vector<int> chosen = assignTextures(spanOf(lives), spanOf(keys), {}, &made);
      for (int a = 0; a < int(lives.size()); a++) {
        for (int b = a + 1; b < int(lives.size()); b++) {
          if (chosen[a] != chosen[b]) {
            continue;
          }
          shared++;
          const FramePlan::Life &x = lives[a], &y = lives[b];
          CHECK(x.last < y.first || y.last < x.first);
          CHECK(keys[a] == keys[b]);
        }
      }
      /* The next frame, with the same plan, takes the same textures and makes none. */
      Vector<KeptTexture> kept;
      for (int n = 0; n < int(made.size()); n++) {
        KeptTexture k;
        k.key = made[n];
        k.lastUsed = 1;
        for (int li = 0; li < int(lives.size()); li++) {
          k.lastTarget = chosen[li] == n ? lives[li].target : k.lastTarget;
        }
        kept.append(k);
      }
      Vector<TextureKey> again;
      const Vector<int> second = assignTextures(spanOf(lives), spanOf(keys), spanOf(kept), &again);
      CHECK(again.size() == 0);
      for (int li = 0; li < int(lives.size()); li++) {
        CHECK(second[li] == chosen[li]);
      }
    }
  }
  printf("%d pairs of targets shared a texture\n", shared);
  CHECK(shared > 0);

  /* The default frame: the picture alone, 4 samples. */
  FrameInfo info;
  info.sunShadow = true;
  Vector<const char *> display;
  display.append("display");
  coredcc::Result<FramePlan> p = planFrame(spanOf(f.passes), spanOf(f.targets), info, spanOf(display));
  CHECK(p.ok());
  if (p.ok()) {
    Vector<FramePlan::Life> lives;
    Vector<TextureKey> keys, made;
    keysOf(f, *p, 512, 4, &lives, &keys);
    assignTextures(spanOf(lives), spanOf(keys), {}, &made);
    uint64_t bytes = 0;
    for (const TextureKey &k : made) {
      bytes += textureBytes(k);
    }
    printf("the default frame: %.1f bytes a pixel in %d textures\n", double(bytes) / (512.0 * 512.0),
           int(made.size()));
    CHECK(bytes == 68ull * 512 * 512);
  }
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const char *which = argc > 1 ? argv[1] : "";
  if (strcmp(which, "plan") == 0) {
    testPlan();
  }
  else if (strcmp(which, "combinations") == 0) {
    testCombinations();
  }
  else if (strcmp(which, "lives") == 0) {
    testLives();
  }
  else {
    printf("usage: forgedcc_pipeline_tests plan|combinations|lives\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
