#include "forgedcc/render/extract/material_warnings.h"

#include "forgedcc/render/extract/names.h"

#include "coredcc/lib/library.h"

#include <cstdio>
#include <string>

namespace forgedcc::render::extract {

using coredcc::BlockHandle;
using litestl::util::string;
using litestl::util::Vector;

namespace {

/* The lines of one kind, and the names that one lists. */
constexpr int kMost = 8;

string number(size_t n)
{
  return string(std::to_string(n).c_str());
}

/* "'House'", or "'House' and 11 more objects". */
string objectsOf(const string &first, int objects)
{
  const string who = string("'") + first + "'";
  return objects < 2 ? who : who + " and " + number(size_t(objects - 1)) + (objects == 2 ? " more object" : " more objects");
}

} // namespace

/* "It has 'brick', 'glass' and 3 more." */
string MaterialWarnings::namesOf(const Meshes &meshes)
{
  Vector<string> names;
  for (const NamedMesh *mesh : meshes) {
    for (int i = 0; mesh != nullptr && i < int(mesh->names.names.size()); i++) {
      if (mesh != meshes[1] || meshes[0] == nullptr || !has(meshes[0]->names.names, mesh->names.names[i])) {
        names.append(mesh->names.names[i]);
      }
    }
  }
  if (names.size() == 0) {
    return "It names no parts.";
  }
  string text = "It has ";
  for (int i = 0; i < int(names.size()) && i < kMost; i++) {
    text += string(i == 0 ? "'" : ", '") + names[i] + "'";
  }
  if (int(names.size()) > kMost) {
    text += string(" and ") + number(names.size() - size_t(kMost)) + " more";
  }
  return text + ".";
}

bool MaterialWarnings::hasName(const Meshes &meshes, const string &name)
{
  bool found = false;
  for (const NamedMesh *mesh : meshes) {
    found = found || (mesh != nullptr && has(mesh->names.names, name));
  }
  return found;
}

MaterialWarnings::Line &MaterialWarnings::Lines::add(const string &about, const string &object)
{
  const int *at = places.lookup_ptr(about);
  if (at == nullptr) {
    places.insert(about, int(lines.size()));
    lines.append(Line());
    lines.last().about = about;
    lines.last().first = object;
    lines.last().objects = 1;
    return lines.last();
  }
  lines[*at].objects++;
  return lines[*at];
}

void MaterialWarnings::addPairs(const renderkit::MaterialSlot *slot, const string &object, const Meshes &meshes, Lines *lines)
{
  for (const renderkit::NamedMaterial &pair : slot->named) {
    if (renderkit::materialOf(lib_, lib_.resolveRef(pair.material)) == nullptr || hasName(meshes, pair.name)) {
      continue;
    }
    Line &line = lines->add(pair.name, object);
    if (line.objects == 1) {
      line.detail = namesOf(meshes);
    }
  }
}

bool MaterialWarnings::addParts(const Drawn &drawn, BlockHandle single, const string &object, Vector<string> *told)
{
  if (drawn.mesh == nullptr) {
    return drawn.any;
  }
  if (drawn.mesh->tooMany > 0) {
    Line &line = tooMany_.add(string(), object);
    if (line.objects == 1) {
      line.detail = number(drawn.mesh->tooMany);
    }
  }
  bool drawsSingle = false;
  for (const NamedMesh::Part &part : drawn.mesh->parts) {
    const renderkit::FoundMaterial &found = drawn.materials->of(part.name);
    drawsSingle = drawsSingle || found.material == single;
    if (part.name < 0 || (!found.several && found.from != renderkit::MaterialFrom::None)) {
      continue;
    }
    /* A name can have several parts, and counts once for an object. */
    const string &name = drawn.mesh->names.names[part.name];
    if (!has(*told, name)) {
      told->append(name);
      (found.several ? several_ : missing_).add(name, object);
    }
  }
  return drawsSingle || drawn.mesh->parts.size() == 0;
}

void MaterialWarnings::add(BlockHandle object, BlockHandle data, const Drawn &own, const Drawn &copies)
{
  const renderkit::MaterialSlot *slot = renderkit::materialSlotOf(lib_, object);
  const renderkit::MaterialSlot *dataSlot = renderkit::materialSlotOf(lib_, data);
  if (own.mesh == nullptr && copies.mesh == nullptr && slot == nullptr && dataSlot == nullptr) {
    return;
  }
  const string &name = lib_.get(object)->name();
  const Meshes meshes = {own.mesh, copies.mesh};
  if (slot != nullptr) {
    addPairs(slot, name, meshes, &pairs_);
  }
  if (dataSlot != nullptr && dataSlot->named.size() > 0 && seen_.lookup_ptr(data.computeHash()) == nullptr) {
    seen_.insert(data.computeHash(), 0);
    addPairs(dataSlot, name, meshes, &meshPairs_);
  }
  if (own.mesh == nullptr && copies.mesh == nullptr) {
    return;
  }

  const BlockHandle single = slot != nullptr ? lib_.resolveRef(slot->material) : BlockHandle();
  Vector<string> told;
  const bool ownSingle = addParts(own, single, name, &told);
  const bool copiesSingle = addParts(copies, single, name, &told);
  if (!ownSingle && !copiesSingle && renderkit::materialOf(lib_, single) != nullptr) {
    unused_.add(lib_.get(single)->name(), name);
  }
}

void MaterialWarnings::report(FrameMaterials &materials, ExtractCounts *counts) const
{
  const auto say = [counts](const Lines &of, const char *rest, auto &&text) {
    for (int i = 0; i < int(of.lines.size()) && i < kMost; i++) {
      counts->warnings.append(text(of.lines[i]));
    }
    if (int(of.lines.size()) > kMost) {
      counts->warnings.append(string("The same goes for ") + number(of.lines.size() - size_t(kMost)) + rest);
    }
  };
  say(missing_, " more names of parts without a material.", [](const Line &l) {
    return string("No material for '") + l.about + "', which " + objectsOf(l.first, l.objects) +
           (l.objects == 1 ? " uses" : " use") + ", so it is drawn grey. Make a material called '" + l.about +
           "', or assign one with name='" + l.about + "'.";
  });
  say(several_, " more names that several materials have.", [&](const Line &l) {
    const int count = materials.byName().count(std::string_view(l.about.c_str(), size_t(l.about.size())));
    return number(size_t(count)) + " materials are called '" + l.about +
           "', so none is taken by its name. Assign one, or rename the others.";
  });
  say(pairs_, " more names in assignments.", [](const Line &l) {
    return l.objects == 1 ? string("'") + l.first + "' has a material for '" + l.about + "', but its mesh has no such name. " + l.detail
                          : objectsOf(l.first, l.objects) + " have a material for '" + l.about +
                                "', but their meshes have no such name. For '" + l.first + "': " + l.detail;
  });
  say(meshPairs_, " more names in assignments to meshes.", [](const Line &l) {
    return string("The mesh of '") + l.first + "' has a material for '" + l.about + "', but no such name. " + l.detail;
  });
  say(unused_, " more materials assigned without a name.", [](const Line &l) {
    return string("'") + l.about + "', assigned to " + objectsOf(l.first, l.objects) + ", isn't drawn: every part of " +
           (l.objects == 1 ? "its mesh" : "their meshes") + " has a material of its own. Assign it with a name to change a part.";
  });
  say(tooMany_, "", [](const Line &l) {
    const string most = number(size_t(kMaxMeshParts));
    return objectsOf(l.first, l.objects) + (l.objects == 1 ? " has a mesh of " : " have meshes of more than ") +
           (l.objects == 1 ? l.detail + " parts with materials, and at most " + most + " can be drawn, so it is"
                           : most + " parts with materials, so each is") +
           " drawn with its single material.";
  });
}

} // namespace forgedcc::render::extract
