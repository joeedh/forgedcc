#include "forgedcc/render/cut/blocks.h"

#include "forgedcc/render/cut/key_table.h"

#include <algorithm>

namespace forgedcc::render::cut {

using litestl::util::Vector;

/* Tarjan's algorithm with a stack of its own. A node is an object's use of a point, so the objects stay apart. */
int splitIntoParts(Vector<Wall> *walls)
{
  const uint32_t n = uint32_t(walls->size());
  KeyTable<1> nodes(n);
  Vector<uint32_t> ends, of; /* two nodes per wall that counts, and its place */
  ends.ensure_capacity(size_t(n) * 2);
  for (uint32_t i = 0; i < n; i++) {
    const Wall &w = (*walls)[i];
    if (w.spaces.any()) {
      continue;
    }
    of.append(i);
    ends.append(nodes.add({{uint64_t(uint32_t(w.object)) << 32 | w.a}}));
    ends.append(nodes.add({{uint64_t(uint32_t(w.object)) << 32 | w.b}}));
  }
  const uint32_t count = nodes.size();
  Vector<uint32_t> first, at; /* each node's walls: at[first[v]] to at[first[v + 1]] */
  first.resize(count + 1);
  at.resize(ends.size());
  for (uint32_t e : ends) {
    first.data()[e + 1]++;
  }
  for (uint32_t v = 0; v < count; v++) {
    first.data()[v + 1] += first.data()[v];
  }
  Vector<uint32_t> fill = first;
  for (uint32_t i = 0; i < uint32_t(ends.size()); i++) {
    at.data()[fill.data()[ends.data()[i]]++] = i / 2;
  }
  struct Frame {
    uint32_t node, through, next;
  };
  Vector<Frame> stack;
  Vector<uint32_t> seen, low, open; /* open: the walls of blocks not finished */
  seen.resize(count);
  low.resize(count);
  uint32_t time = 0;
  int parts = 0;
  for (uint32_t start = 0; start < count; start++) {
    if (seen[start] != 0) {
      continue;
    }
    seen[start] = low[start] = ++time;
    stack.append({start, kNoIndex, first[start]});
    while (stack.size() > 0) {
      Frame &f = stack.last();
      const uint32_t v = f.node;
      if (f.next < first[v + 1]) {
        const uint32_t w = at[f.next++];
        const uint32_t to = ends[w * 2] == v ? ends[w * 2 + 1] : ends[w * 2];
        if (w == f.through) {
          continue;
        }
        if (seen[to] == 0) {
          open.append(w);
          seen[to] = low[to] = ++time;
          stack.append({to, w, first[to]});
        }
        else if (seen[to] < seen[v]) {
          open.append(w);
          low[v] = std::min(low[v], seen[to]);
        }
        continue;
      }
      const uint32_t through = f.through;
      stack.pop_back();
      if (stack.size() == 0) {
        continue;
      }
      const uint32_t up = stack.last().node;
      low[up] = std::min(low[up], low[v]);
      if (low[v] >= seen[up]) {
        for (uint32_t w = kNoIndex; w != through;) {
          w = open.pop_back();
          (*walls)[of[w]].part = parts;
        }
        parts++;
      }
    }
  }
  return parts;
}

} // namespace forgedcc::render::cut
