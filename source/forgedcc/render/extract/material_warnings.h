#pragma once

/** \file
 * What a render says of materials by name (docs/materials.md, "Warnings"): names without a material, names that several
 * materials have, assignments that do nothing, and meshes with too many parts. One line is for all objects together, and
 * there are at most 8 lines of each kind.
 */

#include "forgedcc/render/extract/materials.h"

namespace forgedcc::render::extract {

class MaterialWarnings {
public:
  explicit MaterialWarnings(const coredcc::Library &lib) : lib_(lib) {}

  /** @p object is drawn, with the materials @p m by its mesh's names. Both are null for a mesh without names. */
  void add(coredcc::BlockHandle object, coredcc::BlockHandle data, const NamedMesh *mesh, const NamedMaterials *m);
  void report(FrameMaterials &materials, ExtractCounts *counts) const;

private:
  struct Line {
    litestl::util::string about;
    /** The first object, and what else is to say of it. */
    litestl::util::string first, detail;
    int objects = 0;
  };
  /** Of one kind, in the order they came. */
  struct Lines {
    litestl::util::Vector<Line> lines;
    litestl::util::Map<litestl::util::string, int> places;

    /** The line about @p about, with one object more; made if it is the first. */
    Line &add(const litestl::util::string &about, const litestl::util::string &object);
  };
  void addPairs(const renderkit::MaterialSlot *slot, const litestl::util::string &object, const NamedMesh *mesh, Lines *lines);

  const coredcc::Library &lib_;
  Lines missing_, several_, pairs_, meshPairs_, unused_, tooMany_;
  /** The data blocks whose pairs were looked at. */
  litestl::util::Map<uint64_t, int> seen_;
};

} // namespace forgedcc::render::extract
