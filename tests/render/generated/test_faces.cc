/* The face at a pixel of a generated object: the path that a picture gives, what it says of the face, and that it names the
 * same face after its graph has changed (docs/plans/2026-12-25-generated-output.md, "Stage 4"). */
#include "document.h"

#include "forgedcc/render/extract/complex_facts.h"

#include "ubertopo/dcc/proc/generated_faces.h"
#include "ubertopo/shape/draw/placed_faces.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/api/resolve.h"
#include "coredcc/command/executor.h"
#include "coredcc/lib/library.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

namespace generated_tests {

namespace {

using ubertopo::shape::FaceFacts;
using ubertopo::shape::face_facts;
using Point = litestl::math::double3;

/* The key in a path as faceAt gives it, or in a member path. */
std::string keyOf(const std::string &path)
{
  const size_t from = path.find(".faces[\"");
  const size_t end = from == std::string::npos ? from : path.find("\"]", from);
  return end == std::string::npos ? std::string() : path.substr(from + 8, end - from - 8);
}

/* How far a point is from a triangle's plane, or 1e9 if it is not over the triangle, by more than @p slack. */
double distance(const PlacedMesh &m, uint32_t first, const Point &p, double slack)
{
  Point c[3];
  for (uint32_t i = 0; i < 3; i++) {
    const float *v = &m.positions[3 * size_t(m.indices[first + i])];
    c[i] = Point(v[0], v[1], v[2]);
  }
  const Point n = (c[1] - c[0]).cross(c[2] - c[0]);
  const double length = std::sqrt(n.dot(n));
  if (length < 1e-12) {
    return 1e9;
  }
  for (int i = 0; i < 3; i++) {
    const Point edge = c[(i + 1) % 3] - c[i];
    const Point within = n.cross(edge);
    if ((p - c[i]).dot(within) / std::sqrt(within.dot(within)) < -slack) {
      return 1e9;
    }
  }
  return std::fabs((p - c[0]).dot(n)) / length;
}

/* Whether the face with the number @p face has the point. */
bool isOn(const PlacedMesh &m, uint32_t face, const Point &p)
{
  for (int part = 0; part < int(m.parts.size()); part++) {
    if (m.parts[part].face != face) {
      continue;
    }
    for (uint32_t i = m.parts[part].first_index; i < m.index_end(part); i += 3) {
      if (distance(m, i, p, 0.02) < 0.02) {
        return true;
      }
    }
  }
  return false;
}

/* The faces of the block @p name in a picture of it alone: by its key, the path. The path of every pixel that isn't of a wire
 * resolves to the face that is at the pixel's position, and says of it what the mesh does. */
std::map<std::string, std::string> facesOf(Document &d, const char *name, const RenderSettings &settings)
{
  RenderSettings s = settings;
  s.faces = true;
  s.isolate(d.ref(std::string("scene.objects[\"") + name + "\"]").c_str());
  std::map<std::string, std::string> seen;
  const std::shared_ptr<const PlacedMesh> m = d.wholeMesh(name);
  if (!m) {
    return seen;
  }
  const RenderResult r = draw(d, s, name);
  std::map<std::string, uint32_t> numbers;
  for (uint32_t n = 0; n < m->faces; n++) {
    const PlacedMesh::Face f = m->face(n);
    numbers[dcc::generated_face_key(f.placement_id, f.face_id)] = n;
  }
  int pixels = 0, bodies = 0, wires = 0, unnamed = 0, wrong = 0;
  for (int y = 0; y < s.height; y++) {
    for (int x = 0; x < s.width; x++) {
      if (!r.hit(x, y)) {
        CHECK(r.faceAt(x, y).size() == 0);
        continue;
      }
      if (isWire(r, x, y)) {
        wires++;
        CHECK(r.faceAt(x, y).size() == 0);
        continue;
      }
      pixels++;
      bodies += r.instanceAt(x, y).size() > 0;
      const std::string path = r.faceAt(x, y).c_str(), key = keyOf(path);
      const auto number = numbers.find(key);
      if (number == numbers.end()) {
        unnamed++;
        continue;
      }
      seen[key] = path;
      wrong += !isOn(*m, number->second, r.positionAt(x, y));
    }
  }
  std::map<std::string, int> classes;
  for (const auto &[key, path] : seen) {
    const coredcc::Result<coredcc::StableRef> ref = coredcc::parseRef(d.ctx().runtime(), path);
    if (!checkOk(ref.status(), path.c_str()) || !checkOk(coredcc::resolve(d.ctx(), *ref).status(), path.c_str())) {
      continue;
    }
    CHECK(path.ends_with(std::string(" : ") + dcc::kGeneratedFaceType));
    const FaceFacts facts = face_facts(*m, numbers[key]);
    const std::string face = std::string("generated[\"") + name + "\"].faces[\"" + key + "\"].";
    CHECK(d.text(face + "class") == facts.name && d.text(face + "material") == facts.material);
    CHECK(d.text(face + "key") == key && d.text(face + "placement") == key.substr(0, 32));
    CHECK(facts.area > 0.0 && std::fabs(d.number(face + "area") - facts.area) < 1e-6 * facts.area);
    classes[std::string(facts.name)]++;
  }
  printf("%s: %d pixels, %d without a path, %d away from their face, %d of copies, %d more of wires, %d faces:", name, pixels,
         unnamed, wrong, bodies, wires, int(seen.size()));
  for (const auto &[what, count] : classes) {
    printf(" %d %s", count, what.c_str());
  }
  printf("\n");
  CHECK(pixels > 2000 && unnamed == 0 && wrong == 0);
  CHECK((wires > 0) == (m->wires > 0) && (bodies > 0) == (d.mesh(name)->copies.size() > 0));
  return seen;
}

bool found(Document &d, const std::string &path)
{
  const coredcc::Result<coredcc::StableRef> ref = coredcc::parseRef(d.ctx().runtime(), path);
  return checkOk(ref.status(), path.c_str()) && coredcc::resolve(d.ctx(), *ref).ok();
}

} // namespace

/* Of the building: a path of 3 storeys holds with 5, and one of a storey that goes is found again after an undo. */
void testFaces()
{
  Document d;
  if (!d.loadKept("building-1") || !d.addMaterials()) {
    return;
  }
  const std::map<std::string, std::string> three = facesOf(d, "House", sized(320, 240));
  const std::string graph = d.text("generated[\"House\"].graph.name");
  std::map<std::string, std::string> classes;
  for (const auto &[key, path] : three) {
    classes[key] = d.text("generated[\"House\"].faces[\"" + key + "\"].class");
  }
  std::set<std::string> kinds;
  for (const auto &[key, what] : classes) {
    kinds.insert(what);
  }
  CHECK(kinds.count("wall") == 1 && kinds.size() >= 3);

  CHECK(d.setStoreys(graph.c_str(), 5));
  const std::map<std::string, std::string> five = facesOf(d, "House", sized(320, 240));
  int same = 0;
  for (const auto &[key, path] : three) {
    CHECK(found(d, path) && d.text("generated[\"House\"].faces[\"" + key + "\"].class") == classes[key]);
    const auto again = five.find(key);
    same += again != five.end() && again->second == path;
  }
  printf("%d of %d faces are seen in both pictures\n", same, int(three.size()));
  CHECK(same > int(three.size()) / 2);

  CHECK(d.setStoreys(graph.c_str(), 2));
  draw(d, sized(64, 48), "2 storeys");
  const auto lost = [&] {
    return int(std::count_if(five.begin(), five.end(), [&](const auto &face) { return !found(d, face.second); }));
  };
  const int gone = lost();
  printf("%d of %d faces went with the storeys\n", gone, int(five.size()));
  CHECK(gone > 0 && gone < int(five.size()));
  CHECK(d.undo());
  draw(d, sized(64, 48), "undone");
  CHECK(lost() == 0);
}

/* Of bodies at many places, some of them mirrored: the path has the placement too. */
void testFacesOfLine()
{
  Document d;
  if (!d.loadKept("power-line-1") || !d.addMaterials()) {
    return;
  }
  /* Along the line from beside its first pole, so that several poles with their arms are in the picture. */
  RenderSettings s = sized(640, 480);
  s.lookFrom(-3.0, -2.5, 9.6, 36.0, 10.5, 10.0);
  std::set<std::string> placements, bodies;
  for (const auto &[key, path] : facesOf(d, "Line", s)) {
    placements.insert(key.substr(0, 32));
    bodies.insert(key.substr(33));
  }
  printf("%d placements and %d different faces of their bodies\n", int(placements.size()), int(bodies.size()));
  CHECK(placements.size() > 9 && bodies.size() > 4);
}

/* A face's number means something only in the version that the picture had. */
void testFaceVersions()
{
  Document d;
  if (!d.loadKept("building-1")) {
    return;
  }
  const coredcc::Library &lib = *d.ctx().library();
  draw(d, sized(64, 48), "3 storeys");
  coredcc::BlockHandle house;
  lib.forEachOfType(coredcc::TypeId::of(dcc::kGeneratedType), [&](coredcc::BlockHandle b) {
    house = strcmp(lib.get(b)->name().c_str(), "House") == 0 ? b : house;
  });
  const dcc::Generated *block = dcc::generated_of(lib, house);
  if (!CHECK(block != nullptr) || d.mesh("House") == nullptr) {
    return;
  }
  const double version = block->version();
  const uint32_t faces = d.mesh("House")->faces;
  using render::extract::faceRef;
  for (const uint32_t n : {0u, faces - 1}) {
    CHECK(!faceRef(lib, house, version, n).isNull());
    CHECK(faceRef(lib, house, version - 1.0, n).isNull() && faceRef(lib, house, version + 1.0, n).isNull());
  }
  CHECK(faceRef(lib, house, version, faces).isNull());
  const coredcc::StableRef first = faceRef(lib, house, version, 0);
  CHECK(d.setStoreys(d.text("generated[\"House\"].graph.name").c_str(), 4));
  draw(d, sized(64, 48), "4 storeys");
  CHECK(block->version() != version && faceRef(lib, house, version, 0).isNull());
  CHECK(coredcc::resolve(d.ctx(), first).ok());
}

} // namespace generated_tests
