/* The cut view in a render (host/render/cut.h). */
#include "forgedcc/host/render/cut.h"

#include "litestl/util/map.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace forgedcc {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::math::double3;
using litestl::util::string;
using litestl::util::Vector;
using render::cut::CutObject;
using render::cut::CutPlane;
using render::cut::CutResult;
using render::cut::CutState;

namespace {

/* Names in one warning, at most. */
constexpr int kNamesAWarning = 3;

Status invalid(const char *text)
{
  return Status::error(StatusCode::InvalidArgument, text);
}

bool finite(const double3 &v)
{
  return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

Status checkColor(const char *field, const double3 &c)
{
  for (int i = 0; i < 3; i++) {
    if (!(c[i] >= 0.0 && c[i] <= 1.0)) {
      char text[200];
      snprintf(text, sizeof(text), "%s is (%g, %g, %g): give red, green and blue from 0 to 1.", field, c[0], c[1], c[2]);
      return invalid(text);
    }
  }
  return Status();
}

render::RenderMaterial matte(const render::float3 &color)
{
  render::RenderMaterial m;
  m.baseColor = color;
  m.metallic = 0.0f;
  m.roughness = 1.0f;
  return m;
}

render::float3 toFloat3(const double3 &v)
{
  return render::float3(float(v[0]), float(v[1]), float(v[2]));
}

/* The base color that covers the largest area of @p mesh, whose parts are drawn with the materials from @p own on, or which
 * is drawn with @p own alone. The extractor chooses an object's `material` so. */
render::float3 mainColor(const render::RenderMesh &mesh, const render::RenderMaterial *own)
{
  render::float3 most = own[0].baseColor;
  double mostArea = -1.0;
  Vector<double> area; /* of each part's color, at the first part that has it */
  for (int p = 0; p < int(mesh.parts.size()); p++) {
    int first = 0;
    while (first < p && !(own[first].baseColor == own[p].baseColor)) {
      first++;
    }
    area.append(0.0);
    const render::MeshPart &part = mesh.parts[p];
    for (uint32_t i = part.firstIndex; i < part.firstIndex + part.indexCount; i += 3) {
      const render::float3 a = mesh.position(mesh.indices[int(i)]);
      const render::float3 b = mesh.position(mesh.indices[int(i + 1)]) - a, c = mesh.position(mesh.indices[int(i + 2)]) - a;
      const render::float3 n = b.cross(c);
      area[first] += std::sqrt(double(n.dot(n)));
    }
    if (area[first] > mostArea) {
      most = own[first].baseColor;
      mostArea = area[first];
    }
  }
  return most;
}

/* Adds to @p w's materials one for each group of @p o's placements, for the cut faces of its copies (CutObject::faces), and
 * returns where they start. @p meshAt: the places of the world's own meshes by id, filled when it is empty. */
int32_t addFaceColors(const render::RenderObject &o, uint64_t faces, int meshes, litestl::util::Map<uint64_t, int> *meshAt,
                      render::RenderWorld *w)
{
  const auto placements = [&](uint64_t id) {
    int i = 0;
    while (w->placements[i].id != id) {
      i++;
    }
    return &w->placements[i];
  };
  if (meshAt->size() == 0) {
    for (int i = 0; i < meshes; i++) {
      meshAt->insert(w->meshes[i].id, i);
    }
  }
  const render::RenderPlacements &list = *placements(o.placements);
  const int32_t start = int32_t(w->partMaterials.size());
  w->partMaterials.resize(size_t(start) + list.groups.size());
  Vector<uint8_t> done;
  done.resize(list.groups.size());
  std::fill(done.begin(), done.end(), uint8_t(0));
  for (const render::RenderPlacements::Group &face : placements(faces)->groups) {
    const int g = int(face.firstMaterial);
    if (done[g] == 0) {
      const render::RenderPlacements::Group &group = list.groups[g];
      const render::RenderMesh &mesh = w->meshes[*meshAt->lookup_ptr(group.mesh)];
      w->partMaterials[start + g] = matte(mainColor(mesh, &w->partMaterials[o.placementMaterials + int(group.firstMaterial)]));
      done[g] = 1;
    }
  }
  return start;
}

/* The objects at these places for a sentence: "'A'", "'A' and 'B'", "'A', 'B', 'C' and 4 more objects". */
string namesListed(const Vector<int> &places, const CutNames &name)
{
  const int n = int(places.size()), shown = n < kNamesAWarning ? n : kNamesAWarning;
  string text;
  for (int i = 0; i < shown; i++) {
    if (i > 0) {
      text = text + (i + 1 == n ? " and " : ", ");
    }
    text = text + "'" + name(places[i]) + "'";
  }
  if (n > shown) {
    char more[48];
    snprintf(more, sizeof(more), " and %d more object%s", n - shown, n - shown == 1 ? "" : "s");
    text = text + more;
  }
  return text;
}

} // namespace

coredcc::Result<CutPlane> cutPlane(const RenderCutSettings &s)
{
  char text[256];
  if (!finite(s.point)) {
    snprintf(text, sizeof(text), "cut.point is (%g, %g, %g): give a point of the plane, in scene units.", s.point[0],
             s.point[1], s.point[2]);
    return invalid(text);
  }
  if (!finite(s.normal) || (s.normal[0] == 0.0 && s.normal[1] == 0.0 && s.normal[2] == 0.0)) {
    snprintf(text, sizeof(text),
             "cut.normal is (%g, %g, %g): give the direction to the side to leave out, as (0, -1, 0). It needn't be "
             "unit length.",
             s.normal[0], s.normal[1], s.normal[2]);
    return invalid(text);
  }
  coredcc::Result<CutPlane> plane = render::cut::planeThrough(s.point, s.normal);
  if (!plane.ok()) {
    snprintf(text, sizeof(text), "cut.point is (%g, %g, %g), which is too far off. Give a point near the scene.",
             s.point[0], s.point[1], s.point[2]);
    return invalid(text);
  }
  return plane;
}

Status checkCut(const RenderCutSettings &s)
{
  CDCC_TRY(cutPlane(s).status());
  if (!(s.colorFrom == string("settings") || s.colorFrom == string("object"))) {
    return invalid((string("cut.colorFrom is \"") + s.colorFrom +
                    "\": it must be \"settings\", for cut.color, or \"object\", for each object's own base color.")
                       .c_str());
  }
  if (s.most < 0) {
    return invalid("cut.most is negative: give the most lines to list, or 0 for all of them.");
  }
  CDCC_TRY(checkColor("cut.color", s.color));
  return checkColor("cut.overlapColor", s.overlapColor);
}

Vector<string> cutWarnings(const CutResult &cut, const CutPlane &plane, const render::Bounds3d &bounds, bool marked,
                           const CutNames &name)
{
  Vector<int> open, wallLost, spacesLost, crossing, unknown, tooMany;
  int seen = 0, left = 0, parted = 0;
  uint32_t copiesLeft = 0;
  for (int i = 0; i < int(cut.objects.size()); i++) {
    const CutObject &o = cut.objects[i];
    seen += o.state != CutState::Hidden;
    left += o.state == CutState::LeftOut;
    parted += o.state == CutState::Cut || o.state == CutState::Parted;
    if (o.open) {
      open.append(i);
    }
    if (o.wallLost) {
      wallLost.append(i);
    }
    if (o.spacesLost) {
      spacesLost.append(i);
    }
    if (o.crossing) {
      crossing.append(i);
    }
    if (o.overlapsUnknown) {
      unknown.append(i);
    }
    if (o.tooMany > 0) {
      tooMany.append(i);
      copiesLeft += o.tooMany;
    }
  }
  Vector<string> out;
  if (seen > 0 && parted == 0 && (left == 0 || left == seen) && !bounds.empty()) {
    /* How far the scene reaches from the plane, along the normal. */
    double lo = INFINITY, hi = -INFINITY;
    for (int i = 0; i < 8; i++) {
      const double3 c((i & 1) ? bounds.max[0] : bounds.min[0], (i & 2) ? bounds.max[1] : bounds.min[1],
                      (i & 4) ? bounds.max[2] : bounds.min[2]);
      lo = std::fmin(lo, -plane.depth(c)), hi = std::fmax(hi, -plane.depth(c));
    }
    char text[300];
    snprintf(text, sizeof(text), "%s To cut it, move cut.point along cut.normal by between %.4g and %.4g%s.",
             left == 0 ? "The cut leaves nothing out: the plane doesn't reach the scene."
                       : "The cut leaves nothing to draw: the whole scene is on the side that cut.normal points to.",
             lo, hi, left == 0 ? "" : ", or turn the normal round");
    out.append(string(text));
  }
  if (open.size() > 0) {
    out.append(namesListed(open, name) +
               (open.size() == 1 ? " isn't a closed solid, so its cut face isn't filled."
                                 : " aren't closed solids, so their cut faces aren't filled.") +
               (marked              ? ""
                : open.size() == 1 ? " Set backFaces to \"marked\" to see its inside."
                                   : " Set backFaces to \"marked\" to see their insides."));
  }
  if (wallLost.size() > 0) {
    out.append(string("A wall of ") + namesListed(wallLost, name) +
               " is missing where it is cut, so a room marked as empty may be filled, or a solid left open. Repair the "
               "model's faces.");
  }
  if (spacesLost.size() > 0) {
    out.append(string("The spaces of ") + namesListed(spacesLost, name) +
               " can't be worked out since its last change, so the cut ignores which are marked as solid or empty.");
  }
  if (crossing.size() > 0) {
    out.append(string("The cut's outline of ") + namesListed(crossing, name) +
               (crossing.size() == 1 ? " crosses itself, so its cut face isn't filled."
                                     : " crosses itself, so their cut faces aren't filled.") +
               " Move the cut a little.");
  }
  if (unknown.size() > 0) {
    out.append(string("The cut faces of ") + namesListed(unknown, name) +
               " couldn't be compared with those they meet. So overlaps may be missing, areas count what copies share more than "
               "once, and the faces' colors may be mixed. Move the cut a little, or hide some of the objects or copies that lie "
               "in nearly one spot.");
  }
  if (tooMany.size() > 0) {
    char start[300];
    if (cut.tooManyTriangles) {
      snprintf(start, sizeof(start), "The cut goes through %u copies. What it leaves of the first %u has %.3g million "
               "triangles, about the most that a cut can have. So ", cut.copiesInPlane, cut.copiesInPlane - copiesLeft,
               double(render::cut::kMaxCutTriangles) * 1e-6);
    }
    else {
      snprintf(start, sizeof(start), "The cut goes through %u copies, and at most %u can be cut. So ", cut.copiesInPlane,
               render::cut::kMaxCutCopies);
    }
    char number[40];
    snprintf(number, sizeof(number), "%u cop%s of ", copiesLeft, copiesLeft == 1 ? "y" : "ies");
    out.append(string(start) + number + namesListed(tooMany, name) + " in its plane " + (copiesLeft == 1 ? "is" : "are") +
               " left out of the picture, and the cut areas don't list " +
               (tooMany.size() == 1 ? "that object" : "those objects") +
               ". Move the cut so that it goes through fewer copies, or hide some objects.");
  }
  return out;
}

Status SceneCut::apply(const RenderCutSettings &s, render::RenderWorld *w)
{
  restore(w);
  const coredcc::Result<CutPlane> made = cutPlane(s);
  if (!made.ok()) {
    return made.status();
  }
  plane = *made;
  CDCC_TRY(kept_.cut(*w, plane, &result));
  w->whole = w->bounds();
  w->wholeTriangles = render::tracedTriangles(*w, render::MeshIndex(*w));
  applied_ = true;
  objects_ = int(w->objects.size());
  meshes_ = int(w->meshes.size());
  placements_ = int(w->placements.size());
  partMaterials_ = int(w->partMaterials.size());
  litestl::util::Map<uint64_t, int> places;
  for (int i = 0; i < int(kept_.meshes.size()); i++) {
    places.insert(kept_.meshes[i].id, i);
  }
  /* Once each, though several objects may share a mesh: a second move would take the emptied one. -1: already lent. */
  auto lend = [&](uint64_t id) {
    int &place = *places.lookup_ptr(id);
    if (place < 0) {
      return;
    }
    const int at = place;
    place = -1;
    lent_.append({at, int(w->meshes.size())});
    w->meshes.append(static_cast<render::RenderMesh &&>(kept_.meshes[at]));
  };
  /* Every list is of an object that is drawn. */
  for (render::RenderPlacements &p : kept_.copies.lists) {
    for (const render::RenderPlacements::Group &g : p.groups) {
      if (places.contains(g.mesh)) {
        lend(g.mesh);
      }
    }
    w->placements.append(static_cast<render::RenderPlacements &&>(p));
  }
  /* A face is drawn with its object's matrix. Appending moves the objects, so @p of is copied first. */
  auto addFaces = [&](int of, uint64_t mesh, uint64_t placements, uint32_t bits, const render::float3 &color,
                      int32_t placementMaterials, bool casts) {
    if (mesh != 0) {
      lend(mesh);
    }
    render::RenderObject o = w->objects[of];
    o.id |= bits;
    o.mesh = mesh;
    o.material = matte(color);
    o.partMaterials = -1; /* a cut face has no parts */
    o.placements = placements;
    o.placementMaterials = placementMaterials;
    o.visible = true;
    o.castsShadows = casts;
    w->objects.append(o);
  };
  const bool own = s.colorFrom == string("object");
  litestl::util::Map<uint64_t, int> meshAt;
  for (int i = 0; i < objects_; i++) {
    const CutObject &c = result.objects[i];
    render::RenderObject &o = w->objects[i];
    if (c.state == CutState::Hidden || c.state == CutState::Whole) {
      continue;
    }
    const render::RenderObject before = o;
    changed_.append({i, before});
    if (c.state == CutState::LeftOut || (c.placements == 0 && c.own != CutState::Whole && c.own != CutState::Cut)) {
      o.visible = false; /* with what it draws, so that it keeps its place on the GPU */
      continue;
    }
    if (c.own == CutState::LeftOut) {
      o.mesh = 0;
      o.partMaterials = -1;
    }
    else if (c.own == CutState::Cut) {
      lend(c.mesh);
      o.mesh = c.mesh;
    }
    o.placements = c.placements;
    if (c.face == 0 && c.faces == 0) {
      continue;
    }
    int32_t colors = -1;
    if (own && c.faces != 0 && o.placementMaterials >= 0) {
      colors = addFaceColors(before, c.faces, meshes_, &meshAt, w);
    }
    addFaces(i, c.face, c.faces, kCutFaceBit, own ? before.material.baseColor : toFloat3(s.color), colors,
             before.castsShadows);
  }
  for (const render::cut::CutShared &shared : result.shared) {
    /* It blocks light when any of the objects that share it does. */
    bool casts = w->objects[shared.object].castsShadows;
    for (const render::cut::Overlap &l : result.overlaps) {
      casts = casts || (l.first == shared.object && w->objects[l.second].castsShadows);
    }
    addFaces(shared.object, shared.mesh, shared.placements, kCutFaceBit | kCutOverlapBit, toFloat3(s.overlapColor), -1,
             casts);
  }
  return Status();
}

void SceneCut::restore(render::RenderWorld *w)
{
  if (!applied_) {
    return;
  }
  for (const Lent &l : lent_) {
    kept_.meshes[l.kept] = static_cast<render::RenderMesh &&>(w->meshes[l.world]);
  }
  for (int i = 0; i < int(kept_.copies.lists.size()); i++) {
    kept_.copies.lists[i] = static_cast<render::RenderPlacements &&>(w->placements[placements_ + i]);
  }
  const auto shorten = [](auto &all, int count) {
    while (int(all.size()) > count) {
      all.pop_back();
    }
  };
  shorten(w->meshes, meshes_);
  shorten(w->objects, objects_);
  shorten(w->placements, placements_);
  shorten(w->partMaterials, partMaterials_);
  for (const Changed &c : changed_) {
    w->objects[c.object] = c.before;
  }
  w->whole = render::Bounds3d();
  w->wholeTriangles = 0;
  lent_.clear();
  changed_.clear();
  applied_ = false;
}

Vector<uint8_t> takeCutBits(render::FrameOutputs *out, int *extra)
{
  constexpr uint32_t kBits = kCutFaceBit | kCutOverlapBit;
  litestl::util::Map<uint32_t, int> had;
  Vector<render::IdEntry> ids;
  for (render::IdEntry e : out->ids) {
    e.id &= ~kBits;
    if (!had.contains(e.id)) {
      had.insert(e.id, 0);
      ids.append(e);
    }
  }
  *extra = int(out->ids.size()) - int(ids.size());
  out->ids = static_cast<Vector<render::IdEntry> &&>(ids);
  Vector<uint8_t> kinds;
  kinds.resize(out->id.data.size() / 4);
  for (int i = 0; i < int(kinds.size()); i++) {
    uint32_t id;
    memcpy(&id, &out->id.data[i * 4], 4);
    kinds[i] = (id & kCutFaceBit) == 0 ? 0 : (id & kCutOverlapBit) == 0 ? 1 : 2;
    id &= ~kBits;
    memcpy(&out->id.data[i * 4], &id, 4);
  }
  return kinds;
}

} // namespace forgedcc
