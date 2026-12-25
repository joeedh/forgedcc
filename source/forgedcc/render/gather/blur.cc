#include "forgedcc/render/gather/blur.h"

#include "forgedcc/render/gather/chunks.h"

#include <algorithm>
#include <atomic>

namespace forgedcc::render::gather {

using litestl::util::Vector;
using float4 = litestl::math::Vec<float, 4>;

namespace {

/* Whether two points lie on one smooth surface. */
bool joined(const GatherPoint &a, const GatherPoint &b)
{
  if (b.triangle < 0 || a.normal.dot(b.normal) < 0.9f) {
    return false;
  }
  /* In the plane of `a`, by its smooth normal or by its triangle's: on a round object of few sides they lie apart. */
  const double3 between = b.position - a.position;
  const double away = (std::min)(std::fabs(between.dot(wide(a.normal))), std::fabs(between.dot(wide(a.flat))));
  return away <= 0.1 * between.length();
}

/* Whether nothing is between two points of one surface. The ray runs above it, at a quarter of their distance. */
bool sees(const Scene &scene, const GatherPoint &a, const GatherPoint &b)
{
  const double height = 0.25 * (b.position - a.position).length();
  const double3 from = a.position + wide(a.flat) * height, to = b.position + wide(b.flat) * height;
  return !scene.blocked(from, to - from);
}

void findLinks(const Scene &scene, const GatherSettings &settings, Gathered *out)
{
  const int w = int(out->width), h = int(out->height);
  out->links.resize(out->points.size());
  std::atomic<int64_t> rays{0};
  inChunks(h, 4, settings.threads, [&](int first, int last) {
    int64_t sent = 0;
    for (int i = first * w; i < last * w; i++) {
      const GatherPoint &here = out->points[i];
      uint8_t links = 0;
      const auto look = [&](bool inside, int next, uint8_t link) {
        if (inside && here.triangle >= 0 && joined(here, out->points[next])) {
          sent++;
          links |= sees(scene, here, out->points[next]) ? link : 0;
        }
      };
      look(i % w + 1 < w, i + 1, kLinkRight);
      look(i / w + 1 < h, i + w, kLinkDown);
      out->links[i] = links;
    }
    rays += sent;
  });
  out->counts.blurRays = rays;
}

/* Along rows (stride 1) or columns. It takes in a point only if each step from the centre to it is linked. */
void blurOnce(const GatherSettings &settings, const Gathered &g, const Vector<float4> &from, int stride,
              Vector<float4> *to)
{
  const int w = int(g.width), h = int(g.height), size = stride == 1 ? w : h;
  const uint8_t link = stride == 1 ? kLinkRight : kLinkDown;
  to->resize(from.size());
  inChunks(h, 4, settings.threads, [&](int first, int last) {
    for (int i = first * w; i < last * w; i++) {
      const int place = stride == 1 ? i % w : i / w;
      float4 sum = from[i];
      float weight = 1.0f;
      for (int side = -1; side <= 1; side += 2) {
        for (int k = 1; k <= settings.blur && place + side * k >= 0 && place + side * k < size; k++) {
          const int j = i + side * k * stride;
          if ((g.links[side > 0 ? j - stride : j] & link) == 0 || !joined(g.points[i], g.points[j])) {
            break;
          }
          sum += from[j];
          weight += 1.0f;
        }
      }
      (*to)[i] = sum * (1.0f / weight);
    }
  });
}

} // namespace

void blurLight(const Scene &scene, const GatherSettings &settings, Gathered *out)
{
  findLinks(scene, settings, out);
  Vector<float4> rows;
  blurOnce(settings, *out, out->raw, 1, &rows);
  blurOnce(settings, *out, rows, int(out->width), &out->light);
}

} // namespace forgedcc::render::gather
