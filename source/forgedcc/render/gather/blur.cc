#include "forgedcc/render/gather/blur.h"

#include "forgedcc/render/gather/chunks.h"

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
  const double3 between = b.position - a.position;
  return std::fabs(between.dot(wide(a.normal))) <= 0.1 * between.length();
}

/* For each point, whether it and the next one along the row (stride 1) or the column see each other. */
void findLinks(const Scene &scene, const GatherSettings &settings, int stride, Gathered *out, Vector<uint8_t> *links)
{
  const int w = int(out->width), h = int(out->height);
  links->resize(out->points.size());
  std::atomic<int64_t> rays{0};
  inChunks(h, 4, settings.threads, [&](int first, int last) {
    int64_t sent = 0;
    for (int i = first * w; i < last * w; i++) {
      const bool inside = stride == 1 ? i % w + 1 < w : i / w + 1 < h;
      bool link = inside && out->points[i].triangle >= 0 && out->points[i + stride].triangle >= 0;
      if (link) {
        const GatherPoint &a = out->points[i], &b = out->points[i + stride];
        const double height = 0.25 * (b.position - a.position).length();
        const double3 from = a.position + wide(a.flat) * height, to = b.position + wide(b.flat) * height;
        sent++;
        link = !scene.blocked(from, to - from);
      }
      (*links)[i] = link ? 1 : 0;
    }
    rays += sent;
  });
  out->counts.blurRays += rays;
}

void blurOnce(const Scene &scene, const GatherSettings &settings, const Vector<float4> &from, int stride, Gathered *out,
              Vector<float4> *to)
{
  Vector<uint8_t> links;
  if (settings.blurSees) {
    findLinks(scene, settings, stride, out, &links);
  }
  const int w = int(out->width), h = int(out->height);
  to->resize(from.size());
  inChunks(h, 4, settings.threads, [&](int first, int last) {
    for (int i = first * w; i < last * w; i++) {
      const GatherPoint &centre = out->points[i];
      float4 sum = from[i];
      if (centre.triangle < 0) {
        (*to)[i] = sum;
        continue;
      }
      float weight = 1.0f;
      const int place = stride == 1 ? i % w : i / w, size = stride == 1 ? w : h;
      for (int side = -1; side <= 1; side += 2) {
        for (int k = 1; k <= settings.blur; k++) {
          const int j = i + side * k * stride;
          if (place + side * k < 0 || place + side * k >= size || !joined(centre, out->points[j]) ||
              (settings.blurSees && links[side > 0 ? j - stride : j] == 0)) {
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
  Vector<float4> rows;
  blurOnce(scene, settings, out->raw, 1, out, &rows);
  blurOnce(scene, settings, rows, int(out->width), out, &out->light);
}

} // namespace forgedcc::render::gather
