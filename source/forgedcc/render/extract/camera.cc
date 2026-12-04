#include "forgedcc/render/extract/camera.h"

#include "renderkit/renderkit.h"

#include "coredcc/lib/library.h"
#include "coredcc/scene/evaluated.h"
#include "coredcc/scene/scene.h"

#include <cmath>
#include <cstdio>

namespace forgedcc::render::extract {

using coredcc::BlockHandle;
using coredcc::Status;
using litestl::util::string;

namespace {

constexpr double kDegree = 3.14159265358979323846 / 180.0;

/* @p v within [lo, hi]; a value outside, or not a number, is drawn as the nearest bound (or `fallback`) and
 * reported. */
double drawn(double v, double lo, double hi, double fallback, const char *camera, const char *what,
             litestl::util::Vector<string> *warnings)
{
  const double d = !std::isfinite(v) ? fallback : v < lo ? lo : v > hi ? hi : v;
  if (d != v) {
    char text[256];
    snprintf(text, sizeof(text), "Camera '%s': its %s, %g, is outside %g to %g; drew it as %g.", camera, what, v, lo,
             hi, d);
    warnings->append(string(text));
  }
  return d;
}

/* The rotation of the unit quaternion (x, y, z, w) and the translation `at`, as columns of a rigid frame. */
Mat4d frame(const coredcc::quatd &q, const double *at)
{
  const double x = q[0], y = q[1], z = q[2], w = q[3];
  const double c[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)},
                          {2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)},
                          {2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)}};
  Mat4d m;
  for (int i = 0; i < 3; i++) {
    for (int col = 0; col < 3; col++) {
      m.at(i, col) = c[col][i];
    }
    m.at(i, 3) = at[i];
  }
  return m;
}

} // namespace

Status extractCamera(coredcc::Context &ctx, SceneCamera *out)
{
  *out = SceneCamera();
  const coredcc::Library &lib = *ctx.library();
  const BlockHandle sceneBlock = ctx.scene();
  const auto *view = sceneBlock ? static_cast<const renderkit::SceneView *>(
                                      lib.attachment(sceneBlock, coredcc::TypeId::of(renderkit::kSceneViewType)))
                                : nullptr;
  if (view == nullptr || view->camera.target.isNull()) {
    return Status();
  }
  const BlockHandle object = renderkit::sceneCamera(lib, sceneBlock);
  if (!object) {
    out->unusable = "the scene's camera was deleted";
    return Status();
  }
  const char *name = lib.get(object)->name().c_str();
  char text[256];
  const coredcc::Scene *scene = coredcc::activeScene(ctx);
  const coredcc::ObjectEval *e = nullptr;
  for (int i = 0; scene && i < int(scene->evaluatedObjects().size()); i++) {
    e = scene->evaluatedObjects()[i] == object ? &scene->results()[size_t(i)] : e;
  }
  if (e == nullptr || !e->member || e->status != coredcc::EvalStatus::Ok) {
    snprintf(text, sizeof(text), "the scene's camera '%s' isn't in the scene", name);
    out->unusable = text;
    return Status();
  }
  const renderkit::Camera *c = renderkit::cameraOf(lib, e->data);
  if (c == nullptr) {
    snprintf(text, sizeof(text), "the scene's camera '%s' no longer holds a camera", name);
    out->unusable = text;
    return Status();
  }
  out->found = true;
  RenderCamera &r = out->camera;
  r.projection = c->projection == int32_t(renderkit::CameraProjection::Orthographic) ? Projection::Orthographic
                                                                                      : Projection::Perspective;
  r.world = frame(e->state.rotation, static_cast<const double *>(e->state.world) + 12);
  r.fovY = drawn(c->fieldOfView, 1.0 * kDegree, 179.0 * kDegree, 0.8, name, "field of view", &out->warnings);
  r.orthoHeight = drawn(c->orthographicHeight, 1e-6, 1e9, 10.0, name, "orthographic height", &out->warnings);
  r.nearClip = drawn(c->nearClip, 1e-6, 1e9, 0.1, name, "near clip", &out->warnings);
  r.farClip = drawn(c->farClip, 1e-6, 1e9, 1000.0, name, "far clip", &out->warnings);
  if (r.nearClip >= r.farClip) {
    snprintf(text, sizeof(text), "Camera '%s': its near clip, %g, isn't less than its far clip, %g; drew it with 0.1 and "
             "1000.", name, r.nearClip, r.farClip);
    out->warnings.append(string(text));
    r.nearClip = 0.1;
    r.farClip = 1000.0;
  }
  out->ev100 = drawn(c->exposure, -10.0, 30.0, 15.0, name, "exposure", &out->warnings);
  return Status();
}

} // namespace forgedcc::render::extract
