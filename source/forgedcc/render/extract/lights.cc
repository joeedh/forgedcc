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

string text(const char *format, const char *a, const char *b = "")
{
  char out[256];
  snprintf(out, sizeof(out), format, a, b);
  return string(out);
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
        }
        else {
          out->warnings.append(text("Only one sun is drawn; '%s' was left out for '%s', which is brighter.", name, sunName));
        }
        break;
      }
      case renderkit::LightKind::Point: {
        if (int(r.points.size()) == kMaxPointLights) {
          out->warnings.append(text("Only 16 point lights are drawn; '%s' was left out.", name));
          break;
        }
        PointLight p;
        p.position = double3(m[12], m[13], m[14]);
        p.color = colorOf(*l);
        p.intensity = intensity;
        p.shadowed = l->castShadows;
        p.name = name;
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
