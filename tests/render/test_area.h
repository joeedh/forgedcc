#pragma once

/* Lights with a size and spots on the GPU (test_area.cc and test_area_rules.cc, see
 * docs/renderer/lights.md), run by forgedcc_render_tests. */

#include "forgedcc/render/renderer.h"
#include "scene.h"

namespace rtest {

/** The cases, for the usage line. */
constexpr const char *kAreaCases = "area_light|area_small|area_sides|area_switch|area_odd|area_version|spot_edge";

/** Runs case @p which; false if it isn't one of these. */
bool runAreaCase(const char *which, forgedcc::render::Renderer &r);

/* What the two files share. */
namespace area {

using forgedcc::render::FrameOutputs;
using forgedcc::render::LightShape;
using forgedcc::render::PointLight;
using forgedcc::render::Renderer;

/** A floor's material: black dielectric, white dielectric or white metal. Subtracting the black floor's picture from
 * the white dielectric's leaves the diffuse light. */
enum Finish { Black, White, Metal };

double3 unit(const double3 &v);
float3 narrow(const double3 &v);
RenderObject finished(uint32_t id, uint64_t mesh, const Mat4d &world, Finish finish, float roughness);
/** A world with the camera at @p eye looking at @p target, and no light at all. */
RenderWorld dark(const double3 &eye, const double3 &target, double fovY);
/** A panel at @p at that shines towards @p target, with half sides @p x and @p y; its x is level. */
PointLight panel(LightShape shape, const double3 &at, const double3 &target, double x, double y, float radiance);
PointLight sphere(const double3 &at, double radius, float radiance);
/** Draws @p w with its radiance read back; with FORGEDCC_TEST_OUT and a @p label, writes the picture too. */
bool draw(Renderer &r, const RenderWorld &w, uint32_t size, FrameOutputs *out, const char *label = nullptr);
/** Returns the point on the plane z = 0 that is seen at image position (@p x, @p y), given in pixels. */
double3 onFloor(const RenderWorld &w, uint32_t size, double x, double y);

void testSwitch(Renderer &r);
void testOdd(Renderer &r);
void testVersion(Renderer &r);
void testSpotEdge(Renderer &r);

} // namespace area

} // namespace rtest
