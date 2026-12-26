#pragma once

/** \file
 * A document's materials as the render world has them (docs/materials.md):
 * - a material's values, checked, and its shading network as a row of the world's shaders, once a frame;
 * - what the names of a mesh's parts mean on an object, by the kit `render`'s rule (renderkit::materialForName).
 * material_warnings.h has what to say of the names.
 */

#include "forgedcc/render/extract/extract.h"

#include "renderkit/renderkit.h"

#include <optional>

namespace forgedcc::render::extract {

/** A network as the world has it this frame: its row of `shaders`, or -1 and why it can't be drawn. */
struct NetworkEntry {
  int32_t shader = -1;
  litestl::util::string error;
  litestl::util::Vector<litestl::util::string> notes;
};

/** What one frame draws, by network, so a network that several materials share is updated once. Each network's
 * compile is kept between frames, so an unchanged one is neither flattened nor compiled (C4 §7). */
class Networks {
public:
  Networks(litestl::util::Map<uint64_t, Extractor::KeptEntry> *kept, uint64_t extract, ExtractCounts *counts,
           RenderWorld *world)
      : kept_(kept), extract_(extract), counts_(counts), world_(world)
  {
  }

  /** The network drawn: in the world and counted, with this frame as its last use. */
  const NetworkEntry &of(const coredcc::Library &lib, coredcc::BlockHandle net);
  /** The UV sets it reads; none for one that can't be drawn. The world and the counts don't change, so a network that is only
   * asked costs no program and reads no image. */
  const litestl::util::Vector<litestl::util::string> &uvSets(const coredcc::Library &lib, coredcc::BlockHandle net);

private:
  Extractor::KeptEntry &updated(const coredcc::Library &lib, coredcc::BlockHandle net);

  litestl::util::Map<uint64_t, NetworkEntry> entries_;
  /* What updating each did, by network, this frame. */
  litestl::util::Map<uint64_t, network::NetworkUpdate> updates_;
  litestl::util::Map<uint64_t, Extractor::KeptEntry> *kept_;
  uint64_t extract_;
  ExtractCounts *counts_;
  RenderWorld *world_;
};

/** What the names of a mesh, or of a list of copies, mean on an object, and once placed, what the object is drawn with. */
struct NamedMaterials {
  /** One for each of MeshNames::names. */
  litestl::util::Vector<renderkit::FoundMaterial> byName;
  /** For the parts without a name. */
  renderkit::FoundMaterial rest;

  bool placed = false;
  /** RenderObject's two. */
  RenderMaterial material;
  int32_t partMaterials = -1;

  const renderkit::FoundMaterial &of(int name) const
  {
    return name < 0 ? rest : byName[name];
  }
};

/** The materials of one extract. */
class FrameMaterials {
public:
  FrameMaterials(const coredcc::Library &lib, litestl::util::Map<uint64_t, Extractor::KeptEntry> *kept, uint64_t extract,
                 ExtractCounts *counts, RenderWorld *world)
      : lib_(lib), counts_(counts), world_(world), networks_(kept, extract, counts, world)
  {
  }

  /** The render material of @p block (a render.Material), or the default for a null handle. The first time, its network's
   * shader goes into the world and its warnings are reported. */
  RenderMaterial of(coredcc::BlockHandle block);

  /** What @p names mean on @p object, whose data is @p data; either may be null. */
  NamedMaterials meaningOf(coredcc::BlockHandle object, coredcc::BlockHandle data, const MeshNames &names);
  /**
   * Adds the UV sets that are read by the materials of @p mesh's parts, each once. With @p partsKnown false, the mesh's
   * triangles aren't read yet, and it is those of all its names. Nothing goes into the world.
   */
  void addUvSets(const NamedMaterials &m, const NamedMesh &mesh, bool partsKnown,
                 litestl::util::Vector<litestl::util::string> *sets);
  /** The same for the material @p block, which may be null. */
  void addUvSets(coredcc::BlockHandle block, litestl::util::Vector<litestl::util::string> *sets);
  /** Fills in @p m's last members, once: the materials of @p mesh's parts go into the world's partMaterials, unless they
   * are all the same block. */
  void place(NamedMaterials *m, const NamedMesh &mesh);

  /** The document's materials by name, listed when first asked for. */
  const renderkit::MaterialsByName &byName();

private:
  RenderMaterial convert(coredcc::BlockHandle block);

  const coredcc::Library &lib_;
  ExtractCounts *counts_;
  RenderWorld *world_;
  Networks networks_;
  litestl::util::Map<uint64_t, RenderMaterial> converted_;
  std::optional<renderkit::MaterialsByName> byName_;
};

} // namespace forgedcc::render::extract
