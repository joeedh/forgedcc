/* forgedcc::render's camera and objects (host/render/frame.h): named views, framing, `frameOn`, hiding, and the
 * camera a result reports. */
#include "forgedcc/host/render/frame.h"

#include "forgedcc/render/view.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/bind/manager.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"

#include <cmath>
#include <string_view>
#include <unordered_set>

namespace forgedcc {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;

string objectText(coredcc::Context &ctx, coredcc::BlockHandle h)
{
  const coredcc::Library &lib = *ctx.library();
  if (!lib.get(h)) {
    return string();
  }
  const coredcc::PropValue pointer = coredcc::detail::pointerTo(lib, h);
  return string(coredcc::formatRef(ctx.runtime(), *pointer.tryPointer()).c_str());
}

namespace {

bool listed(const Vector<string> &names, const string &name)
{
  for (const string &n : names) {
    if (n == name) {
      return true;
    }
  }
  return false;
}

/* Names to look up: a headless client that isolates one object hides all the others by name. They must outlive it. */
class Names {
public:
  explicit Names(const Vector<string> &names)
  {
    add(names);
  }
  void add(const Vector<string> &names)
  {
    for (const string &n : names) {
      set_.insert(std::string_view(n.c_str(), size_t(n.size())));
    }
  }
  bool has(const string &name) const
  {
    return set_.contains(std::string_view(name.c_str(), size_t(name.size())));
  }

private:
  std::unordered_set<std::string_view> set_;
};

Status notInScene(const char *field, const string &name)
{
  return Status::error(StatusCode::NotFound, (string(field) + " names '" + name +
                                              "', which isn't an object in the scene. Give an object as "
                                              "coredcc::sceneObjects writes it.")
                                                 .c_str());
}

/* The objects that couldn't be drawn, as results name them. */
Vector<string> unreadable(coredcc::Context &ctx, const RenderState &st)
{
  Vector<string> out;
  for (const coredcc::BlockHandle h : st.extractor.unreadable()) {
    out.append(objectText(ctx, h));
  }
  return out;
}

} // namespace

Status applyVisibility(coredcc::Context &ctx, RenderState &st, const RenderSettings &s)
{
  Vector<string> texts;
  for (render::RenderObject &o : st.world.objects) {
    o.visible = true;
    texts.append(s.hidden.size() > 0 || s.isolated.size() > 0 ? objectText(ctx, st.extractor.objectOf(o.id))
                                                                : string());
  }
  if (s.hidden.size() == 0 && s.isolated.size() == 0) {
    return Status();
  }
  /* A warning names such an object, so hiding it is the next thing to try, and nothing is wrong with that. */
  const Vector<string> missing = unreadable(ctx, st);
  Names known(texts);
  known.add(missing);
  for (const auto &[names, field] : {std::pair{&s.hidden, "hide"}, std::pair{&s.isolated, "isolate"}}) {
    for (const string &n : *names) {
      if (!known.has(n)) {
        return notInScene(field, n);
      }
    }
  }
  const Names hidden(s.hidden), isolated(s.isolated);
  for (int i = 0; i < int(st.world.objects.size()); i++) {
    render::RenderObject &o = st.world.objects[i];
    o.visible = !hidden.has(texts[i]) && (s.isolated.size() == 0 || isolated.has(texts[i]));
  }
  return Status();
}

Status placeCamera(coredcc::Context &ctx, RenderState &st, const RenderSettings &s)
{
  render::RenderWorld &w = st.world;
  render::Bounds3d framing = w.bounds();
  if (s.frameOn.size() > 0) {
    bool found = false;
    const render::MeshIndex index(w);
    for (const render::RenderObject &o : w.objects) {
      const bool there = index.find(o.mesh) != nullptr || o.placements != 0;
      if (there && objectText(ctx, st.extractor.objectOf(o.id)) == s.frameOn) {
        framing = render::objectBounds(index, o);
        found = true;
      }
    }
    if (!found && listed(unreadable(ctx, st), s.frameOn)) {
      return Status::error(StatusCode::NotFound, (string("frameOn names '") + s.frameOn +
                                                  "', which couldn't be drawn, so there is nothing to frame. The warnings "
                                                  "say why.")
                                                     .c_str());
    }
    if (!found) {
      return notInScene("frameOn", s.frameOn);
    }
  }
  render::RenderCamera &c = w.camera;
  c.projection = s.orthographic ? render::Projection::Orthographic : render::Projection::Perspective;
  c.fovY = s.fovY;
  c.orthoHeight = s.orthoHeight;
  c.nearClip = s.nearClip;
  c.farClip = s.farClip;
  render::NamedView view;
  if (s.view.size() > 0 && render::namedView(s.view.c_str(), &view)) {
    render::frameNamedView(&c, framing, uint32_t(s.width), uint32_t(s.height), view);
  }
  else if (s.frameAll) {
    const double *from = render::kFrameFrom;
    render::frameAll(&c, framing, uint32_t(s.width), uint32_t(s.height), render::double3(from[0], from[1], from[2]));
  }
  else if (s.hasExactCamera && s.eye == s.exactEye && s.target == s.exactTarget && s.up == s.exactUp) {
    c.world = render::Mat4d::fromColumns(s.exactCamera);
  }
  else {
    c.world = render::lookAt(s.eye, s.target, s.up);
  }
  return Status();
}

/* The camera @p w was drawn with, into @p r (RenderResult, "The camera that was used"). */
void describeCamera(const render::RenderWorld &w, double ev100, RenderResult *r)
{
  const render::RenderCamera &c = w.camera;
  const render::Mat4d &m = c.world;
  const render::double3 eye(m.at(0, 3), m.at(1, 3), m.at(2, 3));
  const render::double3 forward = m.direction(render::double3(0.0, 0.0, -1.0));
  render::double3 centre(0.0, 0.0, 0.0);
  const render::Bounds3d b = w.bounds();
  if (!b.empty()) {
    for (int i = 0; i < 3; i++) {
      centre[i] = (b.min[i] + b.max[i]) * 0.5;
    }
  }
  double along = 0.0;
  for (int i = 0; i < 3; i++) {
    along += (centre[i] - eye[i]) * forward[i];
  }
  along = std::fmax(along, c.nearClip); /* a centre behind the camera still gives a target in front */
  r->cameraEye = eye;
  r->cameraTarget = render::double3(eye[0] + forward[0] * along, eye[1] + forward[1] * along,
                                    eye[2] + forward[2] * along);
  r->cameraUp = render::double3(m.at(0, 1), m.at(1, 1), m.at(2, 1));
  r->orthographic = c.projection == render::Projection::Orthographic;
  r->fovY = c.fovY;
  r->orthoHeight = c.orthoHeight;
  r->nearClip = c.nearClip;
  r->farClip = c.farClip;
  r->ev100 = ev100;
  for (int i = 0; i < 16; i++) {
    r->cameraWorld[i] = m.m[i];
  }
  r->hasCamera = true;
}

} // namespace forgedcc
