#include "gather.h"

#include "chunks.h"
#include "paths.h"

#include "forgedcc/render/view.h"

#include <chrono>

namespace forgedcc::render::gather {

using litestl::math::Vec;
using float4 = Vec<float, 4>;

namespace {

/** Where a first ray ended. */
struct Hit {
  float3 position;
  /** -1 when it left the scene. The normal's side is in `back`. */
  int32_t triangle = -1;
  bool back = false;
};

/** A hit in the cells' order. */
struct Placed {
  uint64_t cell;
  int32_t hit;
};

/** Places next to each other in the order: a cell's hits, or those of them that see each other, a group. */
struct Run {
  int32_t first = 0, count = 0;
};

double seconds()
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

float3 narrow(const double3 &v)
{
  return float3(float(v[0]), float(v[1]), float(v[2]));
}

class Gatherer {
public:
  Gatherer(const Scene &scene, const GatherSettings &settings, uint32_t width, uint32_t height, Gathered *out)
      : scene_(scene), s_(settings), width_(width), height_(height), out_(*out)
  {
  }

  void run()
  {
    const double start = seconds();
    double last = start;
    const auto lap = [&](double *part) {
      const double now = seconds();
      *part = now - last;
      last = now;
    };
    GatherTimes &t = out_.times;
    findPoints();
    lap(&t.camera);
    castFirst();
    lap(&t.first);
    sortHits();
    lap(&t.sort);
    findGroups();
    lap(&t.walls);
    followPaths();
    lap(&t.paths);
    addUp();
    lap(&t.sum);
    blur();
    lap(&t.blur);
    t.total = last - start;
  }

private:
  /* 1. The points. */

  void findPoints()
  {
    out_.width = (width_ + uint32_t(s_.step) - 1) / uint32_t(s_.step);
    out_.height = (height_ + uint32_t(s_.step) - 1) / uint32_t(s_.step);
    const int count = int(out_.width * out_.height);
    out_.points.resize(size_t(count));
    const RenderCamera &camera = scene_.world().camera;
    const double3 ahead = camera.world.direction(double3(0.0, 0.0, -1.0));
    std::atomic<int64_t> seen{0};
    inChunks(count, 64, s_.threads, [&](int first, int last) {
      int found = 0;
      for (int i = first; i < last; i++) {
        const double x = (i % int(out_.width)) * s_.step + s_.step / 2 + 0.5;
        const double y = (i / int(out_.width)) * s_.step + s_.step / 2 + 0.5;
        const Ray ray = pixelRay(camera, width_, height_, x, y);
        const double3 origin = ray.origin - scene_.centre();
        const double along = ray.direction.dot(ahead);
        const SurfaceHit hit =
            scene_.closestFront(origin, ray.direction, camera.nearClip / along, camera.farClip / along);
        GatherPoint p;
        p.triangle = hit.triangle;
        if (hit.triangle >= 0) {
          found++;
          p.position = origin + ray.direction * hit.t;
          p.flat = narrow(scene_.normal(hit.triangle));
          p.normal = narrow(scene_.smoothNormal(hit));
          p.depth = float(hit.t * along);
        }
        out_.points[i] = p;
      }
      seen += found;
    });
    out_.counts.cameraRays = count;
    out_.counts.points = seen;
  }

  /* 2. Their rays. */

  void castFirst()
  {
    const int count = int(out_.points.size());
    hits_.resize(size_t(count) * size_t(s_.rays));
    out_.raw.resize(size_t(count));
    const int aimed = scene_.glowing.size() > 0 ? s_.aimed : 0;
    std::atomic<int64_t> rays{0};
    inChunks(count, 16, s_.threads, [&](int first, int last) {
      int64_t sent = 0;
      for (int i = first; i < last; i++) {
        const GatherPoint &point = out_.points[i];
        if (point.triangle < 0) {
          for (int k = 0; k < s_.rays; k++) {
            hits_[i * s_.rays + k] = Hit();
          }
          out_.raw[i] = float4(0.0f);
          continue;
        }
        sent += s_.rays;
        out_.raw[i] = castPoint(i, point, aimed, &sent);
      }
      rays += sent;
    });
    out_.counts.firstRays = rays;
  }

  /* The sky and the glowing surfaces that the point's rays meet; the rest is added by addUp(). */
  float4 castPoint(int i, const GatherPoint &point, int aimed, int64_t *sent)
  {
    Random random{uint64_t(i)};
    const double shiftX = random.next(), shiftY = random.next();
    const double3 n = wide(point.normal), flat = wide(point.flat);
    const double3 p = point.position + flat * scene_.offset();
    double3 light(0.0, 0.0, 0.0);
    int left = 0;
    for (int k = 0; k < s_.rays; k++) {
      double x, y;
      evenPoint(k, shiftX, shiftY, &x, &y);
      double3 dir = aroundNormal(n, x, y);
      /* A smoothed normal's hemisphere reaches below the triangle: such a ray is turned back up. */
      const double below = dir.dot(flat);
      if (below < 0.0) {
        dir = dir - flat * (2.0 * below);
      }
      const SurfaceHit found = scene_.closest(p, dir);
      Hit &hit = hits_[i * s_.rays + k];
      hit = Hit();
      if (found.triangle < 0) {
        left++;
        light += wide(scene_.sky) * (kPi / s_.rays);
        continue;
      }
      hit.position = narrow(p + dir * found.t);
      hit.triangle = found.triangle;
      hit.back = found.back;
      const Surface &s = scene_.surface(found.triangle);
      if (s.glow > 0.0f && !found.back) {
        const double here = s_.rays * std::fmax(dir.dot(n), 0.0) / kPi;
        const double there = aimed == 0 ? 0.0 :
                                          aimed * aimedChance(scene_, double(s.glow), found.t * found.t,
                                                              -dir.dot(scene_.normal(found.triangle)));
        light += wide(s.glows) * (kPi / s_.rays * (here > 0.0 ? here / (here + there) : 0.0));
      }
    }
    for (int k = 0; k < aimed; k++) {
      Aim aim;
      const double pick = (k + random.next()) / aimed, x = random.next(), y = random.next();
      if (!aimAtGlow(scene_, p, n, pick, x, y, &aim) || aim.to.dot(flat) <= 0.0) {
        continue;
      }
      ++*sent;
      if (!scene_.blocked(p, aim.to)) {
        light += wide(aim.radiance) * (aim.cosHere / (aimed * aim.chance + s_.rays * aim.cosHere / kPi));
      }
    }
    return float4(float(light[0]), float(light[1]), float(light[2]), float(left) / float(s_.rays));
  }

  /* 3. The cells. */

  /* The size of a pixel in the world at a hit, times cellPixels, as a power of two. */
  int cellLevel(const double3 &position) const
  {
    const RenderCamera &camera = scene_.world().camera;
    double pixel;
    if (camera.projection == Projection::Orthographic) {
      pixel = camera.orthoHeight / height_;
    }
    else {
      const double3 eye = camera.world.point(double3(0.0, 0.0, 0.0)) - scene_.centre();
      const double distance = std::fmax((position - eye).length(), camera.nearClip);
      pixel = 2.0 * std::tan(0.5 * camera.fovY) * distance / height_;
    }
    return int(std::ceil(std::log2(pixel * s_.cellPixels)));
  }

  /* Level, main direction and place in one number. A place wraps every 131072 cells; hits that far apart and in one
   * cell are told apart by the test for walls, unless nothing at all is between them. */
  uint64_t cellOf(const Hit &hit) const
  {
    const double3 p = wide(hit.position);
    const int level = cellLevel(p);
    const double3 n = normalAt(hit);
    int axis = 0;
    for (int k = 1; k < 3; k++) {
      axis = std::fabs(n[k]) > std::fabs(n[axis]) ? k : axis;
    }
    uint64_t key = uint64_t(level + 512) << 3 | uint64_t(axis * 2 + (n[axis] < 0.0 ? 1 : 0));
    for (int k = 0; k < 3; k++) {
      key = key << 17 | (uint64_t(int64_t(std::floor(std::ldexp(p[k], -level)))) & 0x1FFFF);
    }
    return key;
  }
  double3 normalAt(const Hit &hit) const
  {
    const double3 n = scene_.normal(hit.triangle);
    return hit.back ? n * -1.0 : n;
  }

  /* By a bucket of the cell's number, then sorted in each bucket. The buckets, and the pieces that are counted and
   * moved, don't depend on the threads. */
  void sortHits()
  {
    constexpr int kBuckets = 256, kPiece = 1 << 14;
    const int count = int(hits_.size()), pieces = (count + kPiece - 1) / kPiece;
    Vector<uint64_t> cellOfHit;
    cellOfHit.resize(size_t(count));
    /* By piece and bucket: how many, then where they go. */
    Vector<int32_t> places;
    places.resize(size_t(pieces) * kBuckets);
    const auto bucketOf = [](uint64_t cell) { return int(mixed(cell) >> 56); };
    inChunks(pieces, 1, s_.threads, [&](int piece, int) {
      int32_t *mine = places.data() + piece * kBuckets;
      std::fill(mine, mine + kBuckets, 0);
      for (int i = piece * kPiece; i < (std::min)(count, (piece + 1) * kPiece); i++) {
        if (hits_[i].triangle >= 0) {
          cellOfHit[i] = cellOf(hits_[i]);
          mine[bucketOf(cellOfHit[i])]++;
        }
      }
    });
    int32_t starts[kBuckets + 1] = {0};
    for (int b = 0; b < kBuckets; b++) {
      int32_t at = starts[b];
      for (int piece = 0; piece < pieces; piece++) {
        const int32_t here = places[piece * kBuckets + b];
        places[piece * kBuckets + b] = at;
        at += here;
      }
      starts[b + 1] = at;
    }
    order_.resize(size_t(starts[kBuckets]));
    inChunks(pieces, 1, s_.threads, [&](int piece, int) {
      int32_t *mine = places.data() + piece * kBuckets;
      for (int i = piece * kPiece; i < (std::min)(count, (piece + 1) * kPiece); i++) {
        if (hits_[i].triangle >= 0) {
          order_[mine[bucketOf(cellOfHit[i])]++] = {cellOfHit[i], i};
        }
      }
    });
    Vector<Vector<Run>> found;
    found.resize(kBuckets);
    inChunks(kBuckets, 1, s_.threads, [&](int b, int) {
      std::sort(order_.data() + starts[b], order_.data() + starts[b + 1], [](const Placed &x, const Placed &y) {
        return x.cell != y.cell ? x.cell < y.cell : x.hit < y.hit;
      });
      for (int i = starts[b]; i < starts[b + 1]; i++) {
        if (i == starts[b] || order_[i].cell != order_[i - 1].cell) {
          found[b].append({i, 0});
        }
        found[b].last().count++;
      }
    });
    cells_.clear();
    for (const Vector<Run> &bucket : found) {
      for (const Run &cell : bucket) {
        cells_.append(cell);
      }
    }
    out_.counts.hits = int64_t(order_.size());
    out_.counts.cells = int64_t(cells_.size());
  }

  /* The walls: a hit joins the first group whose first hit it sees, else it starts one. The ray runs a 16th of the
   * cell above both. In a cell whose box holds no triangle at that height, every hit sees every other without a ray. */
  void findGroups()
  {
    const int cells = int(cells_.size());
    Vector<Vector<Run>> found;
    found.resize(size_t(cells));
    std::atomic<int64_t> rays{0};
    inChunks(cells, 4, s_.threads, [&](int first, int last) {
      int64_t sent = 0;
      for (int c = first; c < last; c++) {
        groupsOf(cells_[c], &found[c], &sent);
      }
      rays += sent;
    });
    groups_.clear();
    for (const Vector<Run> &g : found) {
      out_.counts.mostGroups = (std::max)(out_.counts.mostGroups, int64_t(g.size()));
      for (const Run &group : g) {
        groups_.append(group);
      }
    }
    out_.counts.wallRays = rays;
    out_.counts.groups = int64_t(groups_.size());
  }

  double3 above(const Hit &hit, double height) const
  {
    return wide(hit.position) + normalAt(hit) * height;
  }

  void groupsOf(const Run &cell, Vector<Run> *groups, int64_t *sent)
  {
    Placed *placed = order_.data() + cell.first;
    const int level = int(placed[0].cell >> 54) - 512;
    const double height = std::ldexp(1.0, level - 4);
    Vector<double3> places;
    places.resize(size_t(cell.count));
    Bounds3d box;
    for (int i = 0; i < cell.count; i++) {
      places[i] = above(hits_[placed[i].hit], height);
      box.add(places[i]);
    }
    if (cell.count == 1 || scene_.empty(box)) {
      groups->append(cell);
      return;
    }
    Vector<double3> firsts;
    Vector<int> groupOf;
    groupOf.resize(size_t(cell.count));
    for (int i = 0; i < cell.count; i++) {
      const double3 &p = places[i];
      int g = 0;
      for (; g < int(firsts.size()); g++) {
        ++*sent;
        if (!scene_.blocked(p, firsts[g] - p)) {
          break;
        }
      }
      if (g == int(firsts.size())) {
        firsts.append(p);
        groups->append({0, 0});
      }
      groupOf[i] = g;
      (*groups)[g].count++;
    }
    int at = cell.first;
    for (Run &g : *groups) {
      g.first = at;
      at += g.count;
      g.count = 0;
    }
    if (groups->size() == 1) {
      (*groups)[0].count = cell.count;
      return;
    }
    Vector<Placed> old;
    old.resize(size_t(cell.count));
    for (int i = 0; i < cell.count; i++) {
      old[i] = placed[i];
    }
    for (int i = 0; i < cell.count; i++) {
      Run &g = (*groups)[groupOf[i]];
      order_[g.first + g.count++] = old[i];
    }
  }

  /* 4. The paths. */

  void followPaths()
  {
    const int groups = int(groups_.size());
    groupLight_.resize(size_t(groups));
    std::atomic<int64_t> rays{0}, paths{0};
    inChunks(groups, 2, s_.threads, [&](int first, int last) {
      int64_t sent = 0, followed = 0;
      for (int g = first; g < last; g++) {
        const Run &group = groups_[g];
        const int count = (std::min)(group.count, s_.pathsPerCell);
        followed += count;
        /* The first hit's number, not the group's: it stays when other cells change. */
        Random shift(uint64_t(order_[group.first].hit) << 32);
        const double shiftX = shift.next(), shiftY = shift.next();
        double3 sum(0.0, 0.0, 0.0);
        for (int k = 0; k < count; k++) {
          const int id = order_[group.first + int(int64_t(k) * group.count / count)].hit;
          const Hit &hit = hits_[id];
          const double3 n = normalAt(hit);
          Random random(uint64_t(id) << 20 | 1);
          double x, y;
          evenPoint(k, shiftX, shiftY, &x, &y);
          sum += pathLight(scene_, s_, true, wide(hit.position) + n * scene_.offset(), n, x, y, random, &sent);
        }
        groupLight_[g] = narrow(sum * (1.0 / count));
      }
      rays += sent;
      paths += followed;
    });
    out_.counts.pathRays = rays;
    out_.counts.paths = paths;
  }

  /* What each point's hits reflect. */
  void addUp()
  {
    Vector<int32_t> groupOfHit;
    groupOfHit.resize(hits_.size());
    inChunks(int(groups_.size()), 64, s_.threads, [&](int first, int last) {
      for (int g = first; g < last; g++) {
        for (int i = 0; i < groups_[g].count; i++) {
          groupOfHit[order_[groups_[g].first + i].hit] = g;
        }
      }
    });
    inChunks(int(out_.points.size()), 256, s_.threads, [&](int first, int last) {
      for (int i = first; i < last; i++) {
        float3 sum(0.0f, 0.0f, 0.0f);
        for (int k = i * s_.rays; k < (i + 1) * s_.rays; k++) {
          if (hits_[k].triangle >= 0) {
            sum += scene_.surface(hits_[k].triangle).reflects * groupLight_[groupOfHit[k]];
          }
        }
        for (int c = 0; c < 3; c++) {
          out_.raw[i][c] += sum[c] / float(s_.rays);
        }
      }
    });
  }

  /* 5. The blur. */

  bool joined(const GatherPoint &a, const GatherPoint &b) const
  {
    if (b.triangle < 0 || a.normal.dot(b.normal) < 0.9f) {
      return false;
    }
    const double3 between = b.position - a.position;
    return std::fabs(between.dot(wide(a.normal))) <= 0.1 * between.length();
  }

  void blurOnce(const Vector<float4> &from, int stride, Vector<float4> *to)
  {
    const int w = int(out_.width), h = int(out_.height);
    to->resize(from.size());
    inChunks(h, 4, s_.threads, [&](int first, int last) {
      for (int i = first * w; i < last * w; i++) {
        const GatherPoint &centre = out_.points[i];
        float4 sum = from[i];
        if (centre.triangle < 0) {
          (*to)[i] = sum;
          continue;
        }
        float weight = 1.0f;
        const int place = stride == 1 ? i % w : i / w, size = stride == 1 ? w : h;
        for (int side = -1; side <= 1; side += 2) {
          for (int k = 1; k <= s_.blur; k++) {
            const int j = i + side * k * stride;
            if (place + side * k < 0 || place + side * k >= size || !joined(centre, out_.points[j])) {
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

  void blur()
  {
    Vector<float4> rows;
    blurOnce(out_.raw, 1, &rows);
    blurOnce(rows, int(out_.width), &out_.light);
  }

  const Scene &scene_;
  const GatherSettings &s_;
  uint32_t width_, height_;
  Gathered &out_;
  Vector<Hit> hits_;
  Vector<Placed> order_;
  Vector<Run> cells_;
  Vector<Run> groups_;
  Vector<float3> groupLight_;
};

} // namespace

GatherSettings GatherSettings::draft1()
{
  GatherSettings s;
  s.step = 2;
  s.rays = 16;
  s.blur = 4;
  s.maxBounces = 4;
  s.endedByChance = false;
  return s;
}

void gather(const Scene &scene, const GatherSettings &settings, uint32_t width, uint32_t height, Gathered *out)
{
  *out = Gathered();
  Gatherer(scene, settings, width, height, out).run();
}

uint64_t Gathered::hash() const
{
  uint64_t h = 0xCBF29CE484222325ull;
  const auto add = [&](const void *data, size_t size) {
    for (size_t i = 0; i < size; i++) {
      h = (h ^ static_cast<const uint8_t *>(data)[i]) * 0x100000001B3ull;
    }
  };
  for (int i = 0; i < int(points.size()); i++) {
    float v[8];
    for (int k = 0; k < 4; k++) {
      v[k] = light[i][k];
    }
    for (int k = 0; k < 3; k++) {
      v[4 + k] = points[i].normal[k];
    }
    v[7] = points[i].depth;
    add(v, sizeof(v));
  }
  return h;
}

} // namespace forgedcc::render::gather
