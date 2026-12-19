#include "forgedcc/render/extract/lights.h"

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

constexpr double kPi = 3.14159265358979323846;
/* The brightest a light with a size is drawn: one whose size is next to nothing would overflow a float. */
constexpr double kMostRadiance = 1e30;
/* A light smaller than a micron across is drawn as one of a micron, in metres: its area would leave a float. */
constexpr double kLeastSize = 1e-6;

string text(const char *format, const char *a, const char *b = "")
{
  char out[256];
  snprintf(out, sizeof(out), format, a, b);
  return string(out);
}

/* A light's frame from its object's world matrix @p m, by columns: unit, at right angles and without scale. `z` is
 * the object's, so −z is the way a sun, a panel and a spot shine, also in a mirrored object; `x` is the object's x
 * as far as it is across z. */
struct Frame {
  double3 x, y, z;
};

/* False when the object's scale leaves no z. */
bool frameOf(const double *m, Frame *out)
{
  const double3 x(m[0], m[1], m[2]), y(m[4], m[5], m[6]), z(m[8], m[9], m[10]);
  const double length = std::sqrt(z.dot(z));
  if (!(length > 0.0) || !std::isfinite(length)) {
    return false;
  }
  out->z = z / length;
  double3 across = x - out->z * x.dot(out->z);
  if (!(across.dot(across) > 1e-20 * x.dot(x))) {
    /* An object without an x, or one along z: its y says as much. */
    across = y.cross(out->z);
  }
  if (!(across.dot(across) > 0.0)) {
    across = (std::fabs(out->z[2]) < 0.9 ? double3(0, 0, 1) : double3(1, 0, 0)).cross(out->z);
  }
  out->x = across / std::sqrt(across.dot(across));
  out->y = out->z.cross(out->x);
  return true;
}

float3 toFloat(const double3 &v)
{
  return float3(float(v[0]), float(v[1]), float(v[2]));
}

/* The shape, size and cone of @p l, whose strength is already @p p's intensity, and its radiance in place of that for
 * a light with a size. False when it can't be drawn, with @p why. */
bool shapeOf(const renderkit::Light &l, const double *m, PointLight *p, const char **why)
{
  const renderkit::LightKind kind = renderkit::LightKind(l.kind);
  const bool area = kind == renderkit::LightKind::Area, spot = kind == renderkit::LightKind::Spot;
  Frame f;
  if ((area || spot) && !frameOf(m, &f)) {
    *why = "It has no direction: its object is scaled to zero.";
    return false;
  }
  double size = 0.0;
  if (area) {
    const bool disc = renderkit::AreaShape(l.shape) == renderkit::AreaShape::Disc;
    const double w = l.width, h = disc ? l.width : l.height;
    if (!(w > 0.0 && std::isfinite(w))) {
      *why = "An area light needs a width above 0. Use a point light for a light without a size.";
      return false;
    }
    if (!(h > 0.0 && std::isfinite(h))) {
      *why = "An area light needs a height above 0. Use a point light for a light without a size.";
      return false;
    }
    const double x = std::fmax(w, kLeastSize), y = std::fmax(h, kLeastSize);
    size = disc ? kPi * 0.25 * x * x : x * y;
    p->shape = disc ? LightShape::Disc : LightShape::Rectangle;
    p->right = toFloat(f.x * (0.5 * x));
    p->up = toFloat(f.y * (0.5 * y));
  }
  else if (l.radius > 0.0f && std::isfinite(l.radius)) {
    p->shape = LightShape::Sphere;
    p->radius = float(std::fmax(double(l.radius), 0.5 * kLeastSize));
    size = kPi * double(p->radius) * double(p->radius);
  }
  if (spot) {
    const double angle = std::isfinite(l.spotAngle) ? double(l.spotAngle) : 0.8;
    const double blend = std::isfinite(l.spotBlend) ? double(l.spotBlend) : 0.0;
    p->spotAngle = float(std::fmin(std::fmax(angle, 0.001), 3.1415927));
    p->spotBlend = float(std::fmin(std::fmax(blend, 0.0), 1.0));
    p->direction = toFloat(f.z * -1.0);
  }
  const bool nits = area && renderkit::BrightnessIn(l.brightnessIn) == renderkit::BrightnessIn::Nits;
  if (p->shape != LightShape::Point && !nits) {
    p->intensity = float(std::fmin(double(p->intensity) / size, kMostRadiance));
  }
  return true;
}

float3 colorOf(const renderkit::Light &l)
{
  return float3(l.color[0], l.color[1], l.color[2]);
}

} // namespace

Status extractLights(coredcc::Context &ctx, float exposure, SceneLights *out)
{
  *out = SceneLights();
  RenderLights &r = out->lights;
  r.sun.intensity = 0.0f;
  r.sun.shadowed = false;
  r.environment.kind = EnvironmentKind::Constant;
  r.environment.color = float3(0.0f, 0.0f, 0.0f);
  r.environment.intensity = 1.0f;

  const coredcc::Scene *scene = coredcc::activeScene(ctx);
  if (scene == nullptr) {
    return Status::error(coredcc::StatusCode::FailedPrecondition, "the document has no scene to render");
  }
  const coredcc::Library &lib = *ctx.library();
  const std::span<const coredcc::ObjectEval> results = scene->results();
  const char *sunName = nullptr;
  float sunIntensity = -1.0f;
  const char *environmentName = nullptr;
  for (size_t i = 0; i < results.size(); i++) {
    const coredcc::ObjectEval &e = results[i];
    const renderkit::Light *l = renderkit::lightOf(lib, e.data);
    const bool hidden = (e.flags & uint32_t(coredcc::ObjectFlags::Hidden)) != 0;
    if (!e.member || l == nullptr || hidden || e.status != coredcc::EvalStatus::Ok) {
      continue;
    }
    out->any = true;
    const char *name = lib.get(scene->evaluatedObjects()[int(i)])->name().c_str();
    const double *m = static_cast<const double *>(e.dataWorld());
    const float strength = renderkit::lightIntensity(*l);
    const float intensity = std::isfinite(strength) && strength > 0.0f ? strength * exposure : 0.0f;
    switch (renderkit::LightKind(l->kind)) {
      case renderkit::LightKind::Sun: {
        /* Along the object's −z: the matrix's third column, negated. */
        const float3 d(float(-m[8]), float(-m[9]), float(-m[10]));
        if (!(d.dot(d) > 0.0f)) {
          out->warnings.append(text("Sun '%s' has no direction (its object is scaled to zero); it was left out.", name));
          break;
        }
        if (strength > sunIntensity) {
          if (sunName != nullptr) {
            out->warnings.append(text("Only one sun is drawn; '%s' was left out for '%s', which is brighter.", sunName, name));
          }
          sunName = name;
          sunIntensity = strength;
          r.sun.direction = d;
          r.sun.color = colorOf(*l);
          r.sun.intensity = intensity;
          r.sun.shadowed = l->castShadows;
          r.sun.angle = std::isfinite(l->angle) && l->angle > 0.0f ? std::fmin(l->angle, 0.17f) : 0.0f;
        }
        else {
          out->warnings.append(text("Only one sun is drawn; '%s' was left out for '%s', which is brighter.", name, sunName));
        }
        break;
      }
      case renderkit::LightKind::Point:
      case renderkit::LightKind::Area:
      case renderkit::LightKind::Spot: {
        if (int(r.points.size()) == kMaxPointLights) {
          out->warnings.append(text("Only 16 point, area and spot lights are drawn; '%s' was left out.", name));
          break;
        }
        PointLight p;
        p.position = double3(m[12], m[13], m[14]);
        p.color = colorOf(*l);
        p.intensity = intensity;
        p.shadowed = l->castShadows;
        p.name = name;
        const char *why = "";
        if (!shapeOf(*l, m, &p, &why)) {
          out->warnings.append(text("Light '%s' was left out. %s", name, why));
          break;
        }
        r.points.append(p);
        break;
      }
      case renderkit::LightKind::Environment:
        if (environmentName != nullptr) {
          out->warnings.append(text("Only one environment is drawn; '%s' was left out for '%s'.", name, environmentName));
          break;
        }
        environmentName = name;
        r.environment.color = colorOf(*l);
        r.environment.intensity = intensity;
        out->environmentImage = l->image;
        break;
    }
  }
  return Status();
}

} // namespace forgedcc::render::extract
