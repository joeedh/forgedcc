/* The cut view in a render (host/render/cut.h). */
#include "forgedcc/host/render/cut.h"

#include "litestl/util/map.h"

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
  Vector<int> open, wallLost, spacesLost, crossing, unknown, copies;
  int seen = 0, left = 0, crossed = 0;
  for (int i = 0; i < int(cut.objects.size()); i++) {
    const CutObject &o = cut.objects[i];
    seen += o.state != CutState::Hidden;
    left += o.state == CutState::LeftOut;
    crossed += o.state == CutState::Cut;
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
    if (o.copies) {
      copies.append(i);
    }
  }
  Vector<string> out;
  if (seen > 0 && crossed == 0 && (left == 0 || left == seen) && !bounds.empty()) {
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
               " couldn't be compared with those they meet, so overlaps may be missing and their colors mixed. Move the "
               "cut a little.");
  }
  if (copies.size() > 0) {
    out.append(string("The copies of ") + namesListed(copies, name) + " are left out: the cut view can't cut copies yet.");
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
  applied_ = true;
  objects_ = int(w->objects.size());
  meshes_ = int(w->meshes.size());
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
  /* A face is drawn with its object's matrix. Appending moves the objects, so @p of is copied first. */
  auto addFace = [&](int of, uint64_t mesh, uint32_t bits, const render::float3 &color, bool casts) {
    lend(mesh);
    render::RenderObject o = w->objects[of];
    o.id |= bits;
    o.mesh = mesh;
    o.material = matte(color);
    o.partMaterials = -1; /* a cut face has no parts */
    o.placements = 0;
    o.visible = true;
    o.castsShadows = casts;
    w->objects.append(o);
  };
  const bool own = s.colorFrom == string("object");
  for (int i = 0; i < objects_; i++) {
    const CutObject &c = result.objects[i];
    if (c.state != CutState::LeftOut && c.state != CutState::Cut && !c.copies) {
      continue;
    }
    render::RenderObject &o = w->objects[i];
    changed_.append({i, o.mesh, o.placements, o.visible});
    if (o.mesh != 0) {
      o.placements = 0; /* the cut can't cut copies, so it draws none */
    }
    else {
      o.visible = false;
    }
    if (c.state == CutState::Whole || c.state == CutState::Hidden) {
      continue;
    }
    if (c.state == CutState::LeftOut) {
      o.visible = false;
      continue;
    }
    o.visible = c.mesh != 0;
    if (c.mesh != 0) {
      lend(c.mesh);
      o.mesh = c.mesh;
    }
    if (c.face != 0) {
      addFace(i, c.face, kCutFaceBit, own ? o.material.baseColor : toFloat3(s.color), o.castsShadows);
    }
  }
  for (const render::cut::CutShared &shared : result.shared) {
    /* It blocks light when any of the objects that share it does. */
    bool casts = w->objects[shared.object].castsShadows;
    for (const render::cut::Overlap &l : result.overlaps) {
      casts = casts || (l.first == shared.object && w->objects[l.second].castsShadows);
    }
    addFace(shared.object, shared.mesh, kCutFaceBit | kCutOverlapBit, toFloat3(s.overlapColor), casts);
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
  while (int(w->meshes.size()) > meshes_) {
    w->meshes.pop_back();
  }
  while (int(w->objects.size()) > objects_) {
    w->objects.pop_back();
  }
  for (const Changed &c : changed_) {
    w->objects[c.object].mesh = c.mesh;
    w->objects[c.object].placements = c.placements;
    w->objects[c.object].visible = c.visible;
  }
  w->whole = render::Bounds3d();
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
