#include "forgedcc/render/pipeline/plan.h"

#include <cstdio>
#include <cstring>

namespace forgedcc::render::pipeline {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::Vector;

namespace {

bool active(const PassUse &u, const FrameInfo &info)
{
  return u.when == nullptr || u.when(info);
}

bool makes(UseKind k)
{
  return k == UseKind::Makes;
}

bool writes(UseKind k)
{
  return k == UseKind::Makes || k == UseKind::Changes;
}

template <typename... Args> Status fail(StatusCode code, const char *format, Args... args)
{
  char text[320];
  snprintf(text, sizeof(text), format, args...);
  return Status::error(code, text);
}

template <typename T> Vector<T> filled(int n, T value)
{
  Vector<T> v;
  for (int i = 0; i < n; i++) {
    v.append(value);
  }
  return v;
}

bool isPrepassTarget(const char *name)
{
  for (const char *t : {"depth", "normal", "id", "face", "copy", "plane"}) {
    if (strcmp(name, t) == 0) {
      return true;
    }
  }
  return false;
}

} // namespace

int targetIndex(std::span<const TargetDesc> targets, const char *name)
{
  for (size_t i = 0; i < targets.size(); i++) {
    if (strcmp(targets[i].name, name) == 0) {
      return int(i);
    }
  }
  return -1;
}

Result<FramePlan> planFrame(std::span<const PassDesc> passes, std::span<const TargetDesc> targets,
                            const FrameInfo &info, std::span<const char *const> outputs)
{
  const int count = int(targets.size());
  Vector<bool> wanted = filled(count, false);
  for (const char *o : outputs) {
    const int t = targetIndex(targets, o);
    if (t < 0) {
      return fail(StatusCode::InvalidArgument, "There is no target named '%s' to read back.", o);
    }
    wanted[t] = true;
  }

  /* Backwards: a pass runs when it writes what something after it wants. */
  Vector<bool> runs = filled(int(passes.size()), false);
  for (int i = int(passes.size()) - 1; i >= 0; i--) {
    const PassDesc &p = passes[i];
    if (p.on != nullptr && !p.on(info)) {
      continue;
    }
    bool needed = false;
    for (const PassUse &u : p.uses) {
      const int t = targetIndex(targets, u.target);
      needed = needed || (active(u, info) && writes(u.kind) && t >= 0 && wanted[t]);
    }
    if (!needed) {
      continue;
    }
    runs[i] = true;
    for (const PassUse &u : p.uses) {
      const int t = targetIndex(targets, u.target);
      if (active(u, info) && t >= 0 && makes(u.kind)) {
        wanted[t] = false;
      }
    }
    for (const PassUse &u : p.uses) {
      const int t = targetIndex(targets, u.target);
      if (active(u, info) && t >= 0 && !makes(u.kind)) {
        wanted[t] = true;
      }
    }
  }

  /* Forwards: who makes what, and each target's first and last use. */
  FramePlan plan;
  for (int i = 0; i < int(passes.size()); i++) {
    if (runs[i]) {
      plan.passes.append(i);
    }
  }
  /* Stage 5: each pass's rate, and the positions that repeat once a sample. */
  for (int pos = 0; pos < int(plan.passes.size()); pos++) {
    const PassDesc &p = passes[plan.passes[pos]];
    const PassRate rate = p.rateIn != nullptr ? p.rateIn(info) : p.rate;
    plan.rates.append(rate);
    if (rate != PassRate::Once) {
      plan.firstSample = plan.firstSample < 0 ? pos : plan.firstSample;
      plan.lastSample = pos;
    }
  }
  for (int pos = plan.firstSample + 1; pos < plan.lastSample; pos++) {
    if (plan.rates[pos] == PassRate::Once) {
      return fail(StatusCode::Internal, "The pass '%s' runs once, between passes that run in each sample.",
                  passes[plan.passes[pos]].name);
    }
  }
  auto inSamples = [&plan](int pos) { return pos >= plan.firstSample && pos <= plan.lastSample; };
  Vector<int> maker = filled(count, -1), first = filled(count, -1), last = filled(count, -1);
  Vector<bool> standIn = filled(count, false), inside = filled(count, false), outside = filled(count, false);
  for (int pos = 0; pos < int(plan.passes.size()); pos++) {
    const PassDesc &p = passes[plan.passes[pos]];
    for (const PassUse &u : p.uses) {
      const int t = targetIndex(targets, u.target);
      if (!active(u, info)) {
        continue;
      }
      if (t < 0) {
        return fail(StatusCode::Internal, "The pass '%s' uses '%s', which isn't a target.", p.name, u.target);
      }
      if (u.kind == UseKind::Makes) {
        if (maker[t] >= 0) {
          return fail(StatusCode::Internal, "The passes '%s' and '%s' both make '%s' in one frame.",
                      passes[plan.passes[maker[t]]].name, p.name, u.target);
        }
        maker[t] = pos;
        standIn[t] = false;
      }
      else if (maker[t] < 0) {
        if (u.kind != UseKind::Reads) {
          return fail(StatusCode::Internal, "The pass '%s' %s '%s', which no pass that runs before it makes.", p.name,
                      u.kind == UseKind::Needs ? "needs" : "changes", u.target);
        }
        standIn[t] = true;
      }
      first[t] = first[t] < 0 ? pos : first[t];
      last[t] = pos;
      (inSamples(pos) ? inside : outside)[t] = true;
    }
  }
  /* With more than one sample, a life that crosses a sample's end covers every position the samples repeat. */
  const bool accumulated = info.accumulate > 1 && plan.firstSample >= 0;
  for (int t = 0; accumulated && t < count; t++) {
    const bool fromSample0 = maker[t] >= 0 && plan.rates[maker[t]] == PassRate::FirstSample;
    if (first[t] >= 0 && (targets[t].carries || (inside[t] && outside[t]) || fromSample0)) {
      first[t] = first[t] < plan.firstSample ? first[t] : plan.firstSample;
      last[t] = last[t] > plan.lastSample ? last[t] : plan.lastSample;
    }
  }
  Vector<bool> early = filled(count, false);
  for (const char *o : outputs) {
    const int t = targetIndex(targets, o);
    if (maker[t] < 0 || standIn[t]) {
      return fail(StatusCode::InvalidArgument, "The output '%s' is made by no pass that runs in this frame.", o);
    }
    early[t] = accumulated && inSamples(maker[t]) && !targets[t].carries;
    if (early[t]) {
      last[t] = last[t] > plan.lastSample ? last[t] : plan.lastSample;
    }
    else {
      last[t] = int(plan.passes.size());
    }
  }
  for (int t = 0; t < count; t++) {
    if (first[t] >= 0) {
      plan.targets.append({t, first[t], last[t], standIn[t], early[t]});
    }
  }
  return plan;
}

Status checkPasses(std::span<const PassDesc> passes, std::span<const TargetDesc> targets)
{
  for (size_t t = 0; t < targets.size(); t++) {
    const char *name = targets[t].name;
    int always = -1, firstMaker = -1;
    for (int i = 0; i < int(passes.size()); i++) {
      for (const PassUse &u : passes[i].uses) {
        if (strcmp(u.target, name) != 0 || !makes(u.kind)) {
          continue;
        }
        firstMaker = firstMaker < 0 ? i : firstMaker;
        if (u.when == nullptr) {
          if (always >= 0) {
            return fail(StatusCode::Internal,
                        "The passes '%s' and '%s' both always make '%s'. Give one of the uses a condition.",
                        passes[always].name, passes[i].name, name);
          }
          always = i;
        }
      }
    }
    for (int i = 0; i < int(passes.size()); i++) {
      for (const PassUse &u : passes[i].uses) {
        if (strcmp(u.target, name) != 0) {
          continue;
        }
        const bool aPrepass = strcmp(passes[i].name, "prepass") == 0 || strcmp(passes[i].name, "prepass_faces") == 0;
        if (writes(u.kind) && isPrepassTarget(name) && !aPrepass) {
          return fail(StatusCode::Internal, "The pass '%s' writes '%s', which only a prepass may.", passes[i].name,
                      name);
        }
        if (makes(u.kind)) {
          continue;
        }
        if (firstMaker < 0 && u.kind != UseKind::Reads) {
          return fail(StatusCode::Internal, "The pass '%s' %s '%s', which no pass makes.", passes[i].name,
                      u.kind == UseKind::Needs ? "needs" : "changes", name);
        }
        if (firstMaker > i) {
          return fail(StatusCode::Internal, "The pass '%s' uses '%s' before '%s' makes it.", passes[i].name, name,
                      passes[firstMaker].name);
        }
        if (passes[i].bundles && targets[t].pooled && !u.attachment) {
          return fail(StatusCode::Internal,
                      "The pass '%s' draws through bundles and reads '%s', which the pool keeps. Bundles hold group 0, "
                      "so it has to be a target the renderer keeps (pooled = false).",
                      passes[i].name, name);
        }
      }
    }
  }
  for (const PassDesc &p : passes) {
    for (const PassUse &u : p.uses) {
      if (targetIndex(targets, u.target) < 0) {
        return fail(StatusCode::Internal, "The pass '%s' uses '%s', which isn't a target.", p.name, u.target);
      }
    }
  }
  return Status();
}

Vector<WGPUTextureUsage> targetUsages(std::span<const PassDesc> passes, std::span<const TargetDesc> targets,
                                      std::span<const char *const> outputs)
{
  Vector<WGPUTextureUsage> usages;
  for (const TargetDesc &t : targets) {
    WGPUTextureUsage u = WGPUTextureUsage_RenderAttachment;
    for (const PassDesc &p : passes) {
      for (const PassUse &use : p.uses) {
        if (strcmp(use.target, t.name) == 0 && (use.kind == UseKind::Needs || use.kind == UseKind::Reads)) {
          u = WGPUTextureUsage(u | WGPUTextureUsage_TextureBinding);
        }
      }
    }
    for (const char *o : outputs) {
      if (strcmp(o, t.name) == 0) {
        u = WGPUTextureUsage(u | WGPUTextureUsage_CopySrc);
      }
    }
    usages.append(u);
  }
  for (size_t a = 0; a < targets.size(); a++) {
    for (size_t b = 0; b < targets.size(); b++) {
      const TargetDesc &x = targets[a], &y = targets[b];
      if (x.pooled && y.pooled && x.format == y.format && x.multisampled == y.multisampled) {
        usages[int(a)] = WGPUTextureUsage(usages[int(a)] | usages[int(b)]);
      }
    }
  }
  return usages;
}

} // namespace forgedcc::render::pipeline
