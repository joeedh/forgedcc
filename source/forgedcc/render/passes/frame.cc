/* The frame's passes and targets, in order (renderer.h; see
 * docs/renderer/frame.md). */
#include "forgedcc/render/formats.h"
#include "forgedcc/render/renderer.h"

#include <cstring>

namespace forgedcc::render {

using litestl::util::Vector;
using pipeline::FrameInfo;
using pipeline::PassDesc;
using pipeline::PassRate;
using pipeline::PassUse;
using pipeline::TargetDesc;
using pipeline::UseKind;

namespace {

bool picture(const FrameInfo &i)
{
  return i.picture;
}

bool sunShadow(const FrameInfo &i)
{
  return i.picture && i.sunShadow;
}

bool localShadows(const FrameInfo &i)
{
  return i.picture && i.localShadows;
}

bool multisampled(const FrameInfo &i)
{
  return i.samples > 1;
}

bool oneSample(const FrameInfo &i)
{
  return i.samples <= 1;
}

bool backFaces(const FrameInfo &i)
{
  return i.backFaces;
}

bool ao(const FrameInfo &i)
{
  return i.picture && i.ao;
}

bool faces(const FrameInfo &i)
{
  return i.faces;
}

bool noFaces(const FrameInfo &i)
{
  return !i.faces;
}

bool lines(const FrameInfo &i)
{
  return i.picture && i.lines;
}

bool sharpen(const FrameInfo &i)
{
  return i.picture && i.sharpen;
}

bool noSharpen(const FrameInfo &i)
{
  return !sharpen(i);
}

bool accumulated(const FrameInfo &i)
{
  return i.picture && i.accumulate > 1;
}

bool single(const FrameInfo &i)
{
  return !accumulated(i);
}

bool linesAccumulated(const FrameInfo &i)
{
  return lines(i) && accumulated(i);
}

bool linesSingle(const FrameInfo &i)
{
  return lines(i) && !accumulated(i);
}

/* Stage 6c: a light with a size casts a soft shadow, so the main pass draws four targets. */
bool soft(const FrameInfo &i)
{
  return i.picture && i.softShadows;
}

/* Stage 7: shadows from the environment. */
bool environmentShadows(const FrameInfo &i)
{
  return i.picture && i.environmentShadows;
}

/* A sample can be below 0 in either, so `combine` makes the mean and cuts it once. */
bool combined(const FrameInfo &i)
{
  return soft(i) || environmentShadows(i);
}

bool summed(const FrameInfo &i)
{
  return accumulated(i) && !combined(i);
}

/* Subsurface scattering (passes/scatter.cc): on, something drawn scatters; with 4 samples or 1; the base color after. */
bool scatter(const FrameInfo &i)
{
  return i.picture && i.scatter;
}

bool scatterMsaa(const FrameInfo &i)
{
  return scatter(i) && multisampled(i);
}

bool scatterTint(const FrameInfo &i)
{
  return scatter(i) && i.scatterTint;
}

bool scatterTintMsaa(const FrameInfo &i)
{
  return scatterTint(i) && multisampled(i);
}

/* The sun's map and the lights' cubes are drawn in every sample when the light's point moves, else once, or in sample 0
 * when the other's passes repeat before or after them. */
PassRate sunRate(const FrameInfo &i)
{
  return i.sunTurns ? PassRate::PerSample : PassRate::Once;
}

PassRate cubesRate(const FrameInfo &i)
{
  return soft(i) ? PassRate::PerSample : sunShadow(i) && i.sunTurns ? PassRate::FirstSample : PassRate::Once;
}

/* Stage 5: the prepass runs in every sample when AO, lines or the scattering blur read it, else in sample 0 only, for
 * the data outputs. */
PassRate prepassRate(const FrameInfo &i)
{
  return ao(i) || lines(i) || scatter(i) ? PassRate::PerSample : PassRate::FirstSample;
}

} // namespace

Vector<TargetDesc> Renderer::frameTargets()
{
  Vector<TargetDesc> t;
  t.append({"sun_map", kDepthFormat, 1, false, false});
  t.append({"local_shadows", kDepthFormat, 1, false, false});
  t.append({"environment_map", kDepthFormat, 1, false, false});
  t.append({"prepass_depth", kDepthFormat});
  t.append({"depth", kLinearDepthFormat});
  t.append({"normal", kHdrFormat});
  t.append({"id", kIdFormat});
  t.append({"face", kFaceFormat});
  t.append({"copy", kCopyFormat});
  t.append({"plane", kPlaneFormat});
  t.append({"back_mask", kMaskFormat});
  t.append({"ao_raw", kAoFormat, 2});
  t.append({"ao", kAoFormat, 2, false, false});
  t.append({"radiance", kHdrFormat});
  /* Stage 6c: the main pass's other targets with soft shadows, and the mean of all samples. */
  t.append({"formula", kHdrFormat});
  t.append({"shadowed", kHdrFormat});
  t.append({"unshadowed", kHdrFormat});
  t.append({"radiance_mean", kHdrFormat});
  t.append({"color_msaa", kHdrFormat, 1, true});
  t.append({"depth_msaa", kDepthFormat, 1, true});
  t.append({"depth_main", kDepthFormat});
  t.append({"factor", kFactorFormat});
  /* Subsurface scattering's (passes/scatter.cc), and their multisampled copies. */
  for (const char *name : {"scatter_light", "scatter_shape", "scatter_tint"}) {
    t.append({name, kHdrFormat});
  }
  for (const char *name : {"scatter_light_msaa", "scatter_shape_msaa", "scatter_tint_msaa"}) {
    t.append({name, kHdrFormat, 1, true});
  }
  t.append({"tone_mapped", kHdrFormat});
  t.append({"display_soft", kDisplayFormat});
  t.append({"display", kDisplayFormat});
  /* Stage 5: the running sums, two of each that take turns (passes/average.cc). */
  t.append({"radiance_sum_0", kSumFormat, 1, false, true, true});
  t.append({"radiance_sum_1", kSumFormat, 1, false, true, true});
  for (const char *sum : {"formula_sum_0", "formula_sum_1", "shadowed_sum_0", "shadowed_sum_1", "unshadowed_sum_0",
                          "unshadowed_sum_1"}) {
    t.append({sum, kSumFormat, 1, false, true, true});
  }
  t.append({"factor_sum_0", kFactorSumFormat, 1, false, true, true});
  t.append({"factor_sum_1", kFactorSumFormat, 1, false, true, true});
  return t;
}

Vector<PassDesc> Renderer::framePasses()
{
  Vector<PassDesc> p;
  PassDesc shadow;
  shadow.name = "sun_shadow";
  shadow.uses = {{"sun_map", UseKind::Makes}};
  shadow.on = sunShadow;
  shadow.rateIn = sunRate;
  shadow.encode = encodeShadow;
  shadow.bundles = true;
  p.append(shadow);

  /* Stage 4b: the point lights' cubes, into the renderer's own cube array. */
  PassDesc local;
  local.name = "local_shadows";
  local.uses = {{"local_shadows", UseKind::Makes}};
  local.on = localShadows;
  local.rateIn = cubesRate;
  local.encode = encodeLocalShadows;
  local.bundles = true;
  p.append(local);

  /* Stage 7: each sample's map along its direction into the environment, into a texture of the renderer's own. */
  PassDesc sky;
  sky.name = "environment_shadow";
  sky.uses = {{"environment_map", UseKind::Makes}};
  sky.on = environmentShadows;
  sky.rate = PassRate::PerSample;
  sky.encode = encodeEnvironmentShadow;
  sky.bundles = true;
  p.append(sky);

  PassDesc prepass;
  prepass.name = "prepass";
  prepass.uses = {{"prepass_depth", UseKind::Makes, noFaces},
                  {"depth", UseKind::Makes, noFaces},
                  {"normal", UseKind::Makes, noFaces},
                  {"id", UseKind::Makes, noFaces}};
  prepass.on = noFaces;
  prepass.rate = PassRate::PerSample;
  prepass.rateIn = prepassRate;
  prepass.encode = encodePrepass;
  prepass.bundles = true;
  p.append(prepass);

  /* Stage 3b: the same, with each pixel's face number, copy and plane too. Its own vertex shader reads a third buffer. */
  PassDesc prepassFaces = prepass;
  prepassFaces.name = "prepass_faces";
  for (PassUse &u : prepassFaces.uses) {
    u.when = faces;
  }
  prepassFaces.uses.append({"face", UseKind::Makes, faces});
  prepassFaces.uses.append({"copy", UseKind::Makes, faces});
  prepassFaces.uses.append({"plane", UseKind::Makes, faces});
  prepassFaces.on = faces;
  prepassFaces.encode = encodePrepassFaces;
  p.append(prepassFaces);

  /* Stage 2b: where a back face is nearer than every front face. The prepass's depth is its attachment. */
  PassDesc back;
  back.name = "back_faces";
  back.uses = {{"prepass_depth", UseKind::Needs, nullptr, true}, {"back_mask", UseKind::Makes}};
  back.on = backFaces;
  back.rate = PassRate::FirstSample;
  back.encode = encodeBackFaces;
  back.bundles = true;
  p.append(back);

  /* Stage 3a: AO at half size, then blurred into the renderer's own texture, which group 0 binds. */
  PassDesc aoPass;
  aoPass.name = "ao";
  aoPass.uses = {{"depth", UseKind::Needs}, {"normal", UseKind::Needs}, {"ao_raw", UseKind::Makes}};
  aoPass.on = ao;
  aoPass.rate = PassRate::PerSample;
  aoPass.encode = encodeAo;
  p.append(aoPass);

  PassDesc aoBlur;
  aoBlur.name = "ao_blur";
  aoBlur.uses = {{"ao_raw", UseKind::Needs}, {"ao", UseKind::Makes}};
  aoBlur.on = ao;
  aoBlur.rate = PassRate::PerSample;
  aoBlur.encode = encodeAoBlur;
  p.append(aoBlur);

  PassDesc main;
  main.name = "main";
  main.uses = {{"sun_map", UseKind::Reads},
               {"local_shadows", UseKind::Reads},
               {"environment_map", UseKind::Reads},
               {"ao", UseKind::Reads},
               {"radiance", UseKind::Makes},
               {"formula", UseKind::Makes, soft},
               {"shadowed", UseKind::Makes, soft},
               {"unshadowed", UseKind::Makes, soft},
               {"color_msaa", UseKind::Makes, multisampled},
               {"depth_msaa", UseKind::Makes, multisampled},
               {"depth_main", UseKind::Makes, oneSample}};
  main.on = picture;
  main.rate = PassRate::PerSample;
  main.encode = encodeMain;
  main.bundles = true;
  p.append(main);

  /* Subsurface scattering: the light that scatters, drawn again over the main pass's depth, then blurred into the
   * radiance (passes/scatter.cc). */
  PassDesc scatterLight;
  scatterLight.name = "scatter_light";
  scatterLight.uses = {{"sun_map", UseKind::Reads},
                       {"local_shadows", UseKind::Reads},
                       {"environment_map", UseKind::Reads},
                       {"ao", UseKind::Reads},
                       {"depth_msaa", UseKind::Needs, multisampled, true},
                       {"depth_main", UseKind::Needs, oneSample, true},
                       {"scatter_light_msaa", UseKind::Makes, scatterMsaa},
                       {"scatter_shape_msaa", UseKind::Makes, scatterMsaa},
                       {"scatter_tint_msaa", UseKind::Makes, scatterTintMsaa},
                       {"scatter_light", UseKind::Makes},
                       {"scatter_shape", UseKind::Makes},
                       {"scatter_tint", UseKind::Makes, scatterTint}};
  scatterLight.on = scatter;
  scatterLight.rate = PassRate::PerSample;
  scatterLight.encode = encodeScatterLight;
  scatterLight.bundles = true;
  p.append(scatterLight);

  PassDesc scatterBlur;
  scatterBlur.name = "scatter_blur";
  scatterBlur.uses = {{"scatter_light", UseKind::Needs}, {"scatter_shape", UseKind::Needs},
                      {"scatter_tint", UseKind::Needs, scatterTint}, {"depth", UseKind::Needs},
                      {"normal", UseKind::Needs},        {"id", UseKind::Needs},
                      {"copy", UseKind::Reads},          {"back_mask", UseKind::Reads},
                      {"radiance", UseKind::Changes}};
  scatterBlur.on = scatter;
  scatterBlur.rate = PassRate::PerSample;
  scatterBlur.encode = encodeScatterBlur;
  p.append(scatterBlur);

  /* Stage 5: the running sum of the samples' radiance, when there is more than one. */
  PassDesc average;
  average.name = "average";
  average.rate = PassRate::PerSample;
  average.uses = {{"radiance", UseKind::Needs},
                  {"radiance_sum_0", UseKind::Makes},
                  {"radiance_sum_1", UseKind::Makes},
                  {"formula", UseKind::Needs, soft},
                  {"formula_sum_0", UseKind::Makes, soft},
                  {"formula_sum_1", UseKind::Makes, soft}};
  average.on = accumulated;
  average.encode = encodeAverage;
  p.append(average);

  /* Stage 6c: the other two targets of soft shadows (passes/combine.cc). */
  PassDesc ratio;
  ratio.name = "average_ratio";
  ratio.rate = PassRate::PerSample;
  ratio.uses = {{"shadowed", UseKind::Needs},         {"unshadowed", UseKind::Needs},
                {"shadowed_sum_0", UseKind::Makes},   {"shadowed_sum_1", UseKind::Makes},
                {"unshadowed_sum_0", UseKind::Makes}, {"unshadowed_sum_1", UseKind::Makes}};
  ratio.on = soft;
  ratio.encode = encodeAverageRatio;
  p.append(ratio);

  /* Stage 3b: outlines and cavity as a factor the tone map multiplies by (passes/lines.cc). */
  PassDesc linesPass;
  linesPass.name = "lines";
  linesPass.uses = {{"depth", UseKind::Needs},
                    {"normal", UseKind::Needs},
                    {"id", UseKind::Needs},
                    {"face", UseKind::Needs},
                    {"copy", UseKind::Needs},
                    {"plane", UseKind::Needs},
                    {"factor", UseKind::Makes}};
  linesPass.on = lines;
  linesPass.rate = PassRate::PerSample;
  linesPass.encode = encodeLines;
  p.append(linesPass);

  /* Stage 5: the same for the lines' factor. */
  PassDesc averageLines;
  averageLines.name = "average_lines";
  averageLines.rate = PassRate::PerSample;
  averageLines.uses = {{"factor", UseKind::Needs}, {"factor_sum_0", UseKind::Makes}, {"factor_sum_1", UseKind::Makes}};
  averageLines.on = linesAccumulated;
  averageLines.encode = encodeAverageLines;
  p.append(averageLines);

  /* Stage 6c: the sums as one radiance; from stage 7 on also the one sum of a frame without soft shadows. */
  PassDesc combine;
  combine.name = "combine";
  combine.uses = {{"radiance_sum_0", UseKind::Needs}, {"radiance_sum_1", UseKind::Needs}};
  for (const char *sum : {"formula_sum_0", "formula_sum_1", "shadowed_sum_0", "shadowed_sum_1", "unshadowed_sum_0",
                          "unshadowed_sum_1"}) {
    combine.uses.append({sum, UseKind::Needs, soft});
  }
  combine.uses.append({"radiance_mean", UseKind::Makes});
  combine.on = combined;
  combine.encode = encodeCombine;
  p.append(combine);

  PassDesc toneMap;
  toneMap.name = "tone_map";
  toneMap.uses = {{"radiance", UseKind::Needs, single},
                  {"radiance_sum_0", UseKind::Needs, summed},
                  {"radiance_sum_1", UseKind::Needs, summed},
                  {"radiance_mean", UseKind::Needs, combined},
                  {"back_mask", UseKind::Needs, backFaces},
                  {"factor", UseKind::Needs, linesSingle},
                  {"factor_sum_0", UseKind::Needs, linesAccumulated},
                  {"factor_sum_1", UseKind::Needs, linesAccumulated},
                  {"tone_mapped", UseKind::Makes},
                  {"display_soft", UseKind::Makes, sharpen},
                  {"display", UseKind::Makes, noSharpen}};
  toneMap.on = picture;
  toneMap.encode = encodeToneMap;
  p.append(toneMap);

  /* Stage 3b: the display picture sharpened, from the tone map's. */
  PassDesc sharpenPass;
  sharpenPass.name = "sharpen";
  sharpenPass.uses = {{"display_soft", UseKind::Needs}, {"display", UseKind::Makes, sharpen}};
  sharpenPass.on = sharpen;
  sharpenPass.encode = encodeSharpen;
  p.append(sharpenPass);
  return p;
}

const char *Renderer::sumTarget(const char *name, uint32_t sample)
{
  static const char *const kSums[5][3] = {{"radiance", "radiance_sum_0", "radiance_sum_1"},
                                          {"factor", "factor_sum_0", "factor_sum_1"},
                                          {"formula", "formula_sum_0", "formula_sum_1"},
                                          {"shadowed", "shadowed_sum_0", "shadowed_sum_1"},
                                          {"unshadowed", "unshadowed_sum_0", "unshadowed_sum_1"}};
  for (const auto &s : kSums) {
    if (strcmp(s[0], name) == 0) {
      return s[1 + sample % 2];
    }
  }
  return "";
}

Vector<const char *> Renderer::outputNames(const OutputSet &o, uint32_t accumulate)
{
  Vector<const char *> names;
  /* With one sample there is no sum; render() refuses to be asked for it. */
  const char *sum = sumTarget("radiance", accumulate - 1);
  const std::pair<bool, const char *> all[] = {
      {o.toneMapped, "tone_mapped"}, {o.display, "display"}, {o.depth, "depth"}, {o.normal, "normal"}, {o.id, "id"},
      {o.backMask, "back_mask"}, {o.ao, "ao"}, {o.face, "face"}, {o.copy, "copy"}, {o.factor, "factor"},
      {o.radiance, "radiance"}, {o.radianceSum && accumulate > 1, sum}, {o.radianceMean, "radiance_mean"}};
  for (const auto &[asked, name] : all) {
    if (asked) {
      names.append(name);
    }
  }
  return names;
}

} // namespace forgedcc::render
