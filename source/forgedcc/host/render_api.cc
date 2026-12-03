/* forgedcc::render (render_api.h): the process's renderer, each document's render state, and the binding. */
#include "forgedcc/host/render_api.h"

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/host.h"
#include "forgedcc/render/cache.h"
#include "forgedcc/render/environment.h"
#include "forgedcc/render/extract/extract.h"
#include "forgedcc/render/output/files.h"
#include "forgedcc/render/renderer.h"
#include "forgedcc/render/view.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/bind/manager.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"

#include "litestl/binding/manager.h"
#include "litestl/util/alloc.h"

#include <chrono>
#include <functional>
#include <cstdlib>
#include <cstring>

namespace forgedcc {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;
namespace lbt = litestl::binding::types;

/* A document's: render_api.h. */
struct RenderState {
  render::extract::Extractor extractor;
  render::RenderWorld world;
  render::RenderCache *cache = nullptr;
  /* The environment image the world holds, by path. */
  string environmentPath;
};

namespace {

/* The process's renderer: made on the first render and never destroyed (render_api.h). */
struct ProcessRenderer {
  gpu::Device device;
  render::Renderer *renderer = nullptr;
  Status started;
  string adapter;
  /* How much of Dawn's log the last render took. */
  int logSeen = 0;
};

ProcessRenderer *processRenderer()
{
  static ProcessRenderer *p = nullptr;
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
    p->started = p->device.init(choice);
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

/* The camera and lights from the settings; the environment image is read when its path changes. */
Status setView(RenderState &st, const RenderSettings &s)
{
  render::RenderWorld &w = st.world;
  render::RenderCamera &c = w.camera;
  c.projection = s.orthographic ? render::Projection::Orthographic : render::Projection::Perspective;
  c.fovY = s.fovY;
  c.orthoHeight = s.orthoHeight;
  c.nearClip = s.nearClip;
  c.farClip = s.farClip;
  if (s.frameAll) {
    const double *from = render::kFrameFrom;
    render::frameAll(&c, w.bounds(), uint32_t(s.width), uint32_t(s.height), render::double3(from[0], from[1], from[2]));
  }
  else {
    c.world = render::lookAt(s.eye, s.target, s.up);
  }
  w.lights.sun.direction = toFloat3(s.sunDirection);
  w.lights.sun.color = toFloat3(s.sunColor);
  w.lights.sun.intensity = float(s.sunIntensity);
  w.lights.sun.shadowed = s.sunShadowed;
  render::Environment &e = w.lights.environment;
  e.intensity = float(s.environmentIntensity);
  if (s.environmentPath.size() == 0) {
    e.kind = render::EnvironmentKind::Constant;
    e.color = toFloat3(s.environmentColor);
    e.image.clear();
    e.width = e.height = 0;
    st.environmentPath = string();
  }
  else if (!(s.environmentPath == st.environmentPath)) {
    coredcc::Result<render::HdrImage> image = render::readHdrFile(s.environmentPath.c_str());
    if (!image.ok()) {
      return image.status();
    }
    e.kind = render::EnvironmentKind::Image;
    e.image = static_cast<Vector<float> &&>(image->rgb);
    e.width = image->width;
    e.height = image->height;
    st.environmentPath = s.environmentPath;
  }
  return w.validate();
}

string objectText(coredcc::Context &ctx, coredcc::BlockHandle h)
{
  const coredcc::Library &lib = *ctx.library();
  if (!lib.get(h)) {
    return string();
  }
  const coredcc::PropValue pointer = coredcc::detail::pointerTo(lib, h);
  return string(coredcc::formatRef(ctx.runtime(), *pointer.tryPointer()).c_str());
}

Status writeFiles(const RenderSettings &s, const render::FrameOutputs &out)
{
  namespace o = render::output;
  if (s.displayPath.size() > 0) {
    CDCC_TRY(o::writeDisplay(s.displayPath.c_str(), out.display));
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
  return Status();
}

Status checkSettings(const RenderSettings &s, render::FrameSettings *fs)
{
  if (s.width < 1 || s.height < 1 || s.width > 16384 || s.height > 16384) {
    return Status::error(StatusCode::InvalidArgument, "the image's width and height must be from 1 to 16384");
  }
  if (s.toneMap == string("aces")) {
    fs->toneMap = render::ToneMap::Aces;
  }
  else if (s.toneMap == string("reinhard")) {
    fs->toneMap = render::ToneMap::Reinhard;
  }
  else {
    return Status::error(StatusCode::InvalidArgument, "the tone map must be \"aces\" or \"reinhard\"");
  }
  fs->width = uint32_t(s.width);
  fs->height = uint32_t(s.height);
  fs->exposure = float(s.exposure);
  fs->samples = uint32_t(s.samples);
  fs->outputs.display = true;
  fs->outputs.toneMapped = false;
  fs->outputs.depth = s.depth || s.depthPath.size() > 0;
  fs->outputs.normal = s.normalPath.size() > 0;
  fs->outputs.id = s.ids || s.idPath.size() > 0 || s.idPngPath.size() > 0;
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

RenderResult renderDocument(Host &h, const RenderSettings &settings)
{
  const auto start = std::chrono::steady_clock::now();
  RenderResult r;
  render::FrameSettings fs;
  r.status = checkSettings(settings, &fs);
  if (!r.status.ok()) {
    return r;
  }
  ProcessRenderer *p = processRenderer();
  r.adapter = p->adapter;
  if (!p->started.ok()) {
    r.status = p->started;
    return r;
  }
  r.startMs = millisecondsSince(start);
  const auto extracted = std::chrono::steady_clock::now();
  RenderState *&st = h.renderState();
  if (st == nullptr) {
    st = litestl::alloc::New<RenderState>("forgedcc render state");
    st->cache = litestl::alloc::New<render::RenderCache>("forgedcc render cache", std::ref(p->device));
  }
  coredcc::Context &ctx = h.context();

  render::extract::ExtractCounts ec;
  render::extract::ExtractOptions eo;
  eo.exposure = render::extract::exposureScale(settings.ev100);
  r.status = st->extractor.extract(ctx, &st->world, &ec, eo);
  for (const string &w : ec.warnings) {
    r.warningList.append(w);
  }
  if (r.status.ok()) {
    r.status = setView(*st, settings);
  }
  r.extractMs = millisecondsSince(extracted);
  if (!r.status.ok()) {
    return r;
  }

  const auto drawn = std::chrono::steady_clock::now();
  render::FrameOutputs out;
  r.status = p->renderer->render(*st->cache, st->world, fs, &out);
  r.renderMs = millisecondsSince(drawn);
  for (const string &problem : out.problems) {
    r.warningList.append(problem);
  }
  const Vector<string> &log = p->device.log();
  for (int i = p->logSeen; i < int(log.size()); i++) {
    r.warningList.append(string("Dawn: ") + log[i].c_str());
  }
  p->logSeen = int(log.size());
  if (!r.status.ok()) {
    return r;
  }

  const auto written = std::chrono::steady_clock::now();
  r.status = writeFiles(settings, out);
  r.writeMs = millisecondsSince(written);

  r.width = settings.width;
  r.height = settings.height;
  const render::FrameCounts &c = out.counts;
  r.objectsDrawn = int32_t(c.objectsDrawn);
  r.objectsWritten = int32_t(c.objectsWritten);
  r.meshesUploaded = int32_t(c.meshesUploaded);
  r.bytesUploaded = double(c.bytesUploaded);
  r.lists = int32_t(c.lists);
  r.listsCulled = int32_t(c.listsCulled);
  r.bundlesEncoded = int32_t(c.bundlesEncoded);
  r.programsPending = int32_t(c.programsPending);
  r.programsFailed = int32_t(c.programsFailed);
  r.meshesBuilt = int32_t(ec.meshesBuilt);
  r.objectsSkipped = int32_t(ec.objectsSkipped);
  r.facesSkipped = int32_t(ec.facesSkipped);
  for (const render::IdEntry &e : out.ids) {
    r.idList.append(int32_t(e.id));
    r.objectList.append(objectText(ctx, st->extractor.objectOf(e.id)));
  }
  if (fs.outputs.id) {
    r.idPixels.resize(int(out.id.data.size() / 4));
    memcpy(r.idPixels.data(), out.id.data.data(), out.id.data.size());
  }
  if (fs.outputs.depth) {
    r.depthPixels.resize(int(out.depth.data.size() / 4));
    memcpy(r.depthPixels.data(), out.depth.data.data(), out.depth.data.size());
  }
  r.totalMs = millisecondsSince(start);
  return r;
}

int32_t RenderResult::idAt(int32_t x, int32_t y) const
{
  if (x < 0 || y < 0 || x >= width || y >= height || idPixels.size() != size_t(width) * height) {
    return -1;
  }
  return int32_t(idPixels[y * width + x]);
}

double RenderResult::depthAt(int32_t x, int32_t y) const
{
  if (x < 0 || y < 0 || x >= width || y >= height || depthPixels.size() != size_t(width) * height) {
    return -1.0;
  }
  return depthPixels[y * width + x];
}

string RenderResult::objectOf(int32_t id) const
{
  for (int i = 0; i < int(idList.size()); i++) {
    if (idList[i] == id) {
      return objectList[i];
    }
  }
  return string();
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
    BIND_STRUCT_MEMBER(st, environmentIntensity);
    BIND_STRUCT_MEMBER(st, exposure);
    BIND_STRUCT_MEMBER(st, ev100);
    BIND_STRUCT_MEMBER(st, toneMap);
    BIND_STRUCT_MEMBER(st, samples);
    BIND_STRUCT_MEMBER(st, displayPath);
    BIND_STRUCT_MEMBER(st, depthPath);
    BIND_STRUCT_MEMBER(st, normalPath);
    BIND_STRUCT_MEMBER(st, idPath);
    BIND_STRUCT_MEMBER(st, idPngPath);
    BIND_STRUCT_MEMBER(st, depth);
    BIND_STRUCT_MEMBER(st, ids);
    BIND_STRUCT_METHOD(st, lookFrom, MARGS("ex", "ey", "ez", "tx", "ty", "tz"));
  }
  return st;
}

const lbt::Struct<RenderResult> *RenderResult::defineBindings()
{
  static lbt::Struct<RenderResult> *st = nullptr;
  if (!st) {
    litestl::alloc::PermanentGuard guard;
    st = new lbt::Struct<RenderResult>("forgedcc::RenderResult", sizeof(RenderResult));
    BIND_STRUCT_COPY_CONSTRUCTOR(st);
    BIND_STRUCT_MEMBER(st, status);
    BIND_STRUCT_MEMBER(st, adapter);
    BIND_STRUCT_MEMBER(st, width);
    BIND_STRUCT_MEMBER(st, height);
    BIND_STRUCT_MEMBER(st, objectsDrawn);
    BIND_STRUCT_MEMBER(st, objectsWritten);
    BIND_STRUCT_MEMBER(st, meshesUploaded);
    BIND_STRUCT_MEMBER(st, bytesUploaded);
    BIND_STRUCT_MEMBER(st, lists);
    BIND_STRUCT_MEMBER(st, listsCulled);
    BIND_STRUCT_MEMBER(st, bundlesEncoded);
    BIND_STRUCT_MEMBER(st, programsPending);
    BIND_STRUCT_MEMBER(st, programsFailed);
    BIND_STRUCT_MEMBER(st, meshesBuilt);
    BIND_STRUCT_MEMBER(st, objectsSkipped);
    BIND_STRUCT_MEMBER(st, facesSkipped);
    BIND_STRUCT_MEMBER(st, startMs);
    BIND_STRUCT_MEMBER(st, extractMs);
    BIND_STRUCT_MEMBER(st, renderMs);
    BIND_STRUCT_MEMBER(st, writeMs);
    BIND_STRUCT_MEMBER(st, totalMs);
    BIND_STRUCT_METHOD(st, ids, MARGS());
    BIND_STRUCT_METHOD(st, warningCount, MARGS());
    BIND_STRUCT_METHOD(st, warning, MARGS("i"));
    BIND_STRUCT_METHOD(st, idAt, MARGS("x", "y"));
    BIND_STRUCT_METHOD(st, depthAt, MARGS("x", "y"));
    BIND_STRUCT_METHOD(st, objectOf, MARGS("id"));
  }
  return st;
}

void addRenderBindings(litestl::binding::BindingManager *mgr)
{
  mgr->add(litestl::binding::Bind<RenderSettings>());
  mgr->add(litestl::binding::Bind<RenderResult>());
  BIND_FUNCTION(mgr, "forgedcc::render", forgedcc::renderDocument, MARGS("h", "settings"));
}

} // namespace forgedcc
