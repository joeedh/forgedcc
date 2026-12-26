#include "truth.h"

#include "forgedcc/render/view.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <thread>

using namespace forgedcc::render;

namespace sunTests {

namespace {

double srgb(double v)
{
  v = std::clamp(v, 0.0, 1.0);
  return 255.0 * (v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055);
}

} // namespace

void eachRow(int n, const std::function<void(int)> &row)
{
  std::atomic<int> next{0};
  std::vector<std::thread> threads;
  for (int i = 0; i < 8; i++) {
    threads.emplace_back([&] {
      for (int y = next++; y < n; y = next++) {
        row(y);
      }
    });
  }
  for (std::thread &t : threads) {
    t.join();
  }
}

Rays::Rays(const RenderWorld &world) : world_(world), meshes_(world)
{
  const double3 centre = gather::sceneCentre(world);
  coredcc::Status s = tree_.build(world, meshes_, centre, 8);
  if (s.ok()) {
    s = copies_.build(world, meshes_, centre, 8, gather::MeshTrees());
  }
  if (!s.ok()) {
    printf("the rays' tree: %s\n", s.message());
    std::exit(1);
  }
  picture_.build(world.lights.environment);
  scene_ = std::make_unique<gather::Scene>(world, meshes_, tree_, copies_, picture_);
}

bool Rays::reaches(const double3 &point, const double3 &flat, const float3 &direction, int *by) const
{
  double3 to(-direction[0], -direction[1], -direction[2]);
  to.normalize();
  if (flat.dot(to) <= 0.0) {
    return false;
  }
  const gather::SurfaceHit h = scene_->closest(point - scene_->centre() + flat * scene_->offset(), to);
  if (by != nullptr) {
    *by = h.triangle >= 0 ? int(scene_->object(h)) : -1;
  }
  return h.triangle < 0;
}

Seen Rays::see(int width, int height) const
{
  Seen out;
  const size_t n = size_t(width) * size_t(height);
  out.width = width;
  out.height = height;
  out.hit.assign(n, 0);
  out.point.assign(n, double3(0, 0, 0));
  out.flat = out.point;
  out.truth.assign(n, 1.0f);
  out.shadedBy.assign(n, -1);
  eachRow(height, [&](int y) {
    for (int x = 0; x < width; x++) {
      const Ray ray = pixelRay(world_.camera, uint32_t(width), uint32_t(height), x + 0.5, y + 0.5);
      const gather::SurfaceHit h = scene_->closestFront(ray.origin - scene_->centre(), ray.direction,
                                                        world_.camera.nearClip, world_.camera.farClip);
      if (h.triangle < 0) {
        continue;
      }
      const size_t i = size_t(y) * size_t(width) + size_t(x);
      out.hit[i] = 1;
      out.point[i] = ray.origin + ray.direction * h.t;
      out.flat[i] = scene_->normal(h);
      out.truth[i] = reaches(out.point[i], out.flat[i], world_.lights.sun.direction, &out.shadedBy[i]) ? 1.0f : 0.0f;
    }
  });
  return out;
}

std::vector<float> visibilityOf(const Image &shadowed, const Image &open, const Image &sky)
{
  std::vector<float> v(open.size() / 3, -1.0f);
  for (size_t i = 0; i < v.size(); i++) {
    const float sun = open[i * 3 + 1] - sky[i * 3 + 1];
    if (sun > 0.01f) {
      v[i] = (shadowed[i * 3 + 1] - sky[i * 3 + 1]) / sun;
    }
  }
  return v;
}

Errors compare(const std::vector<float> &visible, const std::vector<float> &truth, const Seen &seen, const Image &open,
               const Image &sky)
{
  Errors e;
  int dark = 0, leaks = 0, wrong = 0;
  double sum = 0;
  const int w = seen.width, h = seen.height;
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      const size_t i = size_t(y) * size_t(w) + size_t(x);
      if (!seen.hit[i] || visible[i] < 0.0f || truth[i] < 0.0f) {
        continue;
      }
      e.pixels++;
      sum += std::fabs(double(visible[i]) - truth[i]);
      bool edge = false;
      for (int b = std::max(0, y - 3); b <= std::min(h - 1, y + 3) && !edge; b++) {
        for (int a = std::max(0, x - 3); a <= std::min(w - 1, x + 3); a++) {
          const float t = truth[size_t(b) * size_t(w) + size_t(a)];
          edge = edge || (t >= 0.0f && std::fabs(t - truth[i]) > 0.02f);
        }
      }
      dark += !edge && visible[i] < truth[i] - 0.05f ? 1 : 0;
      leaks += !edge && visible[i] > truth[i] + 0.05f ? 1 : 0;
      double most = 0;
      for (size_t k = 0; k < 3; k++) {
        const double s = sky[i * 3 + k], l = open[i * 3 + k] - s;
        most = std::max(most, std::fabs(srgb(s + l * visible[i]) - srgb(s + l * truth[i])));
      }
      wrong += most > 5.0 ? 1 : 0;
    }
  }
  const double n = std::max(1, e.pixels) / 100.0;
  e.dark = dark / n;
  e.leak = leaks / n;
  e.mean = sum / n;
  e.visible = wrong / n;
  return e;
}

} // namespace sunTests
