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

  /** What an object draws of its own mesh, or of its copies: the names, and the materials that they mean on it. Both are null
   * for a mesh without names. */
  struct Drawn {
    const NamedMesh *mesh = nullptr;
    const NamedMaterials *materials = nullptr;
    /** Whether it is drawn at all. */
    bool any = false;
  };
  /** @p object is drawn, with its own mesh, copies, or both. */
  void add(coredcc::BlockHandle object, coredcc::BlockHandle data, const Drawn &own, const Drawn &copies);
  void report(FrameMaterials &materials, ExtractCounts *counts) const;

private:
  struct Line {
    litestl::util::string about;
    /** `first` names the first object that the line is about; `detail` holds further text about that object. */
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
  /** What an object can have a name in. */
  using Meshes = const NamedMesh *[2];
  static bool hasName(const Meshes &meshes, const litestl::util::string &name);
  static litestl::util::string namesOf(const Meshes &meshes);
  void addPairs(const renderkit::MaterialSlot *slot, const litestl::util::string &object, const Meshes &meshes, Lines *lines);
  /** Adds the names of @p drawn without one material. Whether some of it is drawn with @p single, the object's one. */
  bool addParts(const Drawn &drawn, coredcc::BlockHandle single, const litestl::util::string &object, litestl::util::Vector<litestl::util::string> *told);

  const coredcc::Library &lib_;
  Lines missing_, several_, pairs_, meshPairs_, unused_, tooMany_;
  /** The data blocks whose pairs were looked at. */
  litestl::util::Map<uint64_t, int> seen_;
};

} // namespace forgedcc::render::extract
