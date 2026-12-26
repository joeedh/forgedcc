#include "forgedcc/render/gather/points.h"

#include "forgedcc/render/gather/chunks.h"
#include "forgedcc/render/gather/paths.h"
#include "forgedcc/render/view.h"

#include <algorithm>
#include <atomic>

namespace forgedcc::render::gather {

using float4 = litestl::math::Vec<float, 4>;

void findPoints(const Scene &scene, const GatherSettings &settings, uint32_t width, uint32_t height, Gathered *out)
{
  const uint32_t step = uint32_t(settings.step);
  out->width = (width + step - 1) / step;
  out->height = (height + step - 1) / step;
  out->step = settings.step;
  out->centre = scene.centre();
  const int count = int(out->width * out->height), across = int(out->width);
  out->points.resize(size_t(count));
  const RenderCamera &camera = scene.world().camera;
  const double3 ahead = camera.world.direction(double3(0.0, 0.0, -1.0));
  std::atomic<int64_t> seen{0};
  inChunks(count, 64, settings.threads, [&](int first, int last) {
    int found = 0;
    for (int i = first; i < last; i++) {
      /* The last ones stay in the picture when its size isn't a multiple of the step. */
      const double x = (std::min)((i % across) * settings.step + settings.step / 2 + 0.5, width - 0.5);
      const double y = (std::min)((i / across) * settings.step + settings.step / 2 + 0.5, height - 0.5);
      const Ray ray = pixelRay(camera, width, height, x, y);
      const double3 origin = ray.origin - scene.centre();
      const double along = ray.direction.dot(ahead);
      const SurfaceHit hit = scene.closestFront(origin, ray.direction, camera.nearClip / along, camera.farClip / along);
      GatherPoint p;
      p.triangle = hit.triangle;
      p.copy = hit.copy;
      if (hit.triangle >= 0) {
        found++;
        p.position = origin + ray.direction * hit.t;
        p.flat = narrow(scene.normal(hit.triangle, hit.copy));
        p.normal = narrow(scene.smoothNormal(hit));
        p.depth = float(hit.t * along);
      }
      out->points[i] = p;
    }
    seen += found;
  });
  out->counts.cameraRays = count;
  out->counts.points = seen;
}

namespace {

/* One point's rays.
 *
 * The points that the blur joins, 5 x 5 with its default, take turns in one even sequence of directions, so that
 * together they look evenly all round. Each has a `turn`, and any 5 x 5 points have all of the turns. */
class FirstRays {
public:
  FirstRays(const Scene &scene, const GatherSettings &settings, int turn, const GatherPoint &point, Hit *hits)
      : scene_(scene), turn_(turn), n_(wide(point.normal)), flat_(wide(point.flat)),
        p_(point.position + flat_ * scene.offset()), rays_(settings.rays), hits_(hits),
        atGlow_(scene.glowing.size() > 0 ? settings.aimed : 0),
        picture_(settings.aimed > 0 ? scene.aimedPicture() : nullptr),
        atPicture_(picture_ != nullptr ? settings.aimed : 0)
  {
  }

  float4 cast(int64_t *sent)
  {
    for (int k = 0; k < rays_; k++) {
      double x, y;
      evenPoint(turn_ * rays_ + k, 0.0, 0.0, &x, &y);
      double3 dir = aroundNormal(n_, x, y);
      /* A smoothed normal's hemisphere reaches below the triangle: such a ray is turned back up. */
      const double below = dir.dot(flat_);
      if (below < 0.0) {
        dir = dir - flat_ * (2.0 * below);
      }
      hits_[k] = overHemisphere(dir);
    }
    *sent += rays_;
    for (int k = 0; k < atGlow_; k++) {
      GlowAim aim;
      double pick, x, y;
      evenPoint3(turn_ * atGlow_ + k, &pick, &x, &y);
      if (!aimAtGlow(scene_, p_, n_, pick, x, y, &aim) || aim.to.dot(flat_) <= 0.0) {
        continue;
      }
      ++*sent;
      if (!scene_.blocked(p_, aim.to)) {
        light_ += wide(aim.radiance) * (aim.cosHere / (atGlow_ * aim.chance + rays_ * aim.cosHere / kPi));
      }
    }
    for (int k = 0; k < atPicture_; k++) {
      double x, y;
      evenPoint(turn_ * atPicture_ + k, 0.0, 0.0, &x, &y);
      const double3 toward = picture_->pick(x, y);
      const double here = toward.dot(n_);
      if (here <= 0.0 || toward.dot(flat_) <= 0.0) {
        continue;
      }
      ++*sent;
      fromEnvironment(toward, here, scene_.open(p_, toward));
    }
    /* Without light from the environment, the share is that of the rays that left. */
    const double share = couldArrive_ > 0.0 ? arrives_ / couldArrive_ : double(left_) / rays_;
    return float4(float(light_[0]), float(light_[1]), float(light_[2]), float(share));
  }

private:
  Hit overHemisphere(const double3 &dir)
  {
    Hit hit;
    const SurfaceHit found = scene_.closest(p_, dir);
    const double here = std::fmax(dir.dot(n_), 0.0);
    if (picture_ != nullptr) {
      fromEnvironment(dir, here, found.triangle < 0);
    }
    if (found.triangle < 0) {
      left_++;
      if (picture_ == nullptr) {
        light_ += scene_.environment(dir) * (kPi / rays_);
      }
      return hit;
    }
    hit.position = narrow(p_ + dir * found.t);
    hit.triangle = found.triangle;
    hit.back = found.back;
    hit.copy = found.copy;
    const Surface s = scene_.surface(found.triangle, found.copy);
    if (s.glow > 0.0f && !found.back && here > 0.0) {
      const double chance = rays_ * here / kPi;
      const double aimed = atGlow_ == 0 || !scene_.aimedAt(found.copy) ? 0.0 :
                                          atGlow_ * glowChance(scene_, double(s.glow), found.t * found.t,
                                                               -dir.dot(scene_.normal(found.triangle, found.copy)));
      light_ += wide(s.glows) * (kPi / rays_ * (chance / (chance + aimed)));
    }
    return hit;
  }

  /* A picture's light along one direction, found in either way; the share needs what doesn't arrive as well. */
  void fromEnvironment(const double3 &toward, double here, bool arrives)
  {
    if (here <= 0.0) {
      return;
    }
    const double3 radiance = scene_.environment(toward);
    const double weight = here / (atPicture_ * picture_->chance(toward) + rays_ * here / kPi);
    couldArrive_ += meanOf(radiance) * weight;
    if (arrives) {
      arrives_ += meanOf(radiance) * weight;
      light_ += radiance * weight;
    }
  }

  const Scene &scene_;
  const int turn_;
  const double3 n_, flat_, p_;
  const int rays_;
  Hit *hits_;
  const int atGlow_;
  const EnvironmentPoints *picture_;
  const int atPicture_;
  double3 light_{0.0, 0.0, 0.0};
  double arrives_ = 0.0, couldArrive_ = 0.0;
  int left_ = 0;
};

} // namespace

void castFirst(const Scene &scene, const GatherSettings &settings, Gathered *out, litestl::util::Vector<Hit> *hits)
{
  const int count = int(out->points.size()), rays = settings.rays;
  const int across = int(out->width), turns = 2 * settings.blur + 1;
  hits->resize(size_t(count) * size_t(rays));
  out->raw.resize(size_t(count));
  std::atomic<int64_t> all{0};
  inChunks(count, 16, settings.threads, [&](int first, int last) {
    int64_t sent = 0;
    for (int i = first; i < last; i++) {
      Hit *mine = hits->data() + size_t(i) * size_t(rays);
      if (out->points[i].triangle < 0) {
        std::fill(mine, mine + rays, Hit());
        out->raw[i] = float4(0.0f);
        continue;
      }
      const int turn = i % across % turns + i / across % turns * turns;
      out->raw[i] = FirstRays(scene, settings, turn, out->points[i], mine).cast(&sent);
    }
    all += sent;
  });
  out->counts.firstRays = all;
}

} // namespace forgedcc::render::gather
