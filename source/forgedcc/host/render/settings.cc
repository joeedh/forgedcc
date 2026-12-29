/* forgedcc::render's settings (host/render/settings.h): their check and their binding. */
#include "forgedcc/host/render/settings.h"

#include "forgedcc/host/render/cut.h"
#include "forgedcc/render/renderer.h"
#include "forgedcc/render/view.h"

#include "litestl/util/alloc.h"

#include <cmath>
#include <cstdio>

namespace forgedcc {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
namespace lbt = litestl::binding::types;

Status toFrameSettings(const RenderSettings &s, render::FrameSettings *fs)
{
  if (!s.picture && s.displayPath.size() > 0) {
    return Status::error(StatusCode::InvalidArgument,
                         "A picture file was asked for, but `picture` is false. Leave out displayPath, or set "
                         "picture to true.");
  }
  if (!s.picture && s.hdrPath.size() > 0) {
    return Status::error(StatusCode::InvalidArgument,
                         "An .hdr file of the picture was asked for, but `picture` is false. Leave out hdrPath, or "
                         "set picture to true.");
  }
  if (s.width < 1 || s.height < 1 || s.width > 16384 || s.height > 16384) {
    return Status::error(StatusCode::InvalidArgument, "the image's width and height must be from 1 to 16384");
  }
  if (s.toneMap == string("aces")) {
    fs->toneMap = render::ToneMap::Aces;
  }
  else if (s.toneMap == string("reinhard")) {
    fs->toneMap = render::ToneMap::Reinhard;
  }
  else if (s.toneMap == string("plain")) {
    fs->toneMap = render::ToneMap::Plain;
  }
  else {
    return Status::error(StatusCode::InvalidArgument, "the tone map must be \"aces\", \"reinhard\" or \"plain\"");
  }
  if (!(s.cameraFrom == string("auto") || s.cameraFrom == string("scene") || s.cameraFrom == string("settings"))) {
    return Status::error(StatusCode::InvalidArgument, "cameraFrom must be \"auto\", \"scene\" or \"settings\"");
  }
  if (!(s.lightsFrom == string("auto") || s.lightsFrom == string("scene") || s.lightsFrom == string("settings") ||
        s.lightsFrom == string("inspection")))
  {
    return Status::error(StatusCode::InvalidArgument,
                         "lightsFrom must be \"auto\", \"scene\", \"settings\" or \"inspection\"");
  }
  render::NamedView view;
  if (s.view.size() > 0 && !render::namedView(s.view.c_str(), &view)) {
    return Status::error(StatusCode::InvalidArgument,
                         (string("view is \"") + s.view +
                          "\": it must be front, back, left, right, top, bottom or iso, or \"\" for none.")
                             .c_str());
  }
  if (s.view.size() > 0 && !s.frameAll) {
    return Status::error(StatusCode::InvalidArgument,
                         "A view frames the scene with a camera of its own, but frameAll is false (lookFrom and "
                         "useCameraOf turn it off). Leave view empty, or set frameAll to true.");
  }
  if (s.view.size() > 0 && s.cameraFrom == string("scene")) {
    return Status::error(StatusCode::InvalidArgument,
                         "A view frames the scene with a camera of its own, but cameraFrom is \"scene\". Leave view "
                         "empty, or set cameraFrom to \"auto\".");
  }
  if (!(s.backFaces == string("hidden") || s.backFaces == string("marked"))) {
    return Status::error(StatusCode::InvalidArgument, "backFaces must be \"hidden\" or \"marked\".");
  }
  if (s.sunShadowSplit == string("auto")) {
    fs->sunShadowSplit = render::SunShadowSplit::Auto;
  }
  else if (s.sunShadowSplit == string("always")) {
    fs->sunShadowSplit = render::SunShadowSplit::Always;
  }
  else if (s.sunShadowSplit == string("never")) {
    fs->sunShadowSplit = render::SunShadowSplit::Never;
  }
  else {
    return Status::error(StatusCode::InvalidArgument, "sunShadowSplit must be \"auto\", \"always\" or \"never\".");
  }
  CDCC_TRY(checkCut(s.cut));
  fs->width = uint32_t(s.width);
  fs->height = uint32_t(s.height);
  fs->exposure = float(s.exposure);
  fs->samples = uint32_t(s.samples);
  if (s.accumulate < 1 || s.accumulate > int32_t(render::kMaxAccumulate)) {
    char text[128];
    snprintf(text, sizeof(text), "accumulate is %d: it goes from 1 (a single frame) to %u samples.", int(s.accumulate),
             render::kMaxAccumulate);
    return Status::error(StatusCode::InvalidArgument, text);
  }
  fs->accumulate = uint32_t(s.accumulate);
  if (s.pointShadowSize < 128 || s.pointShadowSize > 2048) {
    char text[96];
    snprintf(text, sizeof(text), "pointShadowSize is %d: it goes from 128 to 2048.", int(s.pointShadowSize));
    return Status::error(StatusCode::InvalidArgument, text);
  }
  fs->pointShadowSize = uint32_t(s.pointShadowSize);
  fs->picture = s.picture;
  fs->outputs.display = s.picture;
  fs->outputs.toneMapped = false;
  fs->outputs.hdr = s.hdrPath.size() > 0;
  fs->transparent = s.transparent;
  fs->outputs.depth = s.depth || s.depthPath.size() > 0 || s.depthPngPath.size() > 0;
  fs->outputs.normal = s.normals || s.normalPath.size() > 0;
  fs->backFaces = s.backFaces == string("marked");
  fs->ao.on = s.ao.on;
  fs->ao.radius = float(s.ao.radius);
  fs->ao.strength = float(s.ao.strength);
  fs->environmentShadows = s.environmentShadows;
  fs->bouncedLight.on = s.bouncedLight.on;
  fs->bouncedLight.rays = s.bouncedLight.rays;
  /* Their ranges are checked by the renderer, whose messages name these fields (render/passes/lines.cc). */
  fs->outline.on = s.outline.on;
  fs->outline.strength = float(s.outline.strength);
  fs->outline.width = float(s.outline.width);
  fs->outline.smoothAngle = float(s.outline.smoothAngle);
  fs->cavity.on = s.cavity.on;
  fs->cavity.ridge = float(s.cavity.ridge);
  fs->cavity.valley = float(s.cavity.valley);
  fs->cavity.width = float(s.cavity.width);
  fs->sharpen.on = s.sharpen.on;
  fs->sharpen.strength = float(s.sharpen.strength);
  fs->scatter.on = s.scatter.on;
  fs->scatter.colorAfter = s.scatter.colorAfter;
  fs->outputs.backMask = fs->backFaces;
  fs->outputs.face = s.faces || s.faceColorsPath.size() > 0;
  fs->outputs.copy = fs->outputs.face;
  fs->outputs.id = s.ids || s.idPath.size() > 0 || s.idPngPath.size() > 0 || s.idColorsPath.size() > 0 ||
                   fs->outputs.face || s.cut.on;
  return Status();
}

Status RenderSettings::usePreset(const string &name)
{
  if (name == string("inspect")) {
    ao.on = outline.on = cavity.on = faces = ids = true;
    toneMap = "plain";
    lightsFrom = "inspection";
    return Status();
  }
  if (name == string("studio")) {
    ao.on = sharpen.on = scatter.on = bouncedLight.on = true;
    sharpen.strength = 0.3;
    environmentShadowsFromPreset = environmentShadowsFromPreset || !environmentShadows;
    environmentShadows = true;
    /* For a scene without lights: the roof, front and side of a building each get a tone of their own from `iso`. */
    sunDirection = litestl::math::double3(0.45, 0.7, -0.9);
    environmentColor = litestl::math::double3(0.3, 0.3, 0.3);
    return Status();
  }
  return Status::error(StatusCode::InvalidArgument,
                       (string("There is no preset \"") + name + "\": use \"inspect\" or \"studio\".").c_str());
}

Status RenderSettings::useCameraOf(const RenderResult &r)
{
  if (r.tiles.size() > 0) {
    char text[128];
    snprintf(text, sizeof(text), "This result is a sheet of %d views. Render one view to use its camera.",
             int(r.tiles.size()));
    return Status::error(StatusCode::FailedPrecondition, text);
  }
  if (!r.hasCamera) {
    return Status::error(StatusCode::FailedPrecondition,
                         "That result has no camera, because its render failed. Use the result of one that worked.");
  }
  eye = r.cameraEye;
  target = r.cameraTarget;
  up = r.cameraUp;
  orthographic = r.orthographic;
  fovY = r.fovY;
  orthoHeight = r.orthoHeight;
  nearClip = r.nearClip;
  farClip = r.farClip;
  ev100 = r.ev100;
  sceneExposure = false;
  forceEv100 = false;
  cameraFrom = "settings";
  frameAll = false;
  hasExactCamera = true;
  for (int i = 0; i < 16; i++) {
    exactCamera[i] = r.cameraWorld[i];
  }
  exactEye = eye;
  exactTarget = target;
  exactUp = up;
  return Status();
}

Status RenderSettings::cutAt(const string &side, double at)
{
  render::NamedView from;
  if (!render::namedView(side.c_str(), &from) || from == render::NamedView::Iso) {
    return Status::error(StatusCode::InvalidArgument,
                         (string("cutAt's side is \"") + side +
                          "\": it must be front, back, left, right, top or bottom. For another plane, set cut.point and "
                          "cut.normal.")
                             .c_str());
  }
  if (!std::isfinite(at)) {
    return Status::error(StatusCode::InvalidArgument,
                         "cutAt's place isn't a finite number: give where the plane crosses the axis, in scene units.");
  }
  litestl::math::double3 unusedUp;
  render::namedViewAxes(from, &cut.normal, &unusedUp);
  for (int i = 0; i < 3; i++) {
    cut.point[i] = cut.normal[i] != 0.0 ? at : 0.0;
  }
  cut.on = true;
  return Status();
}

const lbt::Struct<RenderCutSettings> *RenderCutSettings::defineBindings()
{
  static lbt::Struct<RenderCutSettings> *st = nullptr;
  if (!st) {
    litestl::alloc::PermanentGuard guard;
    st = new lbt::Struct<RenderCutSettings>("forgedcc::RenderCutSettings", sizeof(RenderCutSettings));
    BIND_STRUCT_DEFAULT_CONSTRUCTOR(st);
    BIND_STRUCT_COPY_CONSTRUCTOR(st);
    BIND_STRUCT_MEMBER(st, on);
    BIND_STRUCT_MEMBER(st, point);
    BIND_STRUCT_MEMBER(st, normal);
    BIND_STRUCT_MEMBER(st, colorFrom);
    BIND_STRUCT_MEMBER(st, color);
    BIND_STRUCT_MEMBER(st, overlapColor);
    BIND_STRUCT_MEMBER(st, most);
  }
  return st;
}

const lbt::Struct<RenderAoSettings> *RenderAoSettings::defineBindings()
{
  static lbt::Struct<RenderAoSettings> *st = nullptr;
  if (!st) {
    litestl::alloc::PermanentGuard guard;
    st = new lbt::Struct<RenderAoSettings>("forgedcc::RenderAoSettings", sizeof(RenderAoSettings));
    BIND_STRUCT_DEFAULT_CONSTRUCTOR(st);
    BIND_STRUCT_COPY_CONSTRUCTOR(st);
    BIND_STRUCT_MEMBER(st, on);
    BIND_STRUCT_MEMBER(st, radius);
    BIND_STRUCT_MEMBER(st, strength);
  }
  return st;
}

const lbt::Struct<RenderBouncedLightSettings> *RenderBouncedLightSettings::defineBindings()
{
  static lbt::Struct<RenderBouncedLightSettings> *st = nullptr;
  if (!st) {
    litestl::alloc::PermanentGuard guard;
    st = new lbt::Struct<RenderBouncedLightSettings>("forgedcc::RenderBouncedLightSettings",
                                                     sizeof(RenderBouncedLightSettings));
    BIND_STRUCT_DEFAULT_CONSTRUCTOR(st);
    BIND_STRUCT_COPY_CONSTRUCTOR(st);
    BIND_STRUCT_MEMBER(st, on);
    BIND_STRUCT_MEMBER(st, rays);
  }
  return st;
}

const lbt::Struct<RenderOutlineSettings> *RenderOutlineSettings::defineBindings()
{
  static lbt::Struct<RenderOutlineSettings> *st = nullptr;
  if (!st) {
    litestl::alloc::PermanentGuard guard;
    st = new lbt::Struct<RenderOutlineSettings>("forgedcc::RenderOutlineSettings", sizeof(RenderOutlineSettings));
    BIND_STRUCT_DEFAULT_CONSTRUCTOR(st);
    BIND_STRUCT_COPY_CONSTRUCTOR(st);
    BIND_STRUCT_MEMBER(st, on);
    BIND_STRUCT_MEMBER(st, strength);
    BIND_STRUCT_MEMBER(st, width);
    BIND_STRUCT_MEMBER(st, smoothAngle);
  }
  return st;
}

const lbt::Struct<RenderCavitySettings> *RenderCavitySettings::defineBindings()
{
  static lbt::Struct<RenderCavitySettings> *st = nullptr;
  if (!st) {
    litestl::alloc::PermanentGuard guard;
    st = new lbt::Struct<RenderCavitySettings>("forgedcc::RenderCavitySettings", sizeof(RenderCavitySettings));
    BIND_STRUCT_DEFAULT_CONSTRUCTOR(st);
    BIND_STRUCT_COPY_CONSTRUCTOR(st);
    BIND_STRUCT_MEMBER(st, on);
    BIND_STRUCT_MEMBER(st, ridge);
    BIND_STRUCT_MEMBER(st, valley);
    BIND_STRUCT_MEMBER(st, width);
  }
  return st;
}

const lbt::Struct<RenderScatterSettings> *RenderScatterSettings::defineBindings()
{
  static lbt::Struct<RenderScatterSettings> *st = nullptr;
  if (!st) {
    litestl::alloc::PermanentGuard guard;
    st = new lbt::Struct<RenderScatterSettings>("forgedcc::RenderScatterSettings", sizeof(RenderScatterSettings));
    BIND_STRUCT_DEFAULT_CONSTRUCTOR(st);
    BIND_STRUCT_COPY_CONSTRUCTOR(st);
    BIND_STRUCT_MEMBER(st, on);
    BIND_STRUCT_MEMBER(st, colorAfter);
  }
  return st;
}

const lbt::Struct<RenderSharpenSettings> *RenderSharpenSettings::defineBindings()
{
  static lbt::Struct<RenderSharpenSettings> *st = nullptr;
  if (!st) {
    litestl::alloc::PermanentGuard guard;
    st = new lbt::Struct<RenderSharpenSettings>("forgedcc::RenderSharpenSettings", sizeof(RenderSharpenSettings));
    BIND_STRUCT_DEFAULT_CONSTRUCTOR(st);
    BIND_STRUCT_COPY_CONSTRUCTOR(st);
    BIND_STRUCT_MEMBER(st, on);
    BIND_STRUCT_MEMBER(st, strength);
  }
  return st;
}

const lbt::Struct<RenderSettings> *RenderSettings::defineBindings()
{
  static lbt::Struct<RenderSettings> *st = nullptr;
  if (!st) {
    litestl::alloc::PermanentGuard guard;
    st = new lbt::Struct<RenderSettings>("forgedcc::RenderSettings", sizeof(RenderSettings));
    BIND_STRUCT_DEFAULT_CONSTRUCTOR(st);
    BIND_STRUCT_COPY_CONSTRUCTOR(st);
    BIND_STRUCT_MEMBER(st, width);
    BIND_STRUCT_MEMBER(st, height);
    BIND_STRUCT_MEMBER(st, picture);
    BIND_STRUCT_MEMBER(st, view);
    BIND_STRUCT_MEMBER(st, frameOn);
    BIND_STRUCT_MEMBER(st, backFaces);
    BIND_STRUCT_MEMBER(st, ao);
    BIND_STRUCT_MEMBER(st, bouncedLight);
    BIND_STRUCT_MEMBER(st, cut);
    BIND_STRUCT_MEMBER(st, environmentShadows);
    BIND_STRUCT_MEMBER(st, sunShadowSplit);
    BIND_STRUCT_MEMBER(st, outline);
    BIND_STRUCT_MEMBER(st, cavity);
    BIND_STRUCT_MEMBER(st, sharpen);
    BIND_STRUCT_MEMBER(st, scatter);
    BIND_STRUCT_MEMBER(st, frameAll);
    BIND_STRUCT_MEMBER(st, eye);
    BIND_STRUCT_MEMBER(st, target);
    BIND_STRUCT_MEMBER(st, up);
    BIND_STRUCT_MEMBER(st, orthographic);
    BIND_STRUCT_MEMBER(st, fovY);
    BIND_STRUCT_MEMBER(st, orthoHeight);
    BIND_STRUCT_MEMBER(st, nearClip);
    BIND_STRUCT_MEMBER(st, farClip);
    BIND_STRUCT_MEMBER(st, sunDirection);
    BIND_STRUCT_MEMBER(st, sunColor);
    BIND_STRUCT_MEMBER(st, sunIntensity);
    BIND_STRUCT_MEMBER(st, sunShadowed);
    BIND_STRUCT_MEMBER(st, environmentColor);
    BIND_STRUCT_MEMBER(st, environmentPath);
    BIND_STRUCT_MEMBER(st, imageFolder);
    BIND_STRUCT_MEMBER(st, environmentIntensity);
    BIND_STRUCT_MEMBER(st, exposure);
    BIND_STRUCT_MEMBER(st, ev100);
    BIND_STRUCT_MEMBER(st, sceneExposure);
    BIND_STRUCT_MEMBER(st, forceEv100);
    BIND_STRUCT_MEMBER(st, lightsFrom);
    BIND_STRUCT_MEMBER(st, cameraFrom);
    BIND_STRUCT_MEMBER(st, toneMap);
    BIND_STRUCT_MEMBER(st, samples);
    BIND_STRUCT_MEMBER(st, accumulate);
    BIND_STRUCT_MEMBER(st, pointShadowSize);
    BIND_STRUCT_MEMBER(st, displayPath);
    BIND_STRUCT_MEMBER(st, hdrPath);
    BIND_STRUCT_MEMBER(st, transparent);
    BIND_STRUCT_MEMBER(st, depthPath);
    BIND_STRUCT_MEMBER(st, normalPath);
    BIND_STRUCT_MEMBER(st, idPath);
    BIND_STRUCT_MEMBER(st, idPngPath);
    BIND_STRUCT_MEMBER(st, idColorsPath);
    BIND_STRUCT_MEMBER(st, depthPngPath);
    BIND_STRUCT_MEMBER(st, depth);
    BIND_STRUCT_MEMBER(st, ids);
    BIND_STRUCT_MEMBER(st, normals);
    BIND_STRUCT_MEMBER(st, faces);
    BIND_STRUCT_MEMBER(st, faceColorsPath);
    BIND_STRUCT_METHOD(st, lookFrom, MARGS("ex", "ey", "ez", "tx", "ty", "tz"));
    BIND_STRUCT_METHOD(st, useCameraOf, MARGS("r"));
    BIND_STRUCT_METHOD(st, cutAt, MARGS("side", "at"));
    BIND_STRUCT_METHOD(st, hide, MARGS("object"));
    BIND_STRUCT_METHOD(st, isolate, MARGS("object"));
    BIND_STRUCT_METHOD(st, showAll, MARGS());
    BIND_STRUCT_METHOD(st, usePreset, MARGS("name"));
  }
  return st;
}

} // namespace forgedcc
