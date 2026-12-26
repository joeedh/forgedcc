/* The renderer's material programs (C4, docs/plans/2026-12-13-c4-shading-networks.md §6): Slang source from the
 * world's shaders, found by its text, compiled the first time a picture draws it, and released when unused. A text
 * defines `litAt`; the entry points are appended here (see
 * docs/renderer/frame.md). */
#include "forgedcc/gpu/embedded_files.h"
#include "forgedcc/render/renderer.h"

#include <chrono>
#include <cstdio>
#include <cstring>

FORGEDCC_EMBEDDED_FILES(render_shaders)

namespace forgedcc::render {

using coredcc::Status;
using litestl::util::string;
using litestl::util::Vector;

namespace {

/* Generated modules per Slang session: each stays loaded until its session goes. */
constexpr uint32_t kModulesPerSession = 64;
/* A program in none of this many renders (of any document) is released; once compiled, only when it was in none of
 * as many pictures either, so that calls without the picture don't release what pictures use. */
constexpr uint64_t kUnusedRenders = 8;

/* The program version's specialization constant (mesh_interface.slang) as Slang writes it in WGSL. */
const char *const kVersionOverride = "@id(0) override kProgramVersion_0";

/* The pass scatter_light's entry points: plain, separate (soft shadows), and the same with the base color's target. */
const char *const kScatterEntries[4] = {"scatterFragment", "scatterSeparateFragment", "scatterTintFragment",
                                        "scatterTintSeparateFragment"};

/* What every program's text gets before it is compiled: its entry points, which call its litAt. One that reads UV sets
 * has its own vertex shader too, with a buffer a set, and copies the fragment's UVs into the text's `uv0` and on. */
string withEntryPoints(const string &source, uint32_t uvSets, bool scatters)
{
  char line[96];
  string text = source + "\n// The entry points, appended by the renderer (render/programs.cc).\n";
  string copies = "    FragmentIn f;\n"
                  "    f.clip = i.clip;\n"
                  "    f.position = i.position;\n"
                  "    f.normal = i.normal;\n"
                  "    f.local = i.local;\n"
                  "    f.slot = i.instance / kCopiesPerSlot;\n"
                  "    f.copy = i.instance % kCopiesPerSlot;\n";
  const char *input = "VertexOut";
  if (uvSets > 0) {
    input = "UvVertexOut";
    /* The locations are written out, as the pipeline's buffers are set by them. The UVs' semantics have a letter: Slang
     * adds a number at a semantic's end to the location (docs/debugging.md). */
    string in = "struct UvVertexIn\n{\n    [[vk::location(0)]] float3 position : POSITION;\n"
                "    [[vk::location(1)]] float3 normal : NORMAL;\n";
    string out = "struct UvVertexOut\n{\n    float4 clip : SV_Position;\n"
                 "    [[vk::location(0)]] float3 position : RELATIVE_POSITION;\n"
                 "    [[vk::location(1)]] float3 normal : NORMAL;\n"
                 "    [[vk::location(2)]] float3 local : LOCAL_POSITION;\n"
                 "    [[vk::location(3)]] nointerpolation uint instance : SLOT;\n";
    string vertex = "[shader(\"vertex\")]\nUvVertexOut uvVertex(UvVertexIn i, uint instance : SV_InstanceID)\n{\n"
                    "    FragmentIn t = placeVertex(i.position, i.normal, instance);\n    UvVertexOut r;\n"
                    "    r.clip = t.clip;\n"
                    "    r.position = t.position;\n    r.normal = t.normal;\n    r.local = t.local;\n"
                    "    r.instance = instance;\n";
    for (uint32_t k = 0; k < uvSets; k++) {
      snprintf(line, sizeof(line), "    [[vk::location(%u)]] float2 uv%u : UV_%c;\n", 2 + k, k, int('A' + k));
      in += line;
      snprintf(line, sizeof(line), "    [[vk::location(%u)]] float2 uv%u : UV_%c;\n", 4 + k, k, int('A' + k));
      out += line;
      snprintf(line, sizeof(line), "    r.uv%u = i.uv%u;\n", k, k);
      vertex += line;
      snprintf(line, sizeof(line), "    uv%u = i.uv%u;\n", k, k);
      copies += line;
    }
    text += in + "};\n" + out + "};\n" + vertex + "    return r;\n}\n";
  }
  text += string("[shader(\"fragment\")]\nfloat4 mainFragment(") + input + " i) : SV_Target\n{\n" + copies +
          "    return oneTarget(litAt(f, shadingOf(kProgramVersion, false, false)));\n}\n";
  text += string("[shader(\"fragment\")]\nSeparateOut separateFragment(") + input + " i)\n{\n" + copies +
          "    return fourTargets(litAt(f, shadingOf(kSized, true, false)));\n}\n";
  /* The pass scatter_light's, only in a program that scatters, as mesh.slang has them. */
  if (scatters) {
    for (int k = 0; k < 4; k++) {
      const bool tint = k >= 2, separate = k % 2 == 1;
      text += string("[shader(\"fragment\")]\n") + (tint ? "ScatterTintOut " : "ScatterOut ") + kScatterEntries[k] +
              "(" + input + " i)\n{\n" + copies + "    return " + (tint ? "scatterTintTargets" : "scatterTargets") +
              "(f, litAt(f, shadingOf(" + (separate ? "kSized, true" : "kProgramVersion, false") + ", true)));\n}\n";
    }
  }
  return text;
}

uint64_t hashText(const string &text)
{
  uint64_t h = 0xcbf29ce484222325ull;
  for (size_t i = 0; i < text.size(); i++) {
    h = (h ^ uint8_t(text[i])) * 0x100000001b3ull;
  }
  return h;
}

} // namespace

void Renderer::releaseProgram(Program &p)
{
  for (int i = int(keyed_.size()) - 1; i >= 0; i--) {
    if (keyed_[i].key.program == p.id) {
      pipelines_.release(keyed_[i].pipeline);
      keyed_.remove_at(i);
    }
  }
  if (p.module != nullptr) {
    wgpuShaderModuleRelease(p.module);
    p.module = nullptr;
  }
}

void Renderer::programIds(const RenderWorld &world, bool picture, Vector<uint32_t> *ids)
{
  renders_++;
  pictures_ += picture ? 1 : 0;
  ids->clear();
  for (const RenderShader &shader : world.shaders) {
    const uint64_t hash = hashText(shader.source);
    Program *p = nullptr;
    for (Program &have : programs_) {
      if (have.hash == hash && have.uvSets == shader.uvSets.size() && have.source == shader.source) {
        p = &have;
      }
    }
    if (p == nullptr) {
      Program made;
      made.id = nextProgram_++;
      made.hash = hash;
      made.source = shader.source;
      made.uvSets = uint32_t(shader.uvSets.size());
      made.scatters = shader.scatters;
      programs_.append(made);
      p = &programs_.last();
    }
    p->lastRender = renders_;
    if (picture) {
      p->lastPicture = pictures_;
    }
    ids->append(p->id);
  }
}

void Renderer::requestPrograms(const RenderWorld &world, uint32_t samples, ProgramVersion version, FrameOutputs *out)
{
  const auto start = std::chrono::steady_clock::now();
  for (const RenderShader &shader : world.shaders) {
    const uint64_t hash = hashText(shader.source);
    Program *p = nullptr;
    for (Program &have : programs_) {
      if (have.hash == hash && have.uvSets == shader.uvSets.size() && have.source == shader.source) {
        p = &have;
      }
    }
    if (p == nullptr) {
      continue; /* programIds added every one */
    }
    bool counted = false;
    if (!p->compiled) {
      if (sessionModules_ >= kModulesPerSession) {
        Status s = compiler_.newSession(Vector<const gpu::EmbeddedFiles *>({&embedded::render_shaders}),
                                        gpu::SessionKind::Generated);
        if (s.ok()) {
          sessionModules_ = 0;
          sessions_++;
        }
      }
      char name[32];
      snprintf(name, sizeof(name), "material_%u", modulesMade_++);
      sessionModules_++;
      const string text = withEntryPoints(shader.source, p->uvSets, p->scatters);
      string wgsl;
      Vector<const char *> entryPoints({"mainFragment", "separateFragment"});
      for (int k = 0; k < 4 && p->scatters; k++) {
        entryPoints.append(kScatterEntries[k]);
      }
      if (p->uvSets > 0) {
        entryPoints.append("uvVertex");
      }
      Status s = gpu::compileSourceForLayout(device_, compiler_, name, text.c_str(), entryPoints, mainLayout_,
                                             gpu::SessionKind::Generated, &p->module, &wgsl);
      if (!s.ok()) {
        p->error = s.message();
      }
      /* Slang writes the version as `@id(0) override kProgramVersion_0`, and leaves it out when the code doesn't read
       * it. Matched by name, so that a program's own constant with id 0 isn't taken for it. */
      p->versioned = strstr(wgsl.c_str(), kVersionOverride) != nullptr;
      p->compiled = true;
      out->counts.programsCompiled++;
      counted = true;
    }
    if (p->module == nullptr) {
      continue;
    }
    /* Only the version, samples and targets this frame draws with; the others when a frame needs them. A version not
     * drawn before counts as one made, and so do the four targets of soft shadows and
     * the shadows from the environment. */
    const ProgramKey key = keyFor(frameKey(p->id, version, samples, mainTargets_));
    bool seen = false;
    for (const KeyedPipeline &k : keyed_) {
      seen = seen || (k.key.program == key.program && k.key.version == key.version && k.key.targets == key.targets &&
                      k.key.environment == key.environment && k.key.gathered == key.gathered);
    }
    if (!seen && !counted) {
      out->counts.programsCompiled++;
    }
    pipelineFor(key);
    if (p->scatters) {
      requestScatter(p->id, samples);
    }
  }
  out->counts.compileMilliseconds =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

void Renderer::agePrograms()
{
  for (int i = int(programs_.size()) - 1; i >= 0; i--) {
    const Program &p = programs_[i];
    const bool oldRender = renders_ - p.lastRender >= kUnusedRenders;
    const bool oldPicture = pictures_ - p.lastPicture >= kUnusedRenders;
    if (oldRender && (!p.compiled || oldPicture)) {
      releaseProgram(programs_[i]);
      programs_.remove_at(i);
    }
  }
}

ProgramStats Renderer::programStats() const
{
  ProgramStats s;
  s.live = uint32_t(programs_.size());
  s.sessionModules = sessionModules_;
  s.sessions = sessions_;
  return s;
}

int Renderer::mainPipelineFor(uint32_t program, PassKind kind)
{
  const uint32_t samples = kind == PassKind::MainMsaa ? 4 : 1, targets = kind == PassKind::MainSeparate ? 4 : 1;
  const int own = program == 0 ? -1 : findPipeline(frameKey(program, version_, samples, targets));
  /* A program that leaves its scattered light out needs the pass scatter_light's pipeline too, or it loses it. */
  bool scatterReady = true;
  if (own >= 0 && scatter_) {
    for (const Program &p : programs_) {
      if (p.id == program && p.scatters) {
        const int sp = findPipeline(scatterKey(program, samples));
        scatterReady = sp >= 0 && pipelines_.state(sp) == gpu::PipelineState::Ready;
      }
    }
  }
  if (own >= 0 && scatterReady && pipelines_.state(own) == gpu::PipelineState::Ready) {
    return own;
  }
  return findPipeline(frameKey(0, version_, samples, targets));
}

void Renderer::checkPrograms(RenderCache &cache, uint32_t samples, FrameOutputs *out)
{
  Vector<uint32_t> seen; /* a program in several lists, with other images, is reported once */
  for (const RenderCache::DrawList &l : cache.lists()) {
    bool again = false;
    for (uint32_t p : seen) {
      again = again || p == l.program;
    }
    if (l.program == 0 || again) {
      continue;
    }
    seen.append(l.program);
    const Program *p = nullptr;
    for (const Program &have : programs_) {
      p = have.id == l.program ? &have : p;
    }
    const int pipeline = p == nullptr ? -1 : findPipeline(frameKey(p->id, version_, samples, mainTargets_));
    string problem;
    if (p == nullptr || p->module == nullptr) {
      problem = string("A material's program failed, so its objects are drawn with the fixed material: ") +
                (p == nullptr ? string("the renderer doesn't have it") : p->error);
    }
    else if (pipeline < 0 || pipelines_.state(pipeline) == gpu::PipelineState::Failed) {
      problem = string("A material's program failed, so its objects are drawn with the fixed material: ") +
                (pipeline < 0 ? string("it has no pipeline") : pipelines_.error(pipeline));
    }
    else if (pipelines_.state(pipeline) == gpu::PipelineState::Pending) {
      out->counts.programsPending++;
      out->problems.append(string("A material's program isn't ready yet, so its objects are drawn with the fixed "
                                  "material."));
      continue;
    }
    else {
      continue;
    }
    out->counts.programsFailed++;
    out->problems.append(problem);
  }
}

} // namespace forgedcc::render
