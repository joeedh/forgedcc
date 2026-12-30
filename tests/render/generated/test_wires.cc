/* A power line's wires, which its block lists as copies of thin tubes (docs/plans/2026-12-25-generated-output.md, "Stage 5"),
 * and a building, whose list is empty. */
#include "document.h"

#include "forgedcc/host/generated.h"

#include "../mesh_block.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace generated_tests {

namespace {

/* An ordinary object of the line's faces and of its tubes, each where its copy has it. */
bool addTubes(Document &d, const PlacedMesh &mesh, const std::vector<WireTube> &wires)
{
  coredcc::BlockHandle data;
  meshblock::Mesh *m = checkOk(meshblock::addKit(*d.h), "the kit") ? meshblock::addMesh(*d.h, "Line", &data) : nullptr;
  if (!CHECK(m != nullptr)) {
    return false;
  }
  m->positions.assign(mesh.positions.begin(), mesh.positions.end());
  m->normals.assign(mesh.normals.begin(), mesh.normals.end());
  m->indices.assign(mesh.indices.begin(), mesh.indices.end());
  for (int part = 0; part < int(mesh.parts.size()); part++) {
    m->materials.insert(m->materials.end(), (mesh.index_end(size_t(part)) - mesh.parts[part].first_index) / 3, mesh.parts[part].material);
  }
  for (const auto &name : mesh.materials) {
    m->names.push_back(name.c_str());
  }
  for (const WireTube &t : wires) {
    auto name = std::find(m->names.begin(), m->names.end(), t.material);
    if (name == m->names.end()) {
      m->names.push_back(t.material);
      name = m->names.end() - 1;
    }
    m->materials.insert(m->materials.end(), t.indices.size() / 3, uint32_t(name - m->names.begin()));
    const uint32_t first = uint32_t(m->positions.size() / 3);
    for (const uint32_t index : t.indices) {
      m->indices.push_back(first + index);
    }
    for (size_t i = 0; i < t.positions.size(); i++) {
      m->positions.push_back(float(t.positions[i]));
      m->normals.push_back(float(t.normals[i]));
    }
  }
  return true;
}

int pixelsOfWires(const RenderResult &r)
{
  int n = 0;
  for (int y = 0; y < r.height; y++) {
    for (int x = 0; x < r.width; x++) {
      n += isWire(r, x, y);
    }
  }
  return n;
}

int overlapPixels(const RenderResult &r)
{
  return int(std::count(r.cutPixels.begin(), r.cutPixels.end(), uint8_t(2)));
}

/* The same picture of both documents, but for edges of thin wires. With @p split the sun has four maps, which copies fit by
 * the boxes of clumps. So shadows' edges differ a little, and only colors far apart count. */
void compare(Document &line, Document &tubes, RenderSettings s, const char *what, bool split)
{
  RenderSettings t = sized(s.width, s.height);
  s.sunShadowSplit = t.sunShadowSplit = split ? "always" : "never";
  s.normals = s.faces = t.normals = t.faces = true;
  const RenderResult a = draw(line, s, what);
  checkOk(t.useCameraOf(a), "the same camera");
  const RenderResult b = draw(tubes, t, "the same tubes in a mesh");
  if (!CHECK(a.idPixels.size() > 0 && a.idPixels.size() == b.idPixels.size())) {
    return;
  }
  int colors = 0, ids = 0, depths = 0, normals = 0;
  for (int i = 0; i < int(a.idPixels.size()); i++) {
    int most = 0;
    for (int c = 0; c < 32; c += 8) {
      most = std::max(most, std::abs(int(a.displayPixels[i] >> c & 255) - int(b.displayPixels[i] >> c & 255)));
    }
    colors += most > (split ? 25 : 2);
    ids += (a.idPixels[i] != 0) != (b.idPixels[i] != 0);
    if (a.idPixels[i] != 0 && b.idPixels[i] != 0) {
      depths += std::fabs(double(a.depthPixels[i]) - double(b.depthPixels[i])) > 2e-3 * double(a.depthPixels[i]);
      double off = 0.0;
      for (int k = 0; k < 3; k++) {
        off = std::max(off, std::fabs(double(a.normalPixels[3 * i + k]) - double(b.normalPixels[3 * i + k])));
      }
      normals += off > 0.02;
    }
  }
  const int wires = pixelsOfWires(a);
  printf("%s, %d sun maps: %d pixels of wires of %d covered; other colors %d, ids %d, depths %d, normals %d\n", what,
         a.sunShadowMaps, wires, coveredPixels(a), colors, ids, depths, normals);
  CHECK(a.sunShadowMaps == (split ? 4 : 1) && b.sunShadowMaps == a.sunShadowMaps);
  CHECK(a.warningCount() == 0 && b.warningCount() == 0 && a.objectsDrawn == 1 && b.objectsDrawn == 1);
  CHECK(wires > 300 && pixelsOfWires(b) == 0);
  CHECK(colors <= wires / (split ? 30 : 50) && ids <= wires / 50 && depths <= wires / 50 && normals <= wires / 50);
}

} // namespace

void testWires()
{
  Document d;
  if (!d.loadKept("power-line-1") || !d.addMaterials()) {
    return;
  }
  const RenderResult r = draw(d, sized(192, 144), "the power line");
  CHECK(r.objectsDrawn == 2 && r.warningCount() == 0);
  const std::vector<WireTube> wires = wireTubes(d, "Line");
  const std::shared_ptr<const PlacedMesh> mesh = d.wholeMesh("Line");
  if (!mesh || !CHECK(wires.size() == 32)) {
    return;
  }
  Document tubes(true);
  if (!tubes.addMaterials() || !addTubes(tubes, *mesh, wires)) {
    return;
  }
  /* The insulators' boxes as copies are larger, which moves the edges of shadows. Without them only the wires differ. */
  checkOk(listGeneratedBodies(d.ctx(), false), "insulators in the mesh");
  RenderSettings s = sized(320, 240);
  s.isolate(d.ref("scene.objects[\"Line\"]").c_str());
  for (const int wire : {0, 13, 31}) {
    const auto &a = wires[size_t(wire)].start, &b = wires[size_t(wire)].end;
    const double x = b[0] - a[0], y = b[1] - a[1], l = std::hypot(x, y);
    /* At the start of the wire, from the side and a little above, and along it from the other end. */
    s.lookFrom(a[0] + 0.3 * x / l - 1.2 * y / l, a[1] + 0.3 * y / l + 1.2 * x / l, a[2] + 0.4, a[0] + 0.3 * x / l, a[1] + 0.3 * y / l,
               a[2]);
    for (const bool split : {false, true}) {
      compare(d, tubes, s, ("wire " + std::to_string(wire) + " from the side").c_str(), split);
    }
    s.lookFrom(b[0] - 0.05 * x + 0.1 * y / l, b[1] - 0.05 * y - 0.1 * x / l, b[2] + 0.3, a[0], a[1], a[2]);
    for (const bool split : {false, true}) {
      compare(d, tubes, s, ("wire " + std::to_string(wire) + " along it").c_str(), split);
    }
  }
}

/* The wires start inside the poles, and two spans meet there. That is no overlap, and a wire that goes through another object
 * is one. */
void testWiresCut()
{
  Document d;
  if (!d.loadKept("power-line-1") || !d.addMaterials()) {
    return;
  }
  draw(d, sized(96, 72), "whole");
  const std::vector<WireTube> wires = wireTubes(d, "Line");
  if (!CHECK(wires.size() == 32)) {
    return;
  }
  const std::string line = d.ref("scene.objects[\"Line\"]");
  RenderSettings s = sized(192, 144);
  s.faces = true;
  s.isolate(line.c_str());
  int cuts = 0, showing = 0;
  for (size_t i = 0; i < wires.size(); i += 3) { /* every third, so not the same wire of each span */
    const WireTube &w = wires[i];
    const double x = w.end[0] - w.start[0], y = w.end[1] - w.start[1], l = std::hypot(x, y);
    /* Across the wire, 3 cm from each end, and along it. */
    for (int k = 0; k < 3; k++) {
      const auto &at = k == 1 ? w.end : w.start;
      const double in = k == 1 ? -0.03 : 0.03;
      s.cut.on = true;
      s.cut.point = litestl::math::double3(at[0] + in * x / l, at[1] + in * y / l, at[2]);
      s.cut.normal = k == 2 ? litestl::math::double3(-y / l, x / l, 0.0) : litestl::math::double3(x / l, y / l, 0.0);
      s.lookFrom(at[0] + s.cut.normal[0], at[1] + s.cut.normal[1], at[2] + 0.1, at[0], at[1], at[2]);
      const RenderResult r = renderDocument(*d.h, s);
      if (!checkOk(r.status, "a cut at the end of a wire") ||
          !CHECK(r.overlapCount == 0 && overlapPixels(r) == 0 && r.warningCount() == 0 && r.cutAreaCount == 1))
      {
        printf("the wire from %g %g %g, cut %d: %d overlaps, %s\n", at[0], at[1], at[2], k, r.overlapCount,
               r.overlapCount > 0 ? r.overlaps()[0].c_str() : "");
        return;
      }
      cuts++;
      showing += pixelsOfWires(r) > 0;
    }
  }
  printf("%d cuts, %d with wires in the picture\n", cuts, showing);
  CHECK(showing > cuts / 2);

  /* A box round the middle of a span, and a plane across the wire there. */
  const WireTube &w = wires[0];
  const double middle[2] = {0.5 * (w.start[0] + w.end[0]), 0.5 * (w.start[1] + w.end[1])};
  double nearest = 1e9, z = 0.0;
  for (size_t v = 0; v < w.positions.size(); v += 3) {
    const double off = std::hypot(w.positions[v] - middle[0], w.positions[v + 1] - middle[1]);
    if (off < nearest) {
      nearest = off;
      z = w.positions[v + 2];
    }
  }
  litestl::util::Vector<double> xyz;
  litestl::util::Vector<uint32_t> loops, sizes;
  for (int i = 0; i < 24; i++) {
    xyz.append((i / 3 >> i % 3 & 1) != 0 ? 0.15 : -0.15);
  }
  for (const uint32_t v : {0, 2, 3, 1, 0, 1, 5, 4, 1, 3, 7, 5, 3, 2, 6, 7, 2, 0, 4, 6, 4, 5, 7, 6}) {
    loops.append(v);
  }
  for (int i = 0; i < 6; i++) {
    sizes.append(4u);
  }
  checkOk(addSolid(*d.h, "Bird box", xyz, loops, sizes, middle[0], middle[1], z), "a box");
  const std::string box = d.ref("scene.objects[\"Bird box\"]");
  s.isolate(box.c_str());
  s.cut.point = litestl::math::double3(middle[0], middle[1], z);
  s.cut.normal = litestl::math::double3(w.end[0] - w.start[0], w.end[1] - w.start[1], 0.0);
  const double l = std::hypot(s.cut.normal[0], s.cut.normal[1]);
  s.lookFrom(middle[0] + 0.5 * s.cut.normal[0] / l, middle[1] + 0.5 * s.cut.normal[1] / l, z, middle[0], middle[1], z);
  const RenderResult r = draw(d, s, "a wire through a box");
  if (CHECK(r.overlapCount == 1)) {
    const std::string text = r.overlaps()[0].c_str();
    const double section = 1.5 * std::sqrt(3.0) * w.radius * w.radius; /* of a tube with six sides */
    printf("%s; a section is %g, and %d pixels\n", text.c_str(), section, overlapPixels(r));
    CHECK(text.find(line) != std::string::npos && text.find(box) != std::string::npos);
    CHECK(std::fabs(atof(text.c_str()) - section) < 0.01 * section && overlapPixels(r) > 20);
  }
}

/* Bounced light has nothing to say of a building, whose list is empty, nor of a power line, whose wires and
 * insulators are copies. */
void testBounced()
{
  for (const char *kept : {"building-1", "power-line-1"}) {
    Document d;
    if (!d.loadKept(kept) || !d.addMaterials()) {
      return;
    }
    RenderSettings s = sized(192, 144);
    checkOk(s.usePreset("studio"), "the preset");
    s.accumulate = 4;
    const RenderResult r = draw(d, s, kept);
    printf("%s: %d warnings, %g rays in %g ms\n", kept, r.warningCount(), r.gatherRays, r.gatherMs);
    CHECK(r.objectsDrawn == 2 && r.warningCount() == 0 && r.gatherRays > 0);
  }
}

} // namespace generated_tests
