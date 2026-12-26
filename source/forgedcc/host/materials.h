#pragma once

/** \file
 * Which materials the parts of objects are drawn with (docs/materials.md), for scripts: what the kit `render`'s rule says of
 * each name that an object's mesh states. It needs no GPU and reads no triangles, so it also lists names that no triangle has.
 */

#include "forgedcc/host/host.h"

namespace forgedcc {

/** What objectMaterials() found, a list for each object, in the order they were given. */
struct ObjectMaterials {
  struct Entry {
    litestl::util::string error;
    litestl::util::Vector<litestl::util::string> names, materials, from;
    litestl::util::Vector<int> several;
    double instances = -1.0;
  };
  coredcc::Status status;
  litestl::util::Vector<Entry> objects;

  /** How many objects. */
  int count() const
  {
    return int(objects.size());
  }
  /** Why the names of object @p i can't be told, which is its script's failure, or its list of copies can't be read; "" when
   * they can. */
  litestl::util::string error(int i) const;
  /** The names of object @p i's mesh, and those of its list of copies (coredcc's RenderInstances), each once; none for one
   * without. The lists below have an entry for each. */
  litestl::util::Vector<litestl::util::string> names(int i) const;
  /** The materials, as the texts of pointers; "" for the default grey. */
  litestl::util::Vector<litestl::util::string> materials(int i) const;
  /** The step of the rule that each came from: "objectPair", "dataPair", "name", "object", "data", or "none". */
  litestl::util::Vector<litestl::util::string> from(int i) const;
  /** 1 where several of the document's materials have the name, so that none was taken by it; else 0. */
  litestl::util::Vector<int> several(int i) const;
  /** How many copies object @p i's list has, or -1 for an object without a list. */
  double instances(int i) const;

  static const litestl::binding::types::Struct<ObjectMaterials> *defineBindings();

private:
  const Entry &at(int i) const;
};

/**
 * The materials that the names of each of @p objects (pointers, as text) mean on it. The document's materials are listed by
 * name once for all of them. An error when a text isn't an object's, when a script's `materialNames` changes the document, or
 * from inside a model slot (hostGate, Read).
 */
ObjectMaterials objectMaterials(Host &h, const litestl::util::Vector<litestl::util::string> &objects);

void addMaterialBindings(litestl::binding::BindingManager *mgr);

} // namespace forgedcc
