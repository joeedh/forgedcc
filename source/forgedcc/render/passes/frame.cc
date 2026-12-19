/* The frame's passes and targets, in order (renderer.h; stage 1 of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md). */
#include "forgedcc/render/formats.h"
#include "forgedcc/render/renderer.h"

namespace forgedcc::render {

using litestl::util::Vector;
using pipeline::FrameInfo;
using pipeline::PassDesc;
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

} // namespace

Vector<TargetDesc> Renderer::frameTargets()
{
  Vector<TargetDesc> t;
  t.append({"sun_map", kDepthFormat, 1, false, false});
  t.append({"local_shadows", kDepthFormat, 1, false, false});
  t.append({"prepass_depth", kDepthFormat});
  t.append({"depth", kLinearDepthFormat});
  t.append({"normal", kHdrFormat});
  t.append({"id", kIdFormat});
  t.append({"face", kFaceFormat});
  t.append({"back_mask", kMaskFormat});
  t.append({"ao_raw", kAoFormat, 2});
  t.append({"ao", kAoFormat, 2, false, false});
  t.append({"radiance", kHdrFormat});
  t.append({"color_msaa", kHdrFormat, 1, true});
  t.append({"depth_msaa", kDepthFormat, 1, true});
  t.append({"depth_main", kDepthFormat});
  t.append({"factor", kFactorFormat});
  t.append({"tone_mapped", kHdrFormat});
  t.append({"display_soft", kDisplayFormat});
  t.append({"display", kDisplayFormat});
  return t;
}

Vector<PassDesc> Renderer::framePasses()
{
  Vector<PassDesc> p;
  PassDesc shadow;
  shadow.name = "sun_shadow";
  shadow.uses = {{"sun_map", UseKind::Makes}};
  shadow.on = sunShadow;
  shadow.encode = encodeShadow;
  shadow.bundles = true;
  p.append(shadow);

  /* Stage 4b: the point lights' cubes, into the renderer's own cube array. */
  PassDesc local;
  local.name = "local_shadows";
  local.uses = {{"local_shadows", UseKind::Makes}};
  local.on = localShadows;
  local.encode = encodeLocalShadows;
  local.bundles = true;
  p.append(local);

  PassDesc prepass;
  prepass.name = "prepass";
  prepass.uses = {{"prepass_depth", UseKind::Makes, noFaces},
                  {"depth", UseKind::Makes, noFaces},
                  {"normal", UseKind::Makes, noFaces},
                  {"id", UseKind::Makes, noFaces}};
  prepass.on = noFaces;
  prepass.encode = encodePrepass;
  prepass.bundles = true;
  p.append(prepass);

  /* Stage 3b: the same, with each pixel's face number too. Its own vertex shader reads a third buffer. */
  PassDesc prepassFaces = prepass;
  prepassFaces.name = "prepass_faces";
  for (PassUse &u : prepassFaces.uses) {
    u.when = faces;
  }
  prepassFaces.uses.append({"face", UseKind::Makes, faces});
  prepassFaces.on = faces;
  prepassFaces.encode = encodePrepassFaces;
  p.append(prepassFaces);

  /* Stage 2b: where a back face is nearer than every front face. The prepass's depth is its attachment. */
  PassDesc back;
  back.name = "back_faces";
  back.uses = {{"prepass_depth", UseKind::Needs, nullptr, true}, {"back_mask", UseKind::Makes}};
  back.on = backFaces;
  back.encode = encodeBackFaces;
  back.bundles = true;
  p.append(back);

  /* Stage 3a: AO at half size, then blurred into the renderer's own texture, which group 0 binds. */
  PassDesc aoPass;
  aoPass.name = "ao";
  aoPass.uses = {{"depth", UseKind::Needs}, {"normal", UseKind::Needs}, {"ao_raw", UseKind::Makes}};
  aoPass.on = ao;
  aoPass.encode = encodeAo;
  p.append(aoPass);

  PassDesc aoBlur;
  aoBlur.name = "ao_blur";
  aoBlur.uses = {{"ao_raw", UseKind::Needs}, {"ao", UseKind::Makes}};
  aoBlur.on = ao;
  aoBlur.encode = encodeAoBlur;
  p.append(aoBlur);

  PassDesc main;
  main.name = "main";
  main.uses = {{"sun_map", UseKind::Reads},
               {"local_shadows", UseKind::Reads},
               {"ao", UseKind::Reads},
               {"radiance", UseKind::Makes},
               {"color_msaa", UseKind::Makes, multisampled},
               {"depth_msaa", UseKind::Makes, multisampled},
               {"depth_main", UseKind::Makes, oneSample}};
  main.on = picture;
  main.encode = encodeMain;
  main.bundles = true;
  p.append(main);

  /* Stage 3b: outlines and cavity as a factor the tone map multiplies by (passes/lines.cc). */
  PassDesc linesPass;
  linesPass.name = "lines";
  linesPass.uses = {{"depth", UseKind::Needs},
                    {"normal", UseKind::Needs},
                    {"id", UseKind::Needs},
                    {"face", UseKind::Reads},
                    {"factor", UseKind::Makes}};
  linesPass.on = lines;
  linesPass.encode = encodeLines;
  p.append(linesPass);

  PassDesc toneMap;
  toneMap.name = "tone_map";
  toneMap.uses = {{"radiance", UseKind::Needs},
                  {"back_mask", UseKind::Needs, backFaces},
                  {"factor", UseKind::Needs, lines},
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

Vector<const char *> Renderer::outputNames(const OutputSet &o)
{
  Vector<const char *> names;
  const std::pair<bool, const char *> all[] = {
      {o.toneMapped, "tone_mapped"}, {o.display, "display"}, {o.depth, "depth"}, {o.normal, "normal"}, {o.id, "id"},
      {o.backMask, "back_mask"}, {o.ao, "ao"}, {o.face, "face"}, {o.factor, "factor"}};
  for (const auto &[asked, name] : all) {
    if (asked) {
      names.append(name);
    }
  }
  return names;
}

} // namespace forgedcc::render
