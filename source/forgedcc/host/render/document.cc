/* forgedcc::render (host/render_api.h): the process's renderer, each document's render state, the render, and the
 * binding of the function. */
#include "forgedcc/host/render_api.h"
#include "forgedcc/host/render/frame.h"

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/disk_cache.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/generated.h"
#include "forgedcc/host/host.h"
#include "forgedcc/render/cache.h"
#include "forgedcc/render/environment.h"
#include "forgedcc/render/extract/camera.h"
#include "forgedcc/render/extract/extract.h"
#include "forgedcc/render/extract/lights.h"
#include "forgedcc/render/images/world_images.h"
#include "forgedcc/render/output/files.h"
#include "forgedcc/render/output/readable.h"
#include "forgedcc/render/renderer.h"
#include "forgedcc/render/view.h"

#include "coredcc/bind/foreign_command.h"
#include "coredcc/api/ref_text.h"
#include "coredcc/bind/manager.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/scene.h"

#include "litestl/binding/manager.h"
#include "litestl/util/alloc.h"
#include "litestl/util/map.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <cstdlib>
#include <cstring>
#include <numeric>
#include <vector>

namespace forgedcc {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;

namespace {

/* lightsFrom "inspection" (stage 3b): the environment's radiance and the light's, in relative units. The plan started
 * from 0.5 and 1.5; more of the light from the environment lets AO show more in pockets (docs/rendering.md). */
constexpr double kInspectionEnvironment = 0.7;
constexpr double kInspectionLight = 0.6;

/* The process's renderer: made on the first render and never destroyed (render_api.h). */
struct ProcessRenderer {
  gpu::Device device;
  render::Renderer *renderer = nullptr;
  /* Image Texture nodes' files, looked at once a call (images/files.h). */
  render::images::ImageFiles files;
  Status started;
  string adapter;
  /* How much of Dawn's log the last render took. */
  int logSeen = 0;
};

/* Made by processRenderer(), and only there, so that the first render's start time counts its making. */
ProcessRenderer *theRenderer = nullptr;

ProcessRenderer *processRenderer()
{
  ProcessRenderer *&p = theRenderer;
  if (p != nullptr) {
    return p;
  }
  {
    litestl::alloc::PermanentGuard guard;
    p = litestl::alloc::New<ProcessRenderer>("forgedcc process renderer");
  }
  const char *env = getenv("FORGEDCC_ADAPTER");
  gpu::AdapterChoice choice = gpu::AdapterChoice::Warp;
  if (env != nullptr && env[0] != 0 && strcmp(env, "warp") != 0) {
    if (strcmp(env, "hardware") != 0) {
      p->started = Status::error(StatusCode::InvalidArgument,
                                 (string("FORGEDCC_ADAPTER is \"") + env + "\": it must be warp or hardware").c_str());
      return p;
    }
    choice = gpu::AdapterChoice::Hardware;
  }
  p->started = gpu::loadLibraries();
  if (p->started.ok()) {
    p->started = p->device.init(choice, gpu::processDiskCache());
  }
  if (p->started.ok()) {
    p->adapter = p->device.adapter().toString();
    litestl::alloc::PermanentGuard guard;
    p->renderer = litestl::alloc::New<render::Renderer>("forgedcc renderer", std::ref(p->device));
    p->started = p->renderer->init();
  }
  return p;
}

double millisecondsSince(std::chrono::steady_clock::time_point t)
{
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
}

render::float3 toFloat3(const litestl::math::double3 &v)
{
  return render::float3(float(v[0]), float(v[1]), float(v[2]));
}

/* Reads the environment's image into @p e when its path changed; an empty path is the constant color. */
Status loadEnvironment(RenderState &st, const string &path, render::Environment &e)
{
  if (path.size() == 0) {
    e.kind = render::EnvironmentKind::Constant;
    e.image.clear();
    e.width = e.height = 0;
    st.environmentPath = string();
    return Status();
  }
  if (path == st.environmentPath && e.kind == render::EnvironmentKind::Image) {
    return Status();
  }
  coredcc::Result<render::HdrImage> image = render::readHdrFile(path.c_str());
  if (!image.ok()) {
    return image.status();
  }
  e.kind = render::EnvironmentKind::Image;
  e.image = static_cast<Vector<float> &&>(image->rgb);
  e.width = image->width;
  e.height = image->height;
  st.environmentPath = path;
  return Status();
}

/*
 * The camera from @p sceneCamera and the lights from @p scene when they are given (C3), else from the settings. A
 * scene environment's image that can't be read is reported and drawn as its color; a settings one fails the
 * render, since it is the caller's argument.
 */
Status setView(coredcc::Context &ctx, RenderState &st, const RenderSettings &s,
               const render::RenderCamera *sceneCamera, const render::extract::SceneLights *scene,
               Vector<string> *warnings)
{
  render::RenderWorld &w = st.world;
  if (sceneCamera != nullptr) {
    w.camera = *sceneCamera;
  }
  else {
    CDCC_TRY(placeCamera(ctx, st, s));
  }
  if (scene != nullptr) {
    /* The environment's image stays in the world until its path changes. */
    w.lights.sun = scene->lights.sun;
    w.lights.points = scene->lights.points;
    w.lights.environment.color = scene->lights.environment.color;
    w.lights.environment.intensity = scene->lights.environment.intensity;
    const Status read = loadEnvironment(st, scene->environmentImage, w.lights.environment);
    if (!read.ok()) {
      warnings->append(string("The environment's image couldn't be read, so its color was drawn instead: ") +
                       read.message());
      CDCC_TRY(loadEnvironment(st, string(), w.lights.environment));
    }
    return w.validate();
  }
  w.lights.points.clear();
  render::Environment &e = w.lights.environment;
  if (s.lightsFrom == string("inspection")) {
    /* Stage 3b: an even white environment and a light travelling along the view, unshadowed. */
    const double *c = w.camera.world.m; /* column-major: the camera looks down its −z, column 2 */
    w.lights.sun.direction = render::float3(-float(c[8]), -float(c[9]), -float(c[10]));
    w.lights.sun.color = render::float3(1.0f, 1.0f, 1.0f);
    w.lights.sun.intensity = float(kInspectionLight);
    w.lights.sun.shadowed = false;
    e.intensity = float(kInspectionEnvironment);
    e.color = render::float3(1.0f, 1.0f, 1.0f);
    CDCC_TRY(loadEnvironment(st, string(), e));
    return w.validate();
  }
  w.lights.sun.direction = toFloat3(s.sunDirection);
  w.lights.sun.color = toFloat3(s.sunColor);
  w.lights.sun.intensity = float(s.sunIntensity);
  w.lights.sun.shadowed = s.sunShadowed;
  e.intensity = float(s.environmentIntensity);
  e.color = toFloat3(s.environmentColor);
  CDCC_TRY(loadEnvironment(st, s.environmentPath, e));
  return w.validate();
}

/*
 * Under the scene's lights, a picture whose mean is under 2% or over 98% gets a warning with the EV100 that
 * would bring it near 18%. The display is tone-mapped sRGB, so this decodes its mean and assumes the tone map
 * is near linear there: the suggestion is a starting point, not exact. With a transparent background the mean is the
 * surfaces' alone, by their coverage; a picture of nothing gets no warning.
 */
void checkExposure(const render::FrameOutputs &out, double ev100, Vector<string> *warnings)
{
  const Vector<uint8_t> &d = out.display.data;
  if (d.size() < 4) {
    return;
  }
  double sum = 0.0, covered = 0.0;
  for (int i = 0; i + 3 < int(d.size()); i += 4) {
    const double coverage = d[i + 3] / 255.0;
    sum += coverage * ((0.2126 * d[i] + 0.7152 * d[i + 1] + 0.0722 * d[i + 2]) / 255.0);
    covered += coverage;
  }
  if (covered == 0.0) {
    return;
  }
  const double mean = sum / covered;
  if (mean >= 0.02 && mean <= 0.98) {
    return;
  }
  const double linear = mean <= 0.04045 ? mean / 12.92 : std::pow((mean + 0.055) / 1.055, 2.4);
  const double suggest = ev100 + std::log2(std::fmax(linear, 1e-6) / 0.18);
  char text[256];
  snprintf(text, sizeof(text),
           "The picture is %s (mean %.1f%%). Try the camera's exposure at about EV100 %.1f, or change the lights.",
           mean < 0.02 ? "almost black" : "almost white", mean * 100.0, suggest);
  warnings->append(string(text));
}

/* The keys of the copies in a frame's rows (FrameOutputs::copy) as text, high half first, as coredcc's pick writes them.
 * @p cut: the lists that the cut view drew instead of some of the world's (SceneCut::lists). */
class CopyKeys {
public:
  CopyKeys(const render::extract::Extractor &extractor, const render::RenderWorld &world,
           const Vector<render::RenderPlacements> &cut, const render::FrameOutputs &out)
      : extractor_(extractor), rows_(out.copyRows)
  {
    for (const Vector<render::RenderPlacements> *lists : {&world.placements, &cut}) {
      for (const render::RenderPlacements &p : *lists) {
        lists_.insert(p.id, &p);
      }
    }
  }
  size_t rowCount() const
  {
    const int n = int(rows_.size());
    return n == 0 ? 0 : size_t(rows_[n - 1].first) + rows_[n - 1].count;
  }
  /* "" for a row that no list has. */
  string of(uint32_t row) const
  {
    const render::CopyRows *first = rows_.data(), *last = first + rows_.size();
    const render::CopyRows *at =
        std::upper_bound(first, last, row, [](uint32_t r, const render::CopyRows &c) { return r < c.first; });
    if (at == first) {
      return string();
    }
    --at;
    const render::RenderPlacements *const *found = lists_.lookup_ptr(at->list);
    const uint32_t place = row - at->first;
    if (found == nullptr || place >= at->count || place >= (*found)->copyCount()) {
      return string();
    }
    const render::RenderPlacements &list = **found;
    const uint64_t block = list.source != 0 ? list.source : list.id;
    const coredcc::Hash128 key = extractor_.copyKey(block, list.places[int(place)]);
    /* By hand, since a picture can show 100,000 copies and snprintf took half of their time. */
    char text[33] = {};
    for (int i = 0; i < 16; i++) {
      text[15 - i] = "0123456789abcdef"[key.hi >> (4 * i) & 15];
      text[31 - i] = "0123456789abcdef"[key.lo >> (4 * i) & 15];
    }
    return key == coredcc::Hash128() ? string() : string(text);
  }

private:
  const render::extract::Extractor &extractor_;
  const Vector<render::CopyRows> &rows_;
  litestl::util::Map<uint64_t, const render::RenderPlacements *> lists_;
};

/* Every (id, face) in the picture, with its face's pointer text, into @p r's table, merged with what is there
 * (a sheet's earlier tiles). Done when the result is made, while the numbers still name those faces. */
void nameFaces(coredcc::Context &ctx, const render::extract::Extractor &extractor, const render::FrameOutputs &out,
               RenderResult *r)
{
  if (out.face.data.size() == 0 || out.id.data.size() != out.face.data.size()) {
    return;
  }
  std::vector<uint64_t> keys;
  const size_t n = out.face.data.size() / 4;
  uint64_t last = ~0ull;
  for (size_t i = 0; i < n; i++) {
    uint32_t id, face;
    memcpy(&id, out.id.data.data() + i * 4, 4);
    memcpy(&face, out.face.data.data() + i * 4, 4);
    const uint64_t key = RenderResult::faceKey(id, face);
    if (face != 0 && key != last) {
      keys.push_back(key);
      last = key;
    }
  }
  for (int i = 0; i < int(r->faceKeys.size()); i++) {
    keys.push_back(r->faceKeys[i]);
  }
  std::sort(keys.begin(), keys.end());
  keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
  const coredcc::Library &lib = *ctx.library();
  litestl::util::Vector<litestl::util::string> paths;
  for (uint64_t key : keys) {
    const uint64_t *first = r->faceKeys.data(), *end = first + r->faceKeys.size();
    const uint64_t *had = std::lower_bound(first, end, key);
    if (had != end && *had == key) {
      paths.append(r->facePathList[int(had - first)]);
      continue;
    }
    const coredcc::BlockHandle data = extractor.dataOf(uint32_t(key >> 32));
    const coredcc::StableRef ref = extractor.faceRef(lib, data, uint32_t(key) - 1);
    paths.append(string(ref.isNull() ? "" : coredcc::formatRef(ctx.runtime(), ref).c_str()));
  }
  r->faceKeys.clear();
  for (uint64_t key : keys) {
    r->faceKeys.append(key);
  }
  r->facePathList = static_cast<litestl::util::Vector<litestl::util::string> &&>(paths);
}

/* Turns the copies in @p out from rows (FrameOutputs::copy) into 1 + the place of their keys in @p r's table, which it makes.
 * Done when the result is made, as a row names a copy only in the version of the list it was drawn from. */
void nameInstances(const RenderState &st, render::FrameOutputs *out, RenderResult *r)
{
  if (out->copy.data.size() == 0) {
    return;
  }
  const CopyKeys keys(st.extractor, st.world, st.cut.lists(), *out);
  /* For each row, 1 + the place of its key once it has one. */
  std::vector<uint32_t> known(keys.rowCount(), 0u);
  for (size_t at = 0; at < out->copy.data.size(); at += 4) {
    uint8_t *pixel = out->copy.data.data() + at;
    uint32_t row;
    memcpy(&row, pixel, 4);
    if (row == 0) {
      continue;
    }
    uint32_t code = 0; /* a row past every list's has no key */
    if (row <= known.size()) {
      uint32_t &had = known[row - 1];
      if (had == 0) {
        r->instanceKeys.append(keys.of(row - 1));
        had = uint32_t(r->instanceKeys.size());
      }
      code = had;
    }
    memcpy(pixel, &code, 4);
  }
}

/* The places in a list of areas that cut.most leaves: all of them in their order, or the largest first. */
std::vector<int> largest(const std::vector<double> &areas, int most)
{
  std::vector<int> places(areas.size());
  std::iota(places.begin(), places.end(), 0);
  if (most > 0 && places.size() > size_t(most)) {
    std::stable_sort(places.begin(), places.end(), [&](int a, int b) { return areas[size_t(a)] > areas[size_t(b)]; });
    places.resize(size_t(most));
  }
  return places;
}

void addGeneratedWarnings(coredcc::Context &ctx, RenderResult *r)
{
  for (const string &w : generatedWarnings(ctx)) {
    r->warningList.append(w);
  }
}

/* What the result says about the cut: the areas, the overlaps and the warnings. The world is whole again. */
void describeCut(coredcc::Context &ctx, const RenderState &st, const RenderSettings &s, RenderResult *r)
{
  const render::cut::CutResult &cut = st.cut.result;
  auto object = [&](int place) { return st.extractor.objectOf(st.world.objects[place].id); };
  char area[40];
  std::vector<int> cutPlaces;
  std::vector<double> areas;
  for (int i = 0; i < int(cut.objects.size()); i++) {
    if (cut.objects[i].state == render::cut::CutState::Cut && cut.objects[i].tooMany == 0) {
      cutPlaces.push_back(i);
      areas.push_back(cut.objects[i].area);
    }
  }
  r->cutAreaCount = int32_t(areas.size());
  /* Before the texts are made: with thousands of objects those take most of the time. */
  for (const int k : largest(areas, s.cut.most)) {
    snprintf(area, sizeof(area), "%.6g ", areas[size_t(k)]);
    r->cutAreaList.append(string(area) + objectText(ctx, object(cutPlaces[size_t(k)])));
  }
  areas.clear();
  for (const render::cut::Overlap &l : cut.overlaps) {
    areas.push_back(l.area);
  }
  r->overlapCount = int32_t(areas.size());
  for (const int k : largest(areas, s.cut.most)) {
    const render::cut::Overlap &l = cut.overlaps[k];
    snprintf(area, sizeof(area), "%.6g ", l.area);
    r->overlapList.append(string(area) + objectText(ctx, object(l.first)) + " and " +
                          objectText(ctx, object(l.second)));
  }
  const coredcc::Library &lib = *ctx.library();
  auto name = [&](int place) {
    const coredcc::BlockHandle h = object(place);
    return lib.get(h) ? string(lib.get(h)->name().c_str()) : string();
  };
  const bool marked = s.backFaces == string("marked");
  for (const string &w : cutWarnings(cut, st.cut.plane, st.world.bounds(), marked, name)) {
    r->warningList.append(w);
  }
}

Status writeFiles(const RenderSettings &s, const render::FrameOutputs &out, RenderResult *r)
{
  namespace o = render::output;
  if (s.displayPath.size() > 0) {
    CDCC_TRY(o::writeDisplay(s.displayPath.c_str(), out.display, s.transparent));
  }
  if (s.hdrPath.size() > 0) {
    uint64_t limited = 0;
    CDCC_TRY(o::writeHdr(s.hdrPath.c_str(), out.hdr, out.hdrScale, &limited));
    if (s.transparent) {
      r->warningList.append(string("The .hdr file has no alpha: its background is black, and its edges are darker by "
                                   "the part of the pixel they don't cover. Render it without transparent to keep "
                                   "the background."));
    }
    if (limited > 0) {
      char text[256];
      snprintf(text, sizeof(text),
               "%llu pixels in the .hdr file are cut at about %.0f, the most the renderer holds: their radiance is "
               "higher. Raise the EV100, or lower the lights, to keep it.",
               static_cast<unsigned long long>(limited), double(o::kRadianceLimit));
      r->warningList.append(string(text));
    }
  }
  if (s.depthPath.size() > 0) {
    CDCC_TRY(o::writeDepth(s.depthPath.c_str(), out.depth));
  }
  if (s.normalPath.size() > 0) {
    CDCC_TRY(o::writeNormals(s.normalPath.c_str(), out.normal));
  }
  if (s.idPath.size() > 0 || s.idPngPath.size() > 0) {
    CDCC_TRY(o::writeIds(s.idPath.c_str(), s.idPngPath.c_str(), out.id));
  }
  if (s.idColorsPath.size() > 0) {
    CDCC_TRY(o::writeIdColors(s.idColorsPath.c_str(), out.id));
  }
  if (s.faceColorsPath.size() > 0) {
    CDCC_TRY(o::writeFaceColors(s.faceColorsPath.c_str(), out.id, out.face));
  }
  if (s.depthPngPath.size() > 0) {
    float nearDepth = 0.0f, farDepth = 0.0f;
    CDCC_TRY(o::writeDepthPng(s.depthPngPath.c_str(), out.depth, &nearDepth, &farDepth));
    r->depthPngNear = nearDepth;
    r->depthPngFar = farDepth;
  }
  return Status();
}

} // namespace

void destroyRenderState(RenderState *state)
{
  if (state != nullptr) {
    if (state->cache != nullptr) {
      litestl::alloc::Delete(state->cache);
    }
    litestl::alloc::Delete(state);
  }
}

namespace {
/* Per thread: only a render re-entered from a script on the same thread is nested. */
thread_local int rendersRunning = 0;
} // namespace

RenderCall::RenderCall() : nested(rendersRunning++ > 0)
{
}

RenderCall::~RenderCall()
{
  rendersRunning--;
}

bool RenderCall::running()
{
  return rendersRunning > 0;
}

coredcc::Status RenderCall::refusal()
{
  return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition,
                                "A render can't start while a script gives an object's geometry for another render.");
}

void beginRenderCall()
{
  ProcessRenderer *p = theRenderer; /* none yet: nothing is kept */
  if (p == nullptr) {
    return;
  }
  p->files.beginCall();
  if (p->started.ok()) {
    p->renderer->imageTextures().beginCall();
  }
}

namespace {

/* The document's render state, made at its first render. */
RenderState *renderStateOf(Host &h, ProcessRenderer *p)
{
  RenderState *&st = h.renderState();
  if (st == nullptr) {
    st = litestl::alloc::New<RenderState>("forgedcc render state");
    st->cache = litestl::alloc::New<render::RenderCache>("forgedcc render cache", std::ref(p->device));
  }
  return st;
}

} // namespace

bool renderFrame(Host &h, const RenderSettings &settings, RenderResult *result, render::FrameOutputs *frame)
{
  const auto start = std::chrono::steady_clock::now();
  RenderResult &r = *result;
  render::FrameOutputs &out = *frame;
  render::FrameSettings fs;
  r.status = toFrameSettings(settings, &fs);
  if (!r.status.ok()) {
    return false;
  }
  ProcessRenderer *p = processRenderer();
  r.adapter = p->adapter;
  if (!p->started.ok()) {
    r.status = p->started;
    return false;
  }
  r.startMs = millisecondsSince(start);
  const auto extracted = std::chrono::steady_clock::now();
  RenderState *st = renderStateOf(h, p);
  coredcc::Context &ctx = h.context();

  /* The camera first: its EV100 exposes the materials' emission and the lights. */
  render::extract::SceneCamera sc;
  r.status = coredcc::evaluateScene(ctx);
  if (r.status.ok()) {
    r.status = render::extract::extractCamera(ctx, &sc);
  }
  if (r.status.ok() && settings.cameraFrom == string("scene") && !sc.found) {
    const string why = sc.unusable.size() > 0 ? sc.unusable : string("the scene has no camera");
    r.status = Status::error(StatusCode::FailedPrecondition,
                             (string("cameraFrom is \"scene\", but ") + why.c_str() +
                              ". Set one with render.scene.setCamera, or use \"auto\".")
                                 .c_str());
    return false;
  }
  /* A named view frames the scene with the settings' camera. */
  const bool sceneCamera = sc.found && settings.cameraFrom != string("settings") && settings.view.size() == 0;
  r.cameraFrom = sceneCamera ? "scene" : "settings";
  if (settings.cameraFrom == string("auto") && sc.unusable.size() > 0) {
    string text = sc.unusable + ", so the render's own camera was used.";
    text[0] = 'T'; /* every reason starts "the scene's camera" */
    r.warningList.append(text);
  }
  if (sceneCamera) {
    for (const string &w : sc.warnings) {
      r.warningList.append(w);
    }
  }
  const double ev100 = sceneCamera ? sc.ev100 : settings.ev100;

  render::extract::ExtractCounts ec;
  render::extract::ExtractOptions eo;
  eo.exposure = render::extract::exposureScale(ev100);
  if (r.status.ok()) {
    r.status = st->extractor.extract(ctx, &st->world, &ec, eo);
  }
  if (r.status.ok()) {
    r.status = applyVisibility(ctx, *st, settings);
  }
  for (const string &w : ec.warnings) {
    r.warningList.append(w);
  }
  if (r.status.ok()) {
    addGeneratedWarnings(ctx, &r);
  }
  /* The scene's lights, pre-exposed: then the post pass's exposure is 1 (the plan's §3.2 and §3.8). */
  render::extract::SceneLights sl;
  if (r.status.ok()) {
    r.status = render::extract::extractLights(ctx, eo.exposure, &sl);
  }
  const bool sceneLights = settings.lightsFrom == string("scene") || (settings.lightsFrom == string("auto") && sl.any);
  r.lightsFrom = sceneLights ? "scene" : settings.lightsFrom == string("inspection") ? "inspection" : "settings";
  if (sceneLights) {
    fs.exposure = 1.0f;
    for (const string &w : sl.warnings) {
      r.warningList.append(w);
    }
  }
  if (r.status.ok()) {
    r.status = setView(ctx, *st, settings, sceneCamera ? &sc.camera : nullptr, sceneLights ? &sl : nullptr, &r.warningList);
  }
  r.extractMs = millisecondsSince(extracted);
  if (!r.status.ok()) {
    return false;
  }

  if (settings.cut.on) {
    const auto cutting = std::chrono::steady_clock::now();
    r.status = st->cut.apply(settings.cut, &st->world);
    r.cutMs = millisecondsSince(cutting);
    if (!r.status.ok()) {
      return false;
    }
  }
  if (fs.picture) {
    render::images::DecodeLimits limits;
    limits.maxSide = p->device.limits().maxTextureDimension2D;
    render::images::loadWorldImages(p->files, settings.imageFolder.c_str(), limits, &st->world, &r.warningList);
  }
  const auto drawn = std::chrono::steady_clock::now();
  r.status = p->renderer->render(*st->cache, st->world, fs, &out);
  r.renderMs = millisecondsSince(drawn);
  /* Before anything else reads the world: the camera's target comes from the whole scene. */
  st->cut.restore(&st->world);
  for (const string &problem : out.problems) {
    r.warningList.append(problem);
  }
  /* Bounced light has these shadows in a single frame too, unless the scene was too large for it. */
  if (settings.picture && settings.environmentShadows && settings.accumulate == 1 && !out.bouncedLight &&
      !settings.environmentShadowsFromPreset)
  {
    r.warningList.append(string("environmentShadows does nothing in a single frame. Set accumulate to 64 or more to see "
                                "shadows from the environment."));
  }
  const Vector<string> &log = p->device.log();
  for (int i = p->logSeen; i < int(log.size()); i++) {
    r.warningList.append(string("Dawn: ") + log[i].c_str());
  }
  p->logSeen = int(log.size());
  if (!r.status.ok()) {
    return false;
  }

  describeCamera(st->world, ev100, &r);
  r.hdrToNits = sceneLights && fs.outputs.hdr ? 1.0 / double(eo.exposure) : 0.0;
  r.width = settings.width;
  r.height = settings.height;
  const render::FrameCounts &c = out.counts;
  int faces = 0;
  if (settings.cut.on) {
    r.cutPixels = takeCutBits(&out, &faces);
    describeCut(ctx, *st, settings, &r);
  }
  /* A cut object once, without its faces. With lists left out this can count too few, never below 0. */
  r.objectsDrawn = std::max(int32_t(c.objectsDrawn) - int32_t(faces), 0);
  r.objectsWritten = int32_t(c.objectsWritten);
  r.meshesUploaded = int32_t(c.meshesUploaded);
  r.imagesUploaded = int32_t(c.imagesUploaded);
  r.bytesUploaded = double(c.bytesUploaded);
  r.lists = int32_t(c.lists);
  r.listsCulled = int32_t(c.listsCulled);
  r.bundlesEncoded = int32_t(c.bundlesEncoded);
  r.castGroups = int32_t(c.castGroups);
  r.castersDrawn = int32_t(c.castersDrawn);
  r.shadowMaps = int32_t(c.shadowMaps);
  r.sunShadowMaps = !out.shadow.valid ? 0 : out.shadow.split ? int32_t(render::kSunQuarters) : 1;
  r.shadowedLights = int32_t(c.shadowedLights);
  r.samples = int32_t(out.samples);
  r.programsPending = int32_t(c.programsPending);
  r.programsFailed = int32_t(c.programsFailed);
  r.programsCompiled = int32_t(c.programsCompiled);
  r.scatterObjects = int32_t(c.scatterObjects);
  r.compileMs = c.compileMilliseconds;
  r.gatherMs = c.gatherMilliseconds;
  r.gatherRays = double(c.gatherRays);
  r.aoRadius = double(out.aoRadius);
  r.meshesBuilt = int32_t(ec.meshesBuilt);
  r.objectsSkipped = int32_t(ec.objectsSkipped);
  r.facesSkipped = int32_t(ec.facesSkipped);
  r.networksKept = int32_t(ec.networksKept);
  r.networksRefilled = int32_t(ec.networksRefilled);
  r.networksCompiled = int32_t(ec.networksCompiled);
  r.lights = int32_t(ec.lights);
  r.cameras = int32_t(ec.cameras);
  if (sceneLights && fs.picture) {
    checkExposure(out, ev100, &r.warningList);
  }
  for (const char *pass : out.passes) {
    r.passList.append(string(pass));
  }
  for (const render::IdEntry &e : out.ids) {
    r.idList.append(int32_t(e.id));
    r.objectList.append(objectText(ctx, st->extractor.objectOf(e.id)));
  }
  nameFaces(ctx, st->extractor, out, &r);
  nameInstances(*st, &out, &r);
  r.totalMs = millisecondsSince(start);
  return true;
}

void finishRender(const RenderSettings &settings, const render::FrameOutputs &out, RenderResult *result)
{
  RenderResult &r = *result;
  const auto written = std::chrono::steady_clock::now();
  r.status = writeFiles(settings, out, &r);
  r.writeMs += millisecondsSince(written);
  r.totalMs += millisecondsSince(written);
  if (out.id.data.size() > 0) {
    r.idPixels.resize(int(out.id.data.size() / 4));
    memcpy(r.idPixels.data(), out.id.data.data(), out.id.data.size());
  }
  if (out.face.data.size() > 0) {
    r.facePixels.resize(int(out.face.data.size() / 4));
    memcpy(r.facePixels.data(), out.face.data.data(), out.face.data.size());
  }
  if (out.copy.data.size() > 0) {
    r.instancePixels.resize(int(out.copy.data.size() / 4));
    memcpy(r.instancePixels.data(), out.copy.data.data(), out.copy.data.size());
  }
  if (out.depth.data.size() > 0) {
    r.depthPixels.resize(int(out.depth.data.size() / 4));
    memcpy(r.depthPixels.data(), out.depth.data.data(), out.depth.data.size());
  }
  if (settings.normals) {
    const size_t n = out.normal.data.size() / 8;
    r.normalPixels.resize(int(n * 3));
    for (size_t i = 0; i < n * 3; i++) {
      uint16_t half;
      memcpy(&half, &out.normal.data[int((i / 3) * 8 + (i % 3) * 2)], 2);
      r.normalPixels[int(i)] = render::output::halfToFloat(half);
    }
  }
  if (out.display.data.size() > 0) {
    r.displayPixels.resize(int(out.display.data.size() / 4));
    memcpy(r.displayPixels.data(), out.display.data.data(), out.display.data.size());
  }
  if (out.backMask.data.size() > 0) {
    r.backFacePixels = double(render::output::backFacesDrawn(out.backMask.data.data(), out.backMask.width,
                                                             out.backMask.height));
  }
}

RenderResult renderDocument(Host &h, const RenderSettings &settings)
{
  RenderResult r;
  if (Status g = coredcc::script::hostGate(h.context(), "forgedcc::render", coredcc::script::HostGate::Read); !g.ok()) {
    r.status = g;
    return r;
  }
  const RenderCall call;
  if (call.nested) {
    r.status = RenderCall::refusal();
    return r;
  }
  const auto start = std::chrono::steady_clock::now();
  r.status = bringGeneratedUpToDate(h.context());
  if (!r.status.ok()) {
    return r;
  }
  r.generateMs = millisecondsSince(start);
  render::FrameOutputs out;
  beginRenderCall();
  if (renderFrame(h, settings, &r, &out)) {
    r.totalMs += r.generateMs;
    finishRender(settings, out, &r);
  }
  return r;
}

RenderResult drawnObjects(Host &h)
{
  RenderResult r;
  if (Status g = coredcc::script::hostGate(h.context(), "forgedcc::drawnObjects", coredcc::script::HostGate::Read);
      !g.ok())
  {
    r.status = g;
    return r;
  }
  const RenderCall call;
  if (call.nested) {
    r.status = RenderCall::refusal();
    return r;
  }
  const auto start = std::chrono::steady_clock::now();
  ProcessRenderer *p = processRenderer();
  r.adapter = p->adapter;
  r.status = p->started;
  if (!r.status.ok()) {
    return r;
  }
  RenderState *st = renderStateOf(h, p);
  coredcc::Context &ctx = h.context();
  r.status = bringGeneratedUpToDate(ctx);
  if (r.status.ok()) {
    r.status = coredcc::evaluateScene(ctx);
  }
  render::extract::ExtractCounts ec;
  render::extract::ExtractOptions eo;
  eo.exposure = render::extract::exposureScale(RenderSettings().ev100);
  if (r.status.ok()) {
    r.status = st->extractor.extract(ctx, &st->world, &ec, eo);
  }
  if (!r.status.ok()) {
    return r;
  }
  for (const string &w : ec.warnings) {
    r.warningList.append(w);
  }
  addGeneratedWarnings(ctx, &r);
  /* The renderer's own test (render/renderer.cc, the id table), without the GPU's copies. */
  const render::MeshIndex index(st->world);
  for (const render::RenderObject &o : st->world.objects) {
    bool drawn = false;
    render::forEachPlaced(index, o, [&](const render::Placed &p) {
      drawn = drawn || (p.mesh != nullptr && p.mesh->indices.size() > 0);
    });
    if (drawn) {
      r.idList.append(int32_t(o.id));
      r.objectList.append(objectText(ctx, st->extractor.objectOf(o.id)));
    }
  }
  r.extractMs = r.totalMs = millisecondsSince(start);
  return r;
}

void addRenderBindings(litestl::binding::BindingManager *mgr)
{
  mgr->add(litestl::binding::Bind<RenderAoSettings>());
  mgr->add(litestl::binding::Bind<RenderBouncedLightSettings>());
  mgr->add(litestl::binding::Bind<RenderOutlineSettings>());
  mgr->add(litestl::binding::Bind<RenderCavitySettings>());
  mgr->add(litestl::binding::Bind<RenderSharpenSettings>());
  mgr->add(litestl::binding::Bind<RenderScatterSettings>());
  mgr->add(litestl::binding::Bind<RenderCutSettings>());
  mgr->add(litestl::binding::Bind<RenderSettings>());
  mgr->add(litestl::binding::Bind<RenderResult>());
  mgr->add(litestl::binding::Bind<RenderDifference>());
  BIND_FUNCTION(mgr, "forgedcc::render", forgedcc::renderDocument, MARGS("h", "settings"));
  BIND_FUNCTION(mgr, "forgedcc::drawnObjects", forgedcc::drawnObjects, MARGS("h"));
  BIND_FUNCTION(mgr, "forgedcc::renderSheet", forgedcc::renderSheet, MARGS("h", "settings", "views"));
  BIND_FUNCTION(mgr, "forgedcc::compareRenders", forgedcc::compareRenders, MARGS("before", "after"));
}

} // namespace forgedcc
