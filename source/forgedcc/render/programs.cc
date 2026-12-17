/* The renderer's material programs (C4, docs/plans/2026-12-13-c4-shading-networks.md §6): Slang source from the
 * world's shaders, found by its text, compiled the first time a picture draws it, and released when unused. */
#include "forgedcc/gpu/embedded_files.h"
#include "forgedcc/render/renderer.h"

#include <chrono>
#include <cstdio>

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
  for (int *pipeline : {&p.main, &p.mainMsaa}) {
    if (*pipeline >= 0) {
      pipelines_.release(*pipeline);
      *pipeline = -1;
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
      if (have.hash == hash && have.source == shader.source) {
        p = &have;
      }
    }
    if (p == nullptr) {
      Program made;
      made.id = nextProgram_++;
      made.hash = hash;
      made.source = shader.source;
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

void Renderer::requestPrograms(const RenderWorld &world, uint32_t samples, FrameOutputs *out)
{
  const auto start = std::chrono::steady_clock::now();
  for (const RenderShader &shader : world.shaders) {
    const uint64_t hash = hashText(shader.source);
    Program *p = nullptr;
    for (Program &have : programs_) {
      if (have.hash == hash && have.source == shader.source) {
        p = &have;
      }
    }
    if (p == nullptr) {
      continue; /* programIds added every one */
    }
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
      Status s = gpu::compileSourceForLayout(device_, compiler_, name, shader.source.c_str(), {"mainFragment"},
                                             mainLayout_, gpu::SessionKind::Generated, &p->module);
      if (!s.ok()) {
        p->error = s.message();
      }
      p->compiled = true;
      out->counts.programsCompiled++;
    }
    /* Only the sample count this frame draws with; the other when a frame needs it. */
    int &pipeline = samples > 1 ? p->mainMsaa : p->main;
    if (p->module != nullptr && pipeline < 0) {
      pipeline = addMainPipeline(p->module, samples, samples > 1 ? "material program, 4 samples" : "material program");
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

int Renderer::mainPipelineFor(uint32_t program, bool msaa)
{
  for (const Program &p : programs_) {
    if (p.id == program) {
      const int pipeline = msaa ? p.mainMsaa : p.main;
      if (pipeline >= 0 && pipelines_.state(pipeline) == gpu::PipelineState::Ready) {
        return pipeline;
      }
    }
  }
  return msaa ? mainMsaaPipeline_ : mainPipeline_;
}

void Renderer::checkPrograms(RenderCache &cache, uint32_t samples, FrameOutputs *out)
{
  for (const RenderCache::DrawList &l : cache.lists()) {
    if (l.program == 0) {
      continue;
    }
    const Program *p = nullptr;
    for (const Program &have : programs_) {
      p = have.id == l.program ? &have : p;
    }
    const int pipeline = p == nullptr ? -1 : (samples > 1 ? p->mainMsaa : p->main);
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
