/* Which material a name means (docs/plans/2026-12-24-object-materials.md, section 3). */
#include "renderkit/renderkit.h"

#include "kit_parts.h"

#include <algorithm>
#include <utility>

namespace renderkit {

using namespace coredcc;

namespace {

std::string_view viewOf(const litestl::util::string &s)
{
  return std::string_view(s.c_str(), size_t(s.size()));
}

/* The material a reference of a slot holds: null when it is empty, or its material isn't Live. */
BlockHandle materialIn(const Library &lib, const RefCell &cell)
{
  const BlockHandle m = lib.resolveRef(cell);
  return materialOf(lib, m) ? m : BlockHandle();
}

/* The single material of a block's own slot. */
BlockHandle singleMaterial(const Library &lib, BlockHandle h)
{
  const MaterialSlot *slot = materialSlotOf(lib, h);
  return slot ? materialIn(lib, slot->material) : BlockHandle();
}

/* The material a block's own slot has for @p name. */
BlockHandle pairedMaterial(const Library &lib, BlockHandle h, std::string_view name)
{
  const MaterialSlot *slot = materialSlotOf(lib, h);
  const NamedMaterial *pair = slot ? detail::pairOf(*slot, name) : nullptr;
  return pair ? materialIn(lib, pair->material) : BlockHandle();
}

} // namespace

BlockHandle assignedMaterial(const Library &lib, BlockHandle object, BlockHandle data)
{
  const BlockHandle m = singleMaterial(lib, object);
  return m ? m : singleMaterial(lib, data);
}

MaterialsByName::MaterialsByName(const Library &lib)
{
  lib.forEachOfType(TypeId::of(kMaterialType), [&](BlockHandle h) {
    if (materialOf(lib, h) && lib.get(h)->name().size() > 0) {
      Entry e;
      e.name = lib.get(h)->name();
      e.material = h;
      entries_.append(std::move(e));
    }
  });
  std::sort(entries_.data(), entries_.data() + entries_.size(), [](const Entry &a, const Entry &b) {
    return viewOf(a.name) < viewOf(b.name);
  });
}

BlockHandle MaterialsByName::find(std::string_view name, bool *several) const
{
  const Entry *end = entries_.data() + entries_.size();
  const Entry *first = std::lower_bound(
      entries_.data(), end, name, [](const Entry &e, std::string_view n) { return viewOf(e.name) < n; });
  const bool found = first != end && viewOf(first->name) == name;
  const bool more = found && first + 1 != end && viewOf(first[1].name) == name;
  if (several) {
    *several = more;
  }
  return found && !more ? first->material : BlockHandle();
}

int MaterialsByName::count(std::string_view name) const
{
  int n = 0;
  for (const Entry &e : entries_) {
    n += viewOf(e.name) == name ? 1 : 0;
  }
  return n;
}

FoundMaterial materialForName(
    const Library &lib, BlockHandle object, BlockHandle data, std::string_view name, const MaterialsByName &byName)
{
  FoundMaterial out;
  const auto take = [&out](BlockHandle material, MaterialFrom from) {
    if (material) {
      out.material = material;
      out.from = from;
    }
    return bool(material);
  };
  if (!name.empty() && (take(pairedMaterial(lib, object, name), MaterialFrom::ObjectPair) ||
                        take(pairedMaterial(lib, data, name), MaterialFrom::DataPair) ||
                        take(byName.find(name, &out.several), MaterialFrom::Name)))
  {
    return out;
  }
  if (!take(singleMaterial(lib, object), MaterialFrom::Object)) {
    take(singleMaterial(lib, data), MaterialFrom::Data);
  }
  return out;
}

} // namespace renderkit
