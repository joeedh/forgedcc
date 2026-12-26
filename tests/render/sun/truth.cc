#include "truth.h"

#include "forgedcc/render/view.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>

using namespace forgedcc;
using namespace forgedcc::render;

namespace sun_experiment {

namespace {

double3 unit(const double3 &v)
{
  return v / std::sqrt(v.dot(v));
}

double3 toward(const float3 &direction)
{
  return unit(double3(-direction[0], -direction[1], -direction[2]));
}

/* Whether the sun reaches the exact ground, by steps. */
bool reachesExact(const TileOptions &o, double x, double y, const double3 &to)
{
  const double z = groundHeight(o, x, y) + 1e-4;
  double t = 0.02;
  while (z + t * to[2] < 18.0) {
    if (groundHeight(o, x + t * to[0], y + t * to[1]) > z + t * to[2]) {
      return false;
    }
    t += t < 1.0 ? 0.02 : (t < 25.0 ? 0.1 : 0.4);
  }
  return true;
}

double srgb(double v)
{
  v = v < 0 ? 0 : (v > 1 ? 1 : v);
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
  const coredcc::Status s = tree_.build(world, meshes_, 8);
  if (!s.ok()) {
    printf("the rays' tree: %s\n", s.message());
  }
  picture_.build(world.lights.environment);
  scene_ = std::make_unique<gather::Scene>(world, meshes_, tree_, picture_);
}

bool Rays::reaches(const double3 &point, const double3 &flat, const float3 &direction, int *by) const
{
  const double3 to = toward(direction);
  if (flat.dot(to) <= 0.0) {
    return false;
  }
  const gather::SurfaceHit h = scene_->closest(point - scene_->centre() + flat * scene_->offset(), to);
  if (by != nullptr) {
    *by = h.triangle >= 0 ? int(scene_->object(h.triangle)) : -1;
  }
  return h.triangle < 0;
}

void Rays::see(const TileOptions &o, int width, int height, bool exact, Seen *out) const
{
  const size_t n = size_t(width) * size_t(height);
  out->width = width;
  out->height = height;
  out->hit.assign(n, 0);
  out->point.assign(n, double3(0, 0, 0));
  out->normal = out->flat = out->point;
  out->truth.assign(n, 1.0f);
  out->exact.assign(n, -1.0f);
  out->shadedBy.assign(n, -1);
  const float3 sun = world_.lights.sun.direction;
  eachRow(height, [&](int y) {
    for (int x = 0; x < width; x++) {
      const Ray ray = pixelRay(world_.camera, uint32_t(width), uint32_t(height), x + 0.5, y + 0.5);
      const gather::SurfaceHit h =
          scene_->closestFront(ray.origin - scene_->centre(), ray.direction, world_.camera.nearClip, world_.camera.farClip);
      if (h.triangle < 0) {
        continue;
      }
      const size_t i = size_t(y) * size_t(width) + size_t(x);
      out->hit[i] = 1;
      out->point[i] = ray.origin + ray.direction * h.t;
      out->normal[i] = scene_->smoothNormal(h);
      out->flat[i] = scene_->normal(h.triangle);
      out->truth[i] = reaches(out->point[i], out->flat[i], sun, &out->shadedBy[i]) ? 1.0f : 0.0f;
      if (exact && x % 2 == 0 && y % 2 == 0) {
        out->exact[i] = reachesExact(o, out->point[i][0], out->point[i][1], toward(sun)) ? 1.0f : 0.0f;
      }
    }
  });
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
               const Image &sky, std::vector<char> *darkOnes)
{
  Errors e;
  if (darkOnes != nullptr) {
    darkOnes->assign(visible.size(), 0);
  }
  int leaks = 0, seenWrong = 0;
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
      if (!edge && visible[i] < truth[i] - 0.05f) {
        e.darkPixels++;
        if (darkOnes != nullptr) {
          (*darkOnes)[i] = 1;
        }
      }
      leaks += !edge && visible[i] > truth[i] + 0.05f ? 1 : 0;
      double most = 0;
      for (size_t k = 0; k < 3; k++) {
        const double s = sky[i * 3 + k], l = open[i * 3 + k] - s;
        most = std::max(most, std::fabs(srgb(s + l * visible[i]) - srgb(s + l * truth[i])));
      }
      seenWrong += most > 5.0 ? 1 : 0;
    }
  }
  const double n = std::max(1, e.pixels) / 100.0;
  e.dark = e.darkPixels / n;
  e.leak = leaks / n;
  e.mean = sum / n;
  e.visible = seenWrong / n;
  return e;
}

Why whyDark(const Rays &rays, const ShadowView &map, const gpu::Readback &drawn, uint32_t size, double slopeBias,
            const double3 &origin, const double3 &point, const double3 &flat)
{
  const Mat4d &m = map.viewProjection;
  double3 axis[3];
  double scale[3];
  for (int r = 0; r < 3; r++) {
    axis[r] = double3(m.at(r, 0), m.at(r, 1), m.at(r, 2));
    scale[r] = std::sqrt(axis[r].dot(axis[r]));
    axis[r] = axis[r] / scale[r];
  }
  const double tx = 2.0 / (scale[0] * size), ty = 2.0 / (scale[1] * size);
  /* How much a plane rises towards the sun in one texel, the steeper way: what the rasterizer's slope is. */
  const auto rise = [&](const double3 &n) {
    const double nz = std::max(1e-9, std::fabs(n.dot(axis[2])));
    return std::max(std::fabs(n.dot(axis[0])) * tx, std::fabs(n.dot(axis[1])) * ty) / nz;
  };
  const double3 p = m.point(point - origin);
  const double u = (p[0] * 0.5 + 0.5) * size, v = (0.5 - p[1] * 0.5) * size;
  const double3 local = point - rays.scene().centre();
  const double away = 5000.0;
  int count[3] = {0, 0, 0};
  for (int j = -1; j <= 2; j++) {
    for (int i = -1; i <= 2; i++) {
      const double cu = std::floor(u - 0.5) + 0.5 + i, cv = std::floor(v - 0.5) + 0.5 + j;
      /* From this place the ray goes down along the sun, through the texel's centre. */
      const double3 from = local + axis[0] * ((cu - u) * tx) - axis[1] * ((cv - v) * ty) + axis[2] * away;
      if (cu < 0 || cv < 0 || cu >= size || cv >= size) {
        continue;
      }
      float depth = 0.0f;
      std::memcpy(&depth, drawn.data.data() + (size_t(cv) * size + size_t(cu)) * 4, 4);
      if (float(p[2]) >= depth) {
        continue;
      }
      const gather::SurfaceHit h = rays.scene().closest(from, axis[2] * -1.0);
      if (h.triangle < 0) {
        continue;
      }
      const double above = away - h.t;
      const double3 n = rays.scene().normal(h.triangle);
      const double3 on = from - axis[2] * h.t;
      if (n.dot(flat) > 1.0 - 1e-9 && std::fabs((on - local).dot(flat)) < 1e-3) {
        count[0]++;
      }
      else if (above - slopeBias * rise(flat) <= 0.0) {
        count[1]++;
      }
      else {
        count[2]++;
      }
    }
  }
  if (count[0] + count[1] + count[2] == 0) {
    return Why::Unknown;
  }
  return count[2] >= count[1] && count[2] >= count[0] ? Why::Relief : (count[1] >= count[0] ? Why::OthersBias : Why::OwnPlane);
}

double Lookup::at(const double3 &point, const double3 &normal) const
{
  const double3 rel = point - origin_;
  const uint32_t maps = std::max(1u, view_.maps), columns = maps > 1 ? 2 : 1;
  double3 p;
  uint32_t which = 0;
  for (uint32_t i = 0; i < maps; i++) {
    double away = 0.0;
    if (view_.maps > 0) {
      away = view_.normalOffset * (std::fabs(normal.dot(view_.across)) * view_.texels[i][0] +
                                   std::fabs(normal.dot(view_.up)) * view_.texels[i][1]);
    }
    p = (view_.maps > 0 ? view_.matrices[i] : view_.viewProjection).point(rel + normal * away);
    which = i;
    const double in = 1.0 - 6.0 / size_;
    if (std::fabs(p[0]) < in && std::fabs(p[1]) < in && p[2] >= 0.0) {
      break;
    }
  }
  const double u = (p[0] * 0.5 + 0.5) * size_ - 0.5, v = (0.5 - p[1] * 0.5) * size_ - 0.5;
  const auto lit = [&](int x, int y) {
    x = std::clamp(x + int(which % 2) * int(size_), 0, int(size_ * columns) - 1);
    y = std::clamp(y + int(which / 2) * int(size_), 0, int(map_.height) - 1);
    float d = 0.0f;
    std::memcpy(&d, map_.data.data() + (size_t(y) * map_.width + size_t(x)) * 4, 4);
    return float(p[2]) >= d ? 1.0 : 0.0;
  };
  const int x0 = int(std::floor(u)), y0 = int(std::floor(v));
  const double fx = u - x0, fy = v - y0;
  double sum = 0.0;
  for (int j = -1; j <= 1; j++) {
    for (int i = -1; i <= 1; i++) {
      sum += (1 - fy) * ((1 - fx) * lit(x0 + i, y0 + j) + fx * lit(x0 + i + 1, y0 + j)) +
             fy * ((1 - fx) * lit(x0 + i, y0 + j + 1) + fx * lit(x0 + i + 1, y0 + j + 1));
    }
  }
  return sum / 9.0;
}

} // namespace sun_experiment
