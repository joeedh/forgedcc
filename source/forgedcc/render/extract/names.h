#pragma once

/** \file
 * Lists of names, for the extractor's own files.
 */

#include "coredcc/lib/library.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

#include <span>
#include <string>

namespace forgedcc::render::extract {

inline bool has(const litestl::util::Vector<litestl::util::string> &names, const litestl::util::string &name)
{
  for (const litestl::util::string &n : names) {
    if (n == name) {
      return true;
    }
  }
  return false;
}

/** The objects' names for a warning: "'a', 'b'", and only a number for those after the eighth. */
inline litestl::util::string listed(const coredcc::Library &lib, std::span<const coredcc::BlockHandle> objects)
{
  constexpr size_t kNamed = 8;
  litestl::util::string text;
  for (size_t i = 0; i < objects.size() && i < kNamed; i++) {
    text += litestl::util::string(i == 0 ? "'" : ", '") + lib.get(objects[i])->name() + "'";
  }
  if (objects.size() > kNamed) {
    text += (" and " + std::to_string(objects.size() - kNamed) + " more").c_str();
  }
  return text;
}

} // namespace forgedcc::render::extract
