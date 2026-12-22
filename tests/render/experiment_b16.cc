/* B16 of docs/plans/2026-12-21-subsurface-scattering.md, run by hand: the two color modes of subsurface scattering
 * side by side, so the owner can pick settings.scatter.colorAfter's default.
 *
 *   forgedcc_experiment_b16 <folder> [warp|hardware]
 *
 * Writes b16_checker.png and b16_face.png into <folder>, each three pictures wide: scattering off, on with the base
 * color blurred with the light (colorAfter false), and on with the base color after the blur (colorAfter true); and
 * b16_side.png, the face lit hard from the side, off and then on (the default), 64 samples each, for the guide. The
 * subjects are a checkered sphere and an ellipsoid head with painted eyes, brows and lips; their programs paint the
 * texture from the surface's position, and scatter with distances of 10, 2 and 1 pixels for red, green and blue. */
#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/render/output/files.h"
#include "forgedcc/render/renderer.h"
#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace forgedcc;
using namespace forgedcc::render;

namespace {

constexpr uint32_t kSize = 512;

/* The program, with @p color the body of `float3 colorOf(float3 p)`, p on the unit sphere. */
std::string program(const char *color)
{
  return std::string(R"(import mesh_interface;

float3 colorOf(float3 p)
{
)") + color + R"(
}

Lit litAt(FragmentIn i, Shading shading)
{
    Surface s;
    s.position = i.position;
    s.normal = normalize(i.normal);
    s.baseColor = colorOf(normalize(i.local));
    s.metallic = 0.0;
    s.roughness = 0.5;
    s.emission = float3(0.0);
    s.subsurface = 1.0;
    s.scatterDistance = float3(0.06, 0.012, 0.006);
    return litBy(s, reachingAt(i, shading), shading);
}
)";
}

const char *kChecker = R"(
    float u = atan2(p.y, p.x) / (2.0 * 3.14159265) * 16.0;
    float v = acos(clamp(p.z, -1.0, 1.0)) / 3.14159265 * 8.0;
    bool odd = ((int(floor(u)) + int(floor(v))) & 1) != 0;
    return odd ? float3(0.85, 0.85, 0.85) : float3(0.08, 0.16, 0.55);)";

/* The face looks along âˆ’y: eyes with whites, brows and lips on skin. */
const char *kFace = R"(
    float3 skin = float3(0.85, 0.6, 0.5);
    if (p.y > 0.0)
        return skin;
    for (int side = -1; side <= 1; side += 2)
    {
        float2 e = float2(p.x - 0.33 * side, p.z - 0.22);
        float r = length(e);
        if (r < 0.08)
            return float3(0.05, 0.04, 0.04);
        if (r < 0.15)
            return float3(0.9, 0.88, 0.85);
        if (abs(p.x - 0.33 * side) < 0.17 && p.z > 0.36 && p.z < 0.42)
            return float3(0.22, 0.13, 0.08);
    }
    float2 l = float2(p.x / 0.24, (p.z + 0.4) / 0.07);
    if (dot(l, l) < 1.0)
        return float3(0.62, 0.14, 0.15);
    return skin;)";

RenderWorld subject(const char *color, const double3 &scale)
{
  RenderWorld w;
  w.meshes.append(testing::makeUvSphere(1, 1.0f, 96, 48));
  RenderObject o;
  o.id = 1;
  o.mesh = 1;
  o.source = 1001;
  o.world = Mat4d::scaling(scale);
  RenderShader sh;
  sh.source = program(color).c_str();
  sh.scatters = true;
  for (int k = 0; k < 4; k++) {
    sh.values.append(0.0f);
  }
  w.shaders.append(sh);
  o.material.shader = 0;
  o.material.subsurface = 1.0f;
  w.objects.append(o);
  w.lights.sun.direction = float3(0.55f, 0.6f, -0.55f);
  w.lights.sun.intensity = 3.0f;
  w.lights.environment.color = float3(0.25f, 0.25f, 0.28f);
  w.lights.environment.intensity = 1.0f;
  w.camera.world = lookAt(double3(0, -6, 0.3), double3(0, 0, 0), double3(0, 0, 1));
  w.camera.fovY = 0.5;
  return w;
}

/* The panels: off, color blurred, color after; or with @p beforeAfter off and the default, at 64 samples. */
/* A hard light from the right, a little behind, and a dim sky: the terminator runs down the face. */
RenderWorld sideLit(RenderWorld w)
{
  w.lights.sun.direction = float3(-0.9f, 0.25f, -0.35f);
  w.lights.sun.intensity = 4.0f;
  w.lights.environment.intensity = 0.4f;
  return w;
}

bool sheet(Renderer &r, const RenderWorld &w, const std::string &path, bool beforeAfter = false)
{
  const int panels = beforeAfter ? 2 : 3;
  std::vector<uint8_t> out(size_t(kSize) * panels * kSize * 4);
  for (int panel = 0; panel < panels; panel++) {
    FrameSettings s;
    s.width = s.height = kSize;
    s.scatter.on = panel > 0;
    s.scatter.colorAfter = beforeAfter || panel == 2;
    s.accumulate = beforeAfter ? 64 : 1;
    FrameOutputs o;
    RenderCache cache(r.device());
    const coredcc::Status st = r.render(cache, w, s, &o);
    if (!st.ok()) {
      printf("rendering: %s\n", st.message());
      return false;
    }
    for (const auto &p : o.problems) {
      printf("problem: %s\n", p.c_str());
    }
    printf("%s, panel %d: %u objects drawn again\n", path.c_str(), panel, o.counts.scatterObjects);
    for (uint32_t y = 0; y < kSize; y++) {
      memcpy(out.data() + (size_t(y) * kSize * panels + size_t(panel) * kSize) * 4,
             o.display.data.data() + size_t(y) * kSize * 4, size_t(kSize) * 4);
    }
  }
  const coredcc::Status st = output::writePng(path.c_str(), kSize * panels, kSize, 4, out.data());
  if (!st.ok()) {
    printf("%s: %s\n", path.c_str(), st.message());
  }
  return st.ok();
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc < 2) {
    printf("usage: forgedcc_experiment_b16 <folder> [warp|hardware]\n");
    return 1;
  }
  const bool hardware = argc > 2 && strcmp(argv[2], "hardware") == 0;
  if (!gpu::loadLibraries().ok()) {
    return 1;
  }
  gpu::Device dev;
  if (!dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp).ok()) {
    return 1;
  }
  printf("B16 on %s\n", dev.adapter().toString().c_str());
  Renderer r(dev);
  if (!r.init().ok()) {
    return 1;
  }
  const std::string folder = argv[1];
  const bool ok = sheet(r, subject(kChecker, double3(1.0, 1.0, 1.0)), folder + "/b16_checker.png") &&
                  sheet(r, subject(kFace, double3(0.82, 0.9, 1.1)), folder + "/b16_face.png") &&
                  sheet(r, sideLit(subject(kFace, double3(0.82, 0.9, 1.1))), folder + "/b16_side.png", true);
  return ok ? 0 : 1;
}
