#include "forgedcc/render/gather/cells.h"

#include "forgedcc/render/gather/chunks.h"

#include <algorithm>
#include <atomic>

namespace forgedcc::render::gather {

using litestl::util::Vector;

namespace {

/* A cell's number holds its level and side above three places of 17 bits. */
constexpr int kPlaceBits = 17, kSideBits = 3, kLevelZero = 512;

int levelOf(uint64_t cell)
{
  return int(cell >> (3 * kPlaceBits + kSideBits)) - kLevelZero;
}

} // namespace

/* The size of a pixel in the world at a hit, times cellPixels, as a power of two. */
int HitGroups::levelAt(const double3 &position) const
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

/* A place wraps every 131072 cells; hits that far apart and in one cell are told apart by the test for walls, unless
 * nothing at all is between them. */
uint64_t HitGroups::cellOf(const Hit &hit) const
{
  const double3 p = wide(hit.position), n = normalAt(scene_, hit);
  const int level = levelAt(p);
  int axis = 0;
  for (int k = 1; k < 3; k++) {
    axis = std::fabs(n[k]) > std::fabs(n[axis]) ? k : axis;
  }
  uint64_t cell = uint64_t(level + kLevelZero) << kSideBits | uint64_t(axis * 2 + (n[axis] < 0.0 ? 1 : 0));
  for (int k = 0; k < 3; k++) {
    const int64_t place = int64_t(std::floor(std::ldexp(p[k], -level)));
    cell = cell << kPlaceBits | (uint64_t(place) & ((1u << kPlaceBits) - 1));
  }
  return cell;
}

/* By a bucket of the cell's number, then sorted in each bucket. The buckets, and the pieces that are counted and
 * moved, don't depend on the threads. */
void HitGroups::sort(GatherCounts *counts)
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
  counts->hits = int64_t(order_.size());
  counts->cells = int64_t(cells_.size());
}

void HitGroups::divide(GatherCounts *counts)
{
  const int cells = int(cells_.size());
  Vector<Vector<Run>> found;
  found.resize(size_t(cells));
  std::atomic<int64_t> rays{0};
  inChunks(cells, 4, s_.threads, [&](int first, int last) {
    int64_t sent = 0;
    for (int c = first; c < last; c++) {
      divide(cells_[c], &found[c], &sent);
    }
    rays += sent;
  });
  groups_.clear();
  for (const Vector<Run> &g : found) {
    counts->mostGroups = (std::max)(counts->mostGroups, int64_t(g.size()));
    for (const Run &group : g) {
      groups_.append(group);
    }
  }
  counts->wallRays = rays;
  counts->groups = int64_t(groups_.size());
}

/* A hit joins the first group whose first hit it sees, else it starts one. The ray runs above both, at a share of the
 * cell's size. In a cell with no triangle at that height, every hit sees every other without a ray. */
void HitGroups::divide(const Run &cell, Vector<Run> *groups, int64_t *sent)
{
  Placed *placed = order_.data() + cell.first;
  const double size = std::ldexp(1.0, levelOf(placed[0].cell));
  const double height = size * s_.wallHeight, reach = size * s_.coveredBelow;
  Vector<double3> places;
  places.resize(size_t(cell.count));
  Bounds3d box;
  for (int i = 0; i < cell.count; i++) {
    const Hit &hit = hits_[placed[i].hit];
    const double3 p = wide(hit.position), n = normalAt(scene_, hit);
    places[i] = p + n * height;
    box.add(places[i]);
    if (reach > 0.0) {
      box.add(p + n * (height / 16.0));
      box.add(p + n * reach);
    }
  }
  if (cell.count == 1 || scene_.empty(box)) {
    groups->append(cell);
    return;
  }
  struct First {
    double3 place;
    bool covered;
  };
  Vector<First> firsts;
  Vector<int> groupOf;
  groupOf.resize(size_t(cell.count));
  for (int i = 0; i < cell.count; i++) {
    double3 p = places[i];
    bool covered = false;
    if (reach > 0.0) {
      const Hit &hit = hits_[placed[i].hit];
      const double3 n = normalAt(scene_, hit), from = wide(hit.position) + n * scene_.offset();
      ++*sent;
      const SurfaceHit above = scene_.closest(from, n, reach);
      covered = above.triangle >= 0;
      p = covered ? from + n * (std::fmin)(height, 0.5 * above.t) : p;
    }
    int g = 0;
    for (; g < int(firsts.size()); g++) {
      if (firsts[g].covered != covered) {
        continue;
      }
      ++*sent;
      if (!scene_.blocked(p, firsts[g].place - p)) {
        break;
      }
    }
    if (g == int(firsts.size())) {
      firsts.append({p, covered});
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

} // namespace forgedcc::render::gather
