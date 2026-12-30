/* The plan of a frame and the pool's sharing (docs/renderer/frame.md).
 * No GPU: the renderer's pass list and the plan are plain data.
 *
 *   forgedcc_pipeline_tests plan|combinations|lives|samples|samples_whole
 *
 * - plan: each output alone and all together run the expected passes; a pass nobody needs is skipped; a missing
 *   maker, a second maker, a late writer of `id`, a use before the maker and a bundle pass reading a pooled target
 *   are refused, with their names in the text.
 * - combinations: every combination of FrameInfo's switches and the outputs gives a plan, except an output of the
 *   picture without the picture, or the back-face mask without back faces, which are refused.
 * - lives: textures are shared only between targets whose lives don't overlap, an output never shares one with a
 *   later target, a second frame makes nothing, and the default frame takes 68 bytes a pixel.
 * - samples (stage 5): with accumulate above 1, the averaging passes run, the samples' positions are those expected,
 *   and in a quarter of the combinations (all of them with samples_whole, by hand) a run of 2 and of 3 samples,
 *   simulated pass by pass on the textures the pool gives, never
 *   reads a target whose texture another target wrote since, nor copies an output out of one. With soft shadows
 *   (stage 6c) too, whose passes, rates and memory it checks first.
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

  /* Stage 3b: with faces, `prepass_faces` runs in the prepass's place, and only it makes `face` and `copy`. */
  FrameInfo info;
  info.faces = true;
  const std::string faceOnly = ran(f, info, {"face"}), idOnly = ran(f, info, {"id"});
  const std::string withPicture = ran(f, info, {"display", "face"});
  CHECK(ran(f, info, {"copy"}) == "prepass_faces");
  printf("with faces: %s; %s; %s\n", faceOnly.c_str(), idOnly.c_str(), withPicture.c_str());
  CHECK(faceOnly == "prepass_faces" && idOnly == "prepass_faces" && withPicture == "prepass_faces main tone_map");
  info.faces = false;
  Vector<const char *> face;
  face.append("face");
  CHECK(!planFrame(spanOf(f.passes), spanOf(f.targets), info, spanOf(face)).ok());
  Vector<const char *> copy;
  copy.append("copy");
  CHECK(!planFrame(spanOf(f.passes), spanOf(f.targets), info, spanOf(copy)).ok());

  /* Lines and sharpening: `lines` before the tone map, which makes `display_soft` for `sharpen` instead of `display`.
   * The renderer never asks for lines without faces, whose prepass makes what they read. */
  for (int bits = 0; bits < 8; bits++) {
    FrameInfo l;
    l.lines = (bits & 1) != 0;
    l.sharpen = (bits & 2) != 0;
    l.faces = l.lines || (bits & 4) != 0;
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

/* Which target's content each texture holds, as the frame's passes run sample by sample (stage 5). */
struct Simulation {
  const Frame &f;
  const FramePlan &p;
  Vector<int> textureOf; /* by target index, -1 for none */
  Vector<int> holds;     /* by texture: the target whose content it has, -1 for none */
  uint32_t samples = 1;
  int errors = 0;

  int texture(const char *name) const
  {
    const int t = targetIndex(spanOf(f.targets), name);
    return t >= 0 ? textureOf[t] : -1;
  }
  void read(const char *name, const char *by)
  {
    const int x = texture(name);
    const FramePlan::Life *l = p.life(targetIndex(spanOf(f.targets), name));
    if (x >= 0 && !(l != nullptr && l->standIn) && holds[x] != targetIndex(spanOf(f.targets), name)) {
      if (errors++ < 2) {
        printf("  '%s' reads '%s', but its texture holds '%s'\n", by, name,
               holds[x] < 0 ? "nothing" : f.targets[holds[x]].name);
      }
    }
  }
  void write(const char *name)
  {
    const int x = texture(name);
    if (x >= 0) {
      holds[x] = targetIndex(spanOf(f.targets), name);
    }
  }
  /* Pass at @p pos in sample @p i: its reads, then its writes. The averaging passes read and write one sum each. */
  void run(int pos, uint32_t i, const FrameInfo &info)
  {
    const PassDesc &d = f.passes[p.passes[pos]];
    if (strncmp(d.name, "average", 7) == 0) {
      std::vector<const char *> added;
      for (const PassUse &u : d.uses) {
        if (u.kind == UseKind::Needs && (u.when == nullptr || u.when(info))) {
          added.push_back(u.target);
          read(u.target, d.name);
          if (i > 0) {
            read(Renderer::sumTarget(u.target, i - 1), d.name);
          }
        }
      }
      for (const char *drawn : added) {
        write(Renderer::sumTarget(drawn, i));
      }
      return;
    }
    for (const PassUse &u : d.uses) {
      /* Of a sum's two textures, the one that the last sample wrote: radiance_sum_0 after an odd number of them. */
      const char *sum = strstr(u.target, "_sum_");
      if ((u.when == nullptr || u.when(info)) && u.kind != UseKind::Makes && !u.attachment) {
        if (sum == nullptr || uint32_t(sum[5] - '0') == (samples - 1) % 2) {
          read(u.target, d.name);
        }
      }
    }
    for (const PassUse &u : d.uses) {
      if ((u.when == nullptr || u.when(info)) && (u.kind == UseKind::Makes || u.kind == UseKind::Changes)) {
        write(u.target);
      }
    }
  }
};

void testSamples(bool whole)
{
  const Frame f;
  /* The default frame accumulated: the sums live from the first sample's pass to the tone map. */
  FrameInfo info;
  info.sunShadow = true;
  info.accumulate = 16;
  info.samples = 1;
  coredcc::Result<FramePlan> p = plan(f, info, {"display"});
  CHECK(p.ok());
  if (p.ok()) {
    const FramePlan::Life *sum = p->life(targetIndex(spanOf(f.targets), "radiance_sum_1"));
    printf("accumulated: %s, the samples from %d to %d, radiance_sum_1 from %d to %d\n", ran(f, *p).c_str(),
           p->firstSample, p->lastSample, sum ? sum->first : -1, sum ? sum->last : -1);
    CHECK(ran(f, *p) == "sun_shadow main average tone_map" && p->firstSample == 1 && p->lastSample == 2);
    CHECK(sum != nullptr && sum->first == 1 && sum->last == 3);
    /* Its textures: the sums in place of the multisampled targets, which take more. */
    auto bytesOf = [&](const FramePlan &plan, uint32_t samples) {
      Vector<FramePlan::Life> lives;
      Vector<TextureKey> keys, made;
      keysOf(f, plan, 512, samples, &lives, &keys);
      assignTextures(spanOf(lives), spanOf(keys), {}, &made);
      uint64_t bytes = 0;
      for (const TextureKey &k : made) {
        bytes += textureBytes(k);
      }
      return double(bytes) / (512.0 * 512.0);
    };
    FrameInfo single = info;
    single.accumulate = 1;
    single.samples = 4;
    coredcc::Result<FramePlan> one = plan(f, single, {"display"});
    CHECK(one.ok());
    if (one.ok()) {
      const double accumulated = bytesOf(*p, 1), plain = bytesOf(*one, 4);
      printf("accumulated: %.0f bytes a pixel in pooled textures, against %.0f for a single frame\n", accumulated,
             plain);
      CHECK(accumulated == 48.0 && plain == 68.0);
    }
  }
  /* Without AO and lines the prepass runs in sample 0 only, and its outputs are copied there. */
  info.sunShadow = false;
  p = plan(f, info, {"display", "depth"});
  CHECK(p.ok());
  if (p.ok()) {
    const FramePlan::Life *depth = p->life(targetIndex(spanOf(f.targets), "depth"));
    CHECK(ran(f, *p) == "prepass main average tone_map" && p->rates[0] == PassRate::FirstSample);
    CHECK(depth != nullptr && depth->early && depth->first == 0 && depth->last == p->lastSample);
  }
  info.accumulate = 1;
  p = plan(f, info, {"display", "depth"});
  CHECK(p.ok() && ran(f, *p) == "prepass main tone_map");
  CHECK(p.ok() && !p->life(targetIndex(spanOf(f.targets), "depth"))->early);

  /* Soft shadows (stage 6c): four targets and their sums, and the maps drawn in the samples that move their light. */
  FrameInfo soft;
  soft.sunShadow = soft.localShadows = soft.softShadows = true;
  soft.accumulate = 64;
  soft.samples = 1;
  p = plan(f, soft, {"display"});
  CHECK(p.ok());
  if (p.ok()) {
    CHECK(ran(f, *p) == "sun_shadow local_shadows main average average_ratio combine tone_map");
    CHECK(p->rates[0] == PassRate::Once && p->rates[1] == PassRate::PerSample && p->firstSample == 1 && p->lastSample == 4);
    Vector<FramePlan::Life> lives;
    Vector<TextureKey> keys, made;
    keysOf(f, *p, 512, 1, &lives, &keys);
    assignTextures(spanOf(lives), spanOf(keys), {}, &made);
    uint64_t bytes = 0;
    for (const TextureKey &k : made) {
      bytes += textureBytes(k);
    }
    const double pixel = double(bytes) / (512.0 * 512.0);
    printf("soft shadows: %.0f bytes a pixel in %d pooled textures, %.2f GiB at 4096x4096\n", pixel, int(made.size()),
           pixel * 4096.0 * 4096.0 / double(1 << 30));
    /* Four targets of 8, eight sums of 16, the depth, and the display picture; the mean and the tone-mapped picture
     * share the targets' textures. */
    CHECK(pixel == 32.0 + 128.0 + 4.0 + 4.0);
  }
  soft.sunTurns = true;
  p = plan(f, soft, {"display"});
  CHECK(p.ok() && p->rates[0] == PassRate::PerSample && p->rates[1] == PassRate::PerSample);
  /* Shadows from the environment (stage 7): a map in every sample. Alone, one target, one sum and `combine`. */
  soft.environmentShadows = true;
  p = plan(f, soft, {"display"});
  CHECK(p.ok() && ran(f, *p) == "sun_shadow local_shadows environment_shadow main average average_ratio combine tone_map");
  {
    FrameInfo sky;
    sky.environmentShadows = sky.sunShadow = sky.localShadows = sky.ao = true;
    sky.accumulate = 64;
    sky.samples = 1;
    p = plan(f, sky, {"display", "depth"});
    CHECK(p.ok() && ran(f, *p) == "sun_shadow local_shadows environment_shadow prepass ao ao_blur main average combine tone_map");
    CHECK(p.ok() && p->rates[0] == PassRate::Once && p->rates[1] == PassRate::Once && p->rates[2] == PassRate::PerSample);
    sky.picture = false;
    p = plan(f, sky, {"depth"});
    CHECK(p.ok() && ran(f, *p) == "prepass");
  }
  soft.environmentShadows = false;
  soft.softShadows = false;
  p = plan(f, soft, {"display"});
  CHECK(p.ok() && ran(f, *p) == "sun_shadow local_shadows main average tone_map");
  CHECK(p.ok() && p->rates[0] == PassRate::PerSample && p->rates[1] == PassRate::FirstSample);

  /* Made-up lists: a target made before the samples and read in them lives to the last sample; one made in the
   * samples and read after them covers them all; a pass that runs once between the samples is refused. */
  {
    Vector<TargetDesc> t;
    for (const char *n : {"x", "y", "z"}) {
      t.append({n, WGPUTextureFormat_RGBA16Float});
    }
    t.append({"out", WGPUTextureFormat_RGBA8Unorm});
    auto rated = [](PassDesc d, PassRate r) {
      d.rate = r;
      return d;
    };
    Vector<PassDesc> made;
    made.append(pass("before", {{"x", UseKind::Makes}}));
    made.append(rated(pass("first", {{"x", UseKind::Needs}, {"y", UseKind::Makes}}), PassRate::PerSample));
    made.append(rated(pass("second", {{"y", UseKind::Needs}, {"z", UseKind::Makes}}), PassRate::PerSample));
    made.append(pass("after", {{"z", UseKind::Needs}, {"out", UseKind::Makes}}));
    Vector<const char *> out;
    out.append("out");
    FrameInfo four;
    four.accumulate = 4;
    coredcc::Result<FramePlan> mp = planFrame(spanOf(made), spanOf(t), four, spanOf(out));
    CHECK(mp.ok());
    if (mp.ok()) {
      const FramePlan::Life *x = mp->life(0), *y = mp->life(1), *z = mp->life(2);
      printf("made-up: x from %d to %d, y from %d to %d, z from %d to %d\n", x->first, x->last, y->first, y->last,
             z->first, z->last);
      CHECK(x->first == 0 && x->last == 2 && y->first == 1 && y->last == 2 && z->first == 1 && z->last == 3);
    }
    four.accumulate = 1;
    mp = planFrame(spanOf(made), spanOf(t), four, spanOf(out));
    CHECK(mp.ok() && mp->life(0)->last == 1 && mp->life(2)->first == 2);
    Vector<PassDesc> between;
    between.append(rated(pass("first", {{"y", UseKind::Makes}}), PassRate::PerSample));
    between.append(pass("middle", {{"y", UseKind::Needs}, {"z", UseKind::Makes}}));
    between.append(rated(pass("last", {{"z", UseKind::Needs}, {"out", UseKind::Makes}}), PassRate::PerSample));
    CHECK(says(planFrame(spanOf(between), spanOf(t), four, spanOf(out)).status(), {"'middle'", "once"}));
  }

  /* Every combination, simulated. */
  const char *const names[8] = {"display", "depth", "normal", "id", "back_mask", "face", "factor", "radiance"};
  int frames = 0, refused = 0, errors = 0;
  for (int bits = 0; bits < 512; bits++) {
    FrameInfo in;
    in.sunShadow = (bits & 1) != 0;
    in.backFaces = (bits & 2) != 0;
    in.ao = (bits & 4) != 0;
    in.lines = (bits & 8) != 0;
    in.faces = in.lines || (bits & 16) != 0;
    in.sharpen = (bits & 32) != 0;
    in.softShadows = in.localShadows = (bits & 64) != 0;
    in.sunTurns = (bits & 128) != 0;
    in.environmentShadows = (bits & 256) != 0;
    in.samples = 1;
    for (int set = 1; set < 256; set++) {
      /* a quarter of the combinations, scattered over both */
      if (!whole && (uint32_t(bits * 256 + set) * 2654435761u) >> 30 != 0) {
        continue;
      }
      for (uint32_t n : {2u, 3u}) {
        in.accumulate = n;
        Vector<const char *> outputs;
        for (int i = 0; i < 8; i++) {
          if (set & (1 << i)) {
            outputs.append(names[i]);
          }
        }
        coredcc::Result<FramePlan> fp = planFrame(spanOf(f.passes), spanOf(f.targets), in, spanOf(outputs));
        if (!fp.ok()) {
          refused++;
          continue;
        }
        frames++;
        Vector<FramePlan::Life> lives;
        Vector<TextureKey> keys, made;
        keysOf(f, *fp, 512, 1, &lives, &keys);
        const Vector<int> chosen = assignTextures(spanOf(lives), spanOf(keys), {}, &made);
        Simulation sim{f, *fp, {}, {}, n};
        for (int t = 0; t < int(f.targets.size()); t++) {
          sim.textureOf.append(-1);
        }
        for (int li = 0; li < int(lives.size()); li++) {
          sim.textureOf[lives[li].target] = chosen[li];
        }
        for (int x = 0; x < int(made.size()); x++) {
          sim.holds.append(-1);
        }
        const int from = fp->firstSample, to = fp->lastSample;
        auto copies = [&](bool early) {
          for (const char *o : outputs) {
            const FramePlan::Life *l = fp->life(targetIndex(spanOf(f.targets), o));
            if (l != nullptr && l->early == early) {
              sim.read(o, early ? "the copy after sample 0" : "the copy at the end");
            }
          }
        };
        for (uint32_t i = 0; i < n; i++) {
          for (int pos = 0; pos < int(fp->passes.size()); pos++) {
            const bool inSamples = from >= 0 && pos >= from && pos <= to, before = from < 0 || pos < from;
            if (inSamples ? (i > 0 && fp->rates[pos] == PassRate::FirstSample) : !(before ? i == 0 : i + 1 == n)) {
              continue;
            }
            sim.run(pos, i, in);
          }
          if (i == 0) {
            copies(true);
          }
        }
        copies(false);
        if (sim.errors > 0 && errors < 3) {
          printf("  bits %d, outputs %d, %u samples: %s\n", bits, set, n, ran(f, *fp).c_str());
        }
        errors += sim.errors;
      }
    }
  }
  printf("samples: %d accumulated frames simulated, %d refused, %d stale reads\n", frames, refused, errors);
  CHECK(frames > 10000 && errors == 0);
}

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
  else if (strcmp(which, "samples") == 0 || strcmp(which, "samples_whole") == 0) {
    testSamples(strcmp(which, "samples_whole") == 0);
  }
  else {
    printf("usage: forgedcc_pipeline_tests plan|combinations|lives|samples|samples_whole\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
