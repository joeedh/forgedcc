#pragma once

/** \file
 * The cache of gathered light: which hits share the light that arrives at them. Hits are sorted into cells by place and
 * by the main direction of their normals, and a cell's hits into groups that see each other.
 */

#include "forgedcc/render/gather/points.h"

namespace forgedcc::render::gather {

class HitGroups {
public:
  /** Places next to each other in `order`. */
  struct Run {
    int32_t first = 0, count = 0;
  };
  /** Sorts @p hits, of a picture @p height pixels high. */
  HitGroups(const Scene &scene, const GatherSettings &settings, uint32_t height, const litestl::util::Vector<Hit> &hits)
      : scene_(scene), s_(settings), height_(height), hits_(hits)
  {
  }
  /** Finds the cells. */
  void sort(GatherCounts *counts);
  /** Then the groups in them. */
  void divide(GatherCounts *counts);

  const litestl::util::Vector<Run> &groups() const
  {
    return groups_;
  }
  /** The number of a group's hit, 0 to its count. */
  int hit(const Run &group, int i) const
  {
    return order_[group.first + i].hit;
  }

private:
  struct Placed {
    uint64_t cell;
    int32_t hit;
  };
  int levelAt(const double3 &position) const;
  uint64_t cellOf(const Hit &hit) const;
  void divide(const Run &cell, litestl::util::Vector<Run> *groups, int64_t *sent);

  const Scene &scene_;
  const GatherSettings &s_;
  const uint32_t height_;
  const litestl::util::Vector<Hit> &hits_;
  litestl::util::Vector<Placed> order_;
  litestl::util::Vector<Run> cells_, groups_;
};

} // namespace forgedcc::render::gather
