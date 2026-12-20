/* The solids, the rays and the comparison of cut_view/parts.h. */
#include "parts.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/scene.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace cutview {

using coredcc::PropValue;
namespace render = forgedcc::render;

int failures = 0;

bool check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
  return ok;
}

bool checkOk(const coredcc::Status &s, const char *what)
{
  if (!s.ok()) {
    printf("FAILED: %s: %s\n", what, s.toString().c_str());
    failures++;
  }
  return s.ok();
}

Mat4d Part::world() const
{
  Mat4d turned;
  for (int i = 0; i < 3; i++) {
    if (turn[i] != 0.0) {
      turned = Mat4d::rotation(double3(i == 0, i == 1, i == 2), turn[i]);
    }
  }
  return Mat4d::translation(move) * turned * Mat4d::scaling(scale);
}

Part box(const char *name, double3 lo, double3 hi)
{
  Part p;
  p.name = name;
  p.solid = {lo, hi};
  return p;
}

Part tray(const char *name, double3 lo, double3 hi, double wall)
{
  Part p = box(name, lo, hi);
  p.kind = Part::kTray;
  p.hole = {lo + double3(wall, wall, wall), hi - double3(wall, wall, 0.0)};
  return p;
}

Part hollow(const char *name, double3 lo, double3 hi, double wall)
{
  Part p = box(name, lo, hi);
  p.kind = Part::kHollow;
  p.hole = {lo + double3(wall, wall, wall), hi - double3(wall, wall, wall)};
  return p;
}

bool add(Host &h, const Part &p)
{
  litestl::util::Vector<double> xyz;
  litestl::util::Vector<uint32_t> loops, sizes;
  auto corners = [&](const Box &b) {
    for (int i = 0; i < 8; i++) {
      for (int k = 0; k < 3; k++) {
        xyz.append(((i >> k) & 1 ? b.hi[k] : b.lo[k]) + p.inMesh[k]);
      }
    }
  };
  auto quad = [&](uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    for (uint32_t v : {a, b, c, d}) {
      loops.append(v);
    }
    sizes.append(4);
  };
  /* Corner i has bit 0 for x, 1 for y, 2 for z. Counter-clockwise seen from outside; turned round for a hole. */
  const uint32_t sides[6][4] = {{0, 2, 3, 1}, {0, 1, 5, 4}, {1, 3, 7, 5}, {3, 2, 6, 7}, {2, 0, 4, 6}, {4, 5, 7, 6}};
  corners(p.solid);
  for (int f = 0; f < (p.kind == Part::kTray ? 5 : 6); f++) {
    quad(sides[f][0], sides[f][1], sides[f][2], sides[f][3]);
  }
  if (p.kind != Part::kBox) {
    corners(p.hole);
    for (int f = 0; f < (p.kind == Part::kTray ? 5 : 6); f++) {
      quad(8 + sides[f][3], 8 + sides[f][2], 8 + sides[f][1], 8 + sides[f][0]);
    }
  }
  if (p.kind == Part::kTray) {
    const uint32_t ring[4] = {4, 5, 7, 6};
    for (int i = 0; i < 4; i++) {
      const uint32_t a = ring[i], b = ring[(i + 1) % 4];
      quad(a, b, 8 + b, 8 + a);
    }
  }
  if (!checkOk(forgedcc::addSolid(h, p.name, xyz, loops, sizes, 0, 0, 0), p.name)) {
    return false;
  }
  auto set = [&](const char *field, const double3 &v) {
    const std::string path = std::string("scene.objects[\"") + p.name + "\"].transform." + field;
    return checkOk(coredcc::setValueUndo(h.context(), path.c_str(), PropValue::ofVec3(v[0], v[1], v[2])), path.c_str());
  };
  return (p.scale == double3(1, 1, 1) || set("scale", p.scale)) &&
         (p.turn == double3(0, 0, 0) || set("rotationEuler", p.turn)) &&
         (p.move == double3(0, 0, 0) || set("location", p.move));
}

bool addAll(Host &h, const std::vector<Part> &parts)
{
  for (const Part &p : parts) {
    if (!add(h, p)) {
      return false;
    }
  }
  return true;
}

namespace {

coredcc::BlockHandle named(Host &h, const char *type, const char *name)
{
  coredcc::BlockHandle found;
  h.context().library()->forEach([&](coredcc::BlockHandle b, const coredcc::Datablock &d) {
    if (d.type() == coredcc::TypeId::of(type) && strcmp(d.name().c_str(), name) == 0) {
      found = b;
    }
  });
  return found;
}

} // namespace

std::string objectNamed(Host &h, const char *name)
{
  coredcc::Context &ctx = h.context();
  const coredcc::PropValue p = coredcc::detail::pointerTo(*ctx.library(), named(h, coredcc::kObjectType, name));
  return coredcc::formatRef(ctx.runtime(), *p.tryPointer()).c_str();
}

bool paint(Host &h, const char *object, double r, double g, double b)
{
  coredcc::Context &ctx = h.context();
  char text[200];
  snprintf(text, sizeof(text), "render.material.new(name='%s paint' baseColor=(%g, %g, %g) roughness=0.6)", object, r, g,
           b);
  if (!checkOk(coredcc::invoke(ctx, text).status(), text)) {
    return false;
  }
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(renderkit::kAssignMaterialCommand);
  coredcc::PropertyBag in = def->newInputs();
  const std::string material = std::string(object) + " paint";
  const bool ok =
      in.set("target", coredcc::detail::pointerTo(*ctx.library(), named(h, coredcc::kObjectType, object))).ok() &&
      in.set("material", coredcc::detail::pointerTo(*ctx.library(), named(h, renderkit::kMaterialType, material.c_str())))
          .ok();
  return CHECK(ok) && checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), "giving the material");
}

bool addNetwork(Host &h, const char *object)
{
  coredcc::Context &ctx = h.context();
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(renderkit::kNewNetworkCommand);
  coredcc::PropertyBag in = def->newInputs();
  const std::string material = std::string(object) + " paint";
  const coredcc::BlockHandle m = named(h, renderkit::kMaterialType, material.c_str());
  return CHECK(in.set("material", coredcc::detail::pointerTo(*ctx.library(), m)).ok()) &&
         checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), "a network");
}

namespace {

struct Span {
  double from = 0.0, to = 0.0;
  double3 normal; /* of the surface it enters by, in the part's frame */
};

/* Where the line o + t d is in @p b; false when nowhere. @p out's normal is of the side it enters by, and @p leave of
 * the side it leaves by, both pointing out of the box. */
bool through(const Box &b, const double3 &o, const double3 &d, Span *out, double3 *leave)
{
  double from = -INFINITY, to = INFINITY;
  for (int k = 0; k < 3; k++) {
    if (d[k] == 0.0) {
      if (o[k] <= b.lo[k] || o[k] >= b.hi[k]) {
        return false;
      }
      continue;
    }
    double in = (b.lo[k] - o[k]) / d[k], end = (b.hi[k] - o[k]) / d[k];
    if (in > end) {
      std::swap(in, end);
    }
    double3 n(0, 0, 0);
    n[k] = d[k] > 0.0 ? -1.0 : 1.0;
    if (in > from) {
      from = in, out->normal = n;
    }
    if (end < to) {
      to = end, *leave = n * -1.0;
    }
  }
  out->from = from, out->to = to;
  return from < to;
}

/* The spans of the line that are in @p p, in order. */
std::vector<Span> spansOf(const Part &p, const double3 &o, const double3 &d)
{
  Span whole, hole;
  double3 leave;
  if (!through(p.solid, o, d, &whole, &leave)) {
    return {};
  }
  Box open = p.hole;
  if (p.kind == Part::kTray) {
    open.hi[2] = p.solid.hi[2] + 1e9;
  }
  if (p.kind == Part::kBox || !through(open, o, d, &hole, &leave) || hole.to <= whole.from || hole.from >= whole.to) {
    return {whole};
  }
  std::vector<Span> r;
  if (hole.from > whole.from) {
    r.push_back({whole.from, hole.from, whole.normal});
  }
  if (hole.to < whole.to) {
    /* Out of the hole is into the solid: the side's normal points into the hole. */
    r.push_back({hole.to, whole.to, leave * -1.0});
  }
  return r;
}

} // namespace

Hit cast(const std::vector<Part> &parts, const Plane *plane, const render::Ray &ray)
{
  /* The kept part of the ray: from `from` to `to`; `cutAt` is where it comes out of the plane. */
  double from = 0.0, to = INFINITY, cutAt = -INFINITY;
  double3 outward;
  if (plane != nullptr) {
    const double3 n = plane->normal * (1.0 / std::sqrt(plane->normal.dot(plane->normal)));
    const double depth = n.dot(plane->point - ray.origin), along = n.dot(ray.direction);
    outward = n;
    if (along < 0.0) {
      from = std::max(0.0, cutAt = depth / along);
    }
    else if (along > 0.0) {
      to = depth / along;
    }
    else if (depth < 0.0) {
      return Hit();
    }
  }
  Hit best;
  best.t = INFINITY;
  int onCut = 0;
  for (int i = 0; i < int(parts.size()); i++) {
    const Mat4d world = parts[i].world();
    Mat4d back;
    world.inverted(&back);
    const double3 o = back.point(ray.origin) - parts[i].inMesh, d = back.direction(ray.direction);
    for (const Span &s : spansOf(parts[i], o, d)) {
      if (std::max(s.from, from) >= std::min(s.to, to)) {
        continue;
      }
      const bool cut = s.from <= from && from == cutAt;
      const double t = std::max(s.from, from);
      onCut += cut ? 1 : 0;
      if (t < best.t) {
        best.part = i, best.t = t, best.kind = cut ? 1 : 0;
        /* A normal goes by the inverse's transpose. */
        double3 n(0, 0, 0);
        for (int r = 0; r < 3; r++) {
          n[r] = back.at(0, r) * s.normal[0] + back.at(1, r) * s.normal[1] + back.at(2, r) * s.normal[2];
        }
        best.normal = cut ? outward : n * (1.0 / std::sqrt(n.dot(n)));
      }
      break;
    }
  }
  if (best.part >= 0 && best.kind == 1 && onCut > 1) {
    best.kind = 2;
  }
  return best;
}

render::RenderCamera cameraOf(const RenderResult &r)
{
  render::RenderCamera c;
  c.projection = r.orthographic ? render::Projection::Orthographic : render::Projection::Perspective;
  c.world = Mat4d::fromColumns(r.cameraWorld);
  c.fovY = r.fovY;
  c.orthoHeight = r.orthoHeight;
  return c;
}

Compared compare(Host &host, const RenderResult &r, const std::vector<Part> &parts, const Plane *plane)
{
  Compared c;
  const int w = r.width, h = r.height;
  std::vector<std::string> names;
  for (const Part &p : parts) {
    names.push_back(objectNamed(host, p.name));
  }
  const render::RenderCamera camera = cameraOf(r);
  std::vector<Hit> hits(size_t(w + 2) * size_t(h + 2));
  auto at = [&](int x, int y) -> Hit & { return hits[size_t(y + 1) * size_t(w + 2) + size_t(x + 1)]; };
  for (int y = -1; y <= h; y++) {
    for (int x = -1; x <= w; x++) {
      at(x, y) = cast(parts, plane, render::pixelRay(camera, uint32_t(w), uint32_t(h), x + 0.5, y + 0.5));
    }
  }
  /* The part of each id, by the object in the id table. */
  auto partOf = [&](int id) {
    const litestl::util::string object = r.objectOf(id);
    for (int i = 0; i < int(parts.size()); i++) {
      if (names[size_t(i)] == object.c_str()) {
        return i;
      }
    }
    return -2;
  };
  std::vector<int> known;
  auto shownAt = [&](int x, int y) {
    const int id = r.idAt(x, y);
    while (int(known.size()) <= id) {
      known.push_back(known.empty() ? -1 : partOf(int(known.size())));
    }
    return id < 0 ? -2 : known[size_t(id)];
  };
  const double3 forward = camera.world.direction(double3(0, 0, -1));
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      const Hit &hit = at(x, y);
      const int part = shownAt(x, y), kind = r.cutPixels.size() > 0 ? int(r.cutPixels[y * w + x]) : 0;
      c.pixels++;
      bool same = true, found = false;
      /* A wall parallel to the ray has no width but what rounding to 1/256 of a pixel gives it: not a gap. */
      const double3 along = render::pixelRay(camera, uint32_t(w), uint32_t(h), x + 0.5, y + 0.5).direction;
      const bool edgeOn = std::fabs(along.dot(r.normalAt(x, y))) < 1e-3;
      for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
          const Hit &near = at(x + dx, y + dy);
          same = same && near.part == hit.part && near.kind == hit.kind &&
                 (near.part < 0 || near.normal.dot(hit.normal) > 0.999);
          found = found || (near.part == part && near.kind == kind) || (near.part == part && kind == 0 && edgeOn);
        }
      }
      if (!same) {
        if (!found && c.stray++ < 4) {
          printf("stray at %d, %d: part %d kind %d; its ray: part %d kind %d\n", x, y, part, kind, hit.part, hit.kind);
        }
        continue;
      }
      c.inside++;
      c.cutWrong += hit.kind != 0 && (part != hit.part || kind != hit.kind);
      c.wrong += part != hit.part || kind != hit.kind || r.isCut(x, y) != (hit.kind != 0);
      if (hit.part < 0 || part != hit.part) {
        continue;
      }
      c.cut += hit.kind != 0;
      const render::Ray ray = render::pixelRay(camera, uint32_t(w), uint32_t(h), x + 0.5, y + 0.5);
      const double depth = hit.t * ray.direction.dot(forward);
      const double width = r.orthographic ? r.orthoHeight / h : 2.0 * std::tan(0.5 * r.fovY) * depth / h;
      const double off = std::fabs(r.depthAt(x, y) - depth) * std::fabs(ray.direction.dot(hit.normal));
      c.worst = std::max(c.worst, off / width);
      c.worstNormal = std::max(c.worstNormal, 1.0 - r.normalAt(x, y).dot(hit.normal));
    }
  }
  return c;
}

void setPlane(RenderSettings *s, const Plane &p)
{
  s->cut.on = true;
  s->cut.point = p.point;
  s->cut.normal = p.normal;
}

void print(const char *what, const Compared &c)
{
  printf("%s: %d of %d pixels clear of edges, %d of cut faces; %d wrong, %d stray at edges; within %.2g of a pixel, "
         "normals within %.2g\n",
         what, c.inside, c.pixels, c.cut, c.wrong, c.stray, c.worst, c.worstNormal);
}

RenderSettings dataSettings(int w, int h)
{
  RenderSettings s;
  s.width = w;
  s.height = h;
  s.ids = s.depth = s.normals = true;
  return s;
}

void printWarnings(const char *what, const RenderResult &r)
{
  for (const litestl::util::string &w : r.warningList) {
    printf("%s: warning: %s\n", what, w.c_str());
  }
}

bool warned(const RenderResult &r, const char *text)
{
  for (const litestl::util::string &w : r.warningList) {
    if (strstr(w.c_str(), text) != nullptr) {
      return true;
    }
  }
  return false;
}

RenderResult draw(Host &h, const RenderSettings &s, const char *what)
{
  RenderResult r = forgedcc::renderDocument(h, s);
  checkOk(r.status, what);
  return r;
}

int channel(const RenderResult &r, int x, int y, int c)
{
  return int((uint32_t(r.colorAt(x, y)) >> (8 * c)) & 0xff);
}

} // namespace cutview
